//! Link the target-specific ICU service archives only on demand.
use super::{BuildError, BuildOptions, BuildStage};
use std::{path::PathBuf, process::Command};
use tsllvm_backend::{NativeRequirements, RUNTIME_TARGET};

pub(super) fn required_services(
    requirements: &NativeRequirements,
) -> Option<(Vec<&'static str>, String)> {
    let number = requirements.intl_number || requirements.intl_number_locale;
    let date = requirements.intl_date || requirements.intl_date_locale;
    let collator = requirements.intl_collator || requirements.intl_collator_locale;
    let locale_values = requirements.intl_locale_values;
    let services = [
        (number, "number", "Intl.NumberFormat"),
        (date || locale_values, "date", "Intl.DateTimeFormat"),
        (collator || locale_values, "collator", "Intl.Collator"),
        (
            requirements.intl_segmenter || requirements.intl_segmenter_locale,
            "segmenter",
            "Intl.Segmenter",
        ),
        (
            requirements.intl_display || requirements.intl_display_locale,
            "display",
            "Intl.DisplayNames",
        ),
    ];
    let (mut services, mut names): (Vec<_>, Vec<_>) = services
        .into_iter()
        .filter(|(required, _, _)| *required)
        .map(|(_, service, name)| (service, name))
        .unzip();
    if locale_values {
        names.retain(|name| match *name {
            "Intl.DateTimeFormat" => date,
            "Intl.Collator" => collator,
            _ => true,
        });
        names.push("Intl.Locale locale information");
    }
    // These services share the number profile's decimal or locale resources.
    if requirements.intl_plural || requirements.intl_plural_locale {
        names.push("Intl.PluralRules");
    }
    if requirements.intl_relative || requirements.intl_relative_locale {
        names.push("Intl.RelativeTimeFormat");
    }
    if requirements.intl_list || requirements.intl_list_locale {
        names.push("Intl.ListFormat");
    }
    if !number
        && (requirements.intl_plural
            || requirements.intl_plural_locale
            || requirements.intl_relative
            || requirements.intl_relative_locale
            || requirements.intl_list
            || requirements.intl_list_locale)
    {
        services.insert(0, "number");
    }
    if services.is_empty() && !requirements.intl_locale && !requirements.intl_locale_week {
        return None;
    }
    if requirements.intl_locale {
        names.push("Intl.getCanonicalLocales / Intl.Locale");
    }
    if requirements.intl_locale_week {
        names.push("Intl.Locale.prototype.getWeekInfo");
        if !services.is_empty()
            && !services
                .iter()
                .any(|service| matches!(*service, "number" | "date" | "display"))
        {
            services.push("locale-week");
        }
    }
    let construct = names.join(", ");
    Some((services, construct))
}

pub(super) fn link(
    cmd: &mut Command,
    opts: &BuildOptions,
    requirements: NativeRequirements,
) -> Result<(), BuildError> {
    let Some((services, construct)) = required_services(&requirements) else {
        return Ok(());
    };
    if !cfg!(all(target_os = "linux", target_arch = "x86_64"))
        || opts
            .target
            .as_deref()
            .is_some_and(|target| target != RUNTIME_TARGET)
    {
        return Err(BuildStage::Link.error(format_args!(
            "{construct} requires a native Linux x86-64 ICU provider"
        )));
    }
    let provider = match std::env::var_os("TSLLVM_INTL_PROVIDER") {
        Some(path) => PathBuf::from(path),
        None => {
            let compiler =
                std::env::current_exe().map_err(|error| BuildStage::Link.error(error))?;
            compiler
                .parent()
                .ok_or_else(|| {
                    BuildStage::Link
                        .error("cannot locate the directory containing the tsllvm compiler")
                })?
                .join("intl-provider")
        }
    };
    let mut inputs = vec![provider.join("lib/libtsllvmicu.a")];
    if !services.is_empty() {
        let default_profile = if requirements.intl_number_locale
            || requirements.intl_collator_locale
            || requirements.intl_date_locale
            || requirements.intl_list_locale
            || requirements.intl_relative_locale
            || requirements.intl_plural_locale
            || requirements.intl_segmenter_locale
            || requirements.intl_display_locale
            || requirements.intl_locale_values
        {
            "all"
        } else {
            "en-US"
        };
        let profile = opts.intl_locales.as_deref().unwrap_or(default_profile);
        let needs_en_us = requirements.intl_number
            || requirements.intl_date
            || requirements.intl_collator
            || requirements.intl_segmenter
            || requirements.intl_display
            || requirements.intl_plural
            || requirements.intl_list
            || requirements.intl_relative;
        if needs_en_us
            && profile != "all"
            && !profile
                .split(',')
                .any(|tag| tag.eq_ignore_ascii_case("en-US"))
        {
            return Err(BuildStage::Link.error(format_args!(
                "the native en-US {construct} path requires en-US in -C intl-locales"
            )));
        }
        inputs.push(provider.join("lib/libicui18n.a"));
        inputs.push(provider.join("lib/libicuuc.a"));
        let data = provider
            .join("lib")
            .join(services.join(","))
            .join(profile)
            .join("icudt78.o");
        let combined = provider
            .join("lib/combined")
            .join(profile)
            .join("icudt78.o");
        inputs.push(if !data.is_file() && combined.is_file() {
            combined
        } else {
            data
        });
    } else {
        let service = if requirements.intl_locale_week {
            inputs.push(provider.join("lib/libicui18n.a"));
            "locale-week"
        } else {
            "locale"
        };
        inputs.push(provider.join("lib/libicuuc.a"));
        inputs.push(provider.join("lib").join(service).join("icudt78.o"));
    }
    for input in inputs {
        if !input.is_file() {
            return Err(BuildStage::Link.error(format_args!(
                "{construct} requires {} from the pinned ICU provider",
                input.display(),
            )));
        }
        cmd.arg(input);
    }
    cmd.args(["-lstdc++", "-pthread"]);
    Ok(())
}
