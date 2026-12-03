//! Node's file identities and resolution profiles for import and require.

use std::fs;
use std::path::{Path, PathBuf};

use oxc_resolver::{ResolveError, ResolveOptions, Resolver};
use url::Url;

#[derive(Clone, Debug, PartialEq, Eq, Hash)]
pub(super) struct File {
    pub path: PathBuf,
    pub url: Url,
}

#[derive(Clone, Debug)]
pub(super) enum Target {
    File(File),
    Builtin(String),
}

pub(crate) enum RequireResolution<T> {
    Found(T),
    Missing,
    PackageError { code: &'static str, message: String },
}

impl<T> RequireResolution<T> {
    pub(super) fn target(&self) -> Option<&T> {
        match self {
            Self::Found(target) => Some(target),
            Self::Missing | Self::PackageError { .. } => None,
        }
    }
}

pub(super) enum Failure {
    Diagnostic(String),
    PathNotExported {
        subpath: String,
        package: PathBuf,
    },
    InvalidExports(PathBuf),
    InvalidExportTarget {
        target: String,
        key: String,
        package: PathBuf,
    },
}

impl From<String> for Failure {
    fn from(message: String) -> Self {
        Self::Diagnostic(message)
    }
}

impl std::fmt::Display for Failure {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            Self::Diagnostic(message) => f.write_str(message),
            Self::PathNotExported { subpath, package } => {
                write!(
                    f,
                    "ERR_PACKAGE_PATH_NOT_EXPORTED: {subpath:?} in {}",
                    package.display()
                )
            }
            Self::InvalidExports(package) => {
                write!(f, "ERR_INVALID_PACKAGE_CONFIG: {}", package.display())
            }
            Self::InvalidExportTarget {
                target,
                key,
                package,
            } => {
                write!(
                    f,
                    "ERR_INVALID_PACKAGE_TARGET: {target:?} for {key:?} in {}",
                    package.display()
                )
            }
        }
    }
}

#[derive(Clone, Copy)]
pub(super) enum Mode {
    Import,
    Require,
}

pub(super) struct Resolution {
    import: Resolver,
    require: Resolver,
}

impl File {
    pub fn from_path(path: &Path) -> Result<Self, String> {
        let path = path
            .canonicalize()
            .map_err(|e| format!("{}: {e}", path.display()))?;
        let url = Url::from_file_path(&path)
            .map_err(|()| format!("could not represent {} as a file URL", path.display()))?;
        Ok(Self { path, url })
    }

    pub fn package_type(&self) -> Result<Option<bool>, String> {
        for dir in self.path.ancestors().skip(1) {
            if dir.file_name().is_some_and(|name| name == "node_modules") {
                break;
            }
            let package = dir.join("package.json");
            let text = match fs::read_to_string(&package) {
                Ok(text) => text,
                Err(e) if e.kind() == std::io::ErrorKind::NotFound => continue,
                Err(e) => return Err(format!("{}: {e}", package.display())),
            };
            let value: serde_json::Value =
                serde_json::from_str(text.trim_start_matches('\u{feff}')).map_err(|e| {
                    format!("ERR_INVALID_PACKAGE_CONFIG ({}): {e}", package.display())
                })?;
            return Ok(
                match value.get("type").and_then(serde_json::Value::as_str) {
                    Some("module") => Some(true),
                    Some("commonjs") => Some(false),
                    _ => None,
                },
            );
        }
        Ok(None)
    }

    fn in_package_scope(&self, package: &Path) -> bool {
        self.path
            .ancestors()
            .skip(1)
            .take_while(|dir| dir.file_name().is_none_or(|name| name != "node_modules"))
            .map(|dir| dir.join("package.json"))
            .find(|path| path.is_file())
            .is_some_and(|scope| scope == package)
    }
}

impl Resolution {
    pub fn new() -> Self {
        fn options(mode: Mode) -> ResolveOptions {
            let import = matches!(mode, Mode::Import);
            ResolveOptions {
                builtin_modules: true,
                fully_specified: import,
                node_path: !import,
                condition_names: [
                    "node",
                    if import { "import" } else { "require" },
                    "module-sync",
                    "node-addons",
                ]
                .into_iter()
                .map(str::to_owned)
                .collect(),
                ..ResolveOptions::default()
            }
        }
        Self {
            import: Resolver::new(options(Mode::Import)),
            require: Resolver::new(options(Mode::Require)),
        }
    }

    pub fn require(&self, parent: &File, name: &str) -> Result<RequireResolution<Target>, Failure> {
        if name.is_empty() {
            return Ok(RequireResolution::Missing);
        }
        match self.resolve(parent, name, Mode::Require) {
            Ok(target) => Ok(RequireResolution::Found(target)),
            Err(Failure::Diagnostic(error)) if error.starts_with("MODULE_NOT_FOUND:") => {
                Ok(RequireResolution::Missing)
            }
            Err(Failure::PathNotExported { subpath, package }) => {
                let path = package.display();
                let mut message = if subpath == "." {
                    format!("No \"exports\" main defined in {path}")
                } else {
                    format!("Package subpath '{subpath}' is not defined by \"exports\" in {path}")
                };
                if parent.in_package_scope(&package) {
                    use std::fmt::Write;
                    let _ = write!(message, " imported from {}", parent.path.display());
                }
                Ok(RequireResolution::PackageError {
                    code: "ERR_PACKAGE_PATH_NOT_EXPORTED",
                    message,
                })
            }
            Err(Failure::InvalidExports(package)) => {
                let mut message = format!("Invalid package config {}", package.display());
                if parent.in_package_scope(&package) {
                    use std::fmt::Write;
                    let mut url = parent.url.clone();
                    url.set_query(None);
                    url.set_fragment(None);
                    let _ = write!(message, " while importing {url}");
                }
                message.push_str(
                    ". \"exports\" cannot contain some keys starting with '.' and some not. \
                     The exports object must either be an object of package subpath keys or an \
                     object of main entry condition name keys only.",
                );
                Ok(RequireResolution::PackageError {
                    code: "ERR_INVALID_PACKAGE_CONFIG",
                    message,
                })
            }
            Err(Failure::InvalidExportTarget {
                target,
                key,
                package,
            }) => Ok(Self::invalid_export_target(parent, &target, &key, &package)),
            Err(error) => Err(error),
        }
    }

    fn invalid_export_target(
        parent: &File,
        target: &str,
        key: &str,
        package: &Path,
    ) -> RequireResolution<Target> {
        use std::fmt::Write;

        let quoted = serde_json::to_string(target).expect("strings are JSON serializable");
        let manifest = package.display();
        let mut message = if key == "." {
            format!(
                "Invalid \"exports\" main target {quoted} defined in the package config {manifest}"
            )
        } else {
            format!(
                "Invalid \"exports\" target {quoted} defined for '{key}' in the package config {manifest}"
            )
        };
        if parent.in_package_scope(package) {
            let _ = write!(message, " imported from {}", parent.path.display());
        }
        if !target.is_empty() && !target.starts_with("./") {
            message.push_str("; targets must start with \"./\"");
        }
        RequireResolution::PackageError {
            code: "ERR_INVALID_PACKAGE_TARGET",
            message,
        }
    }

    pub fn resolve(&self, parent: &File, name: &str, mode: Mode) -> Result<Target, Failure> {
        if let Some(builtin) = crate::intrinsic_registry::builtin_module(name) {
            return Ok(Target::Builtin(builtin.name.into()));
        }
        if name.starts_with("node:") {
            return Ok(Target::Builtin(name.into()));
        }
        let import = matches!(mode, Mode::Import);
        let relative = name.starts_with("./")
            || name.starts_with("../")
            || name.starts_with('/')
            || matches!(name, "." | "..");
        if import && (relative || Url::parse(name).is_ok()) {
            let url = parent
                .url
                .join(name)
                .map_err(|e| format!("ERR_INVALID_MODULE_SPECIFIER: {e}"))?;
            return Self::file_url(url).map_err(Into::into);
        }
        if import && !name.starts_with('#') {
            let mut parts = name.split('/');
            let package = parts.next().unwrap_or_default();
            let scope = if package.starts_with('@') {
                parts.next()
            } else {
                Some(package)
            };
            if package.starts_with('.')
                || package.contains(['%', '\\'])
                || scope.is_none_or(|scope| scope.is_empty() || scope.contains(['%', '\\']))
            {
                return Err(
                    format!("ERR_INVALID_MODULE_SPECIFIER: invalid package name {name:?}").into(),
                );
            }
        }
        let directory_only =
            matches!(name, "." | "..") || name.ends_with("/.") || name.ends_with("/..");
        if !import && relative && name.contains(['?', '#']) {
            // CommonJS paths are filesystem names. The package resolver
            // normally interprets these characters as URL suffixes.
            let path = parent.path.parent().unwrap().join(name);
            // Node normalizes the pathname before checking whether it exists.
            let mut normalized = PathBuf::new();
            for component in path.components() {
                match component {
                    std::path::Component::ParentDir => {
                        normalized.pop();
                    }
                    component => normalized.push(component),
                }
            }
            return Self::require_file(&normalized, directory_only || name.ends_with('/'))
                .ok_or_else(|| format!("MODULE_NOT_FOUND: {name:?}").into());
        }
        let resolver = if import { &self.import } else { &self.require };
        // The resolver checks for a trailing slash before probing file extensions.
        let directory_request;
        let request = if !import && relative && directory_only {
            directory_request = format!("{name}/");
            &directory_request
        } else {
            name
        };
        match resolver.resolve(parent.path.parent().expect("absolute input path"), request) {
            Ok(resolved) => {
                let mut file = File::from_path(resolved.path())?;
                if import {
                    if let Some(query) = resolved.query() {
                        file.url.set_query(Some(query.trim_start_matches('?')));
                    }
                    if let Some(fragment) = resolved.fragment() {
                        file.url
                            .set_fragment(Some(fragment.trim_start_matches('#')));
                    }
                }
                Ok(Target::File(file))
            }
            Err(ResolveError::Builtin { resolved, .. }) => Ok(Target::Builtin(resolved)),
            Err(ResolveError::PackagePathNotExported {
                subpath,
                package_json_path,
                ..
            }) => Err(Failure::PathNotExported {
                subpath,
                package: package_json_path,
            }),
            Err(ResolveError::InvalidPackageConfig(package))
                if !import && Self::mixed_exports(&package) =>
            {
                Err(Failure::InvalidExports(package))
            }
            Err(ResolveError::InvalidPackageTarget(target, key, package))
                if !import && (key == "." || key.starts_with("./")) =>
            {
                Err(Failure::InvalidExportTarget {
                    target,
                    key,
                    package,
                })
            }
            Err(error) => {
                let code = match &error {
                    ResolveError::NotFound(_) if import => "ERR_MODULE_NOT_FOUND",
                    ResolveError::NotFound(_) => "MODULE_NOT_FOUND",
                    ResolveError::PackageImportNotDefined(..) => "ERR_PACKAGE_IMPORT_NOT_DEFINED",
                    ResolveError::InvalidModuleSpecifier(..) | ResolveError::Specifier(_) => {
                        "ERR_INVALID_MODULE_SPECIFIER"
                    }
                    ResolveError::InvalidPackageTarget(..) => "ERR_INVALID_PACKAGE_TARGET",
                    ResolveError::Json(_) | ResolveError::InvalidPackageConfig(_) => {
                        "ERR_INVALID_PACKAGE_CONFIG"
                    }
                    _ => return Err(error.to_string().into()),
                };
                Err(format!("{code}: {error}").into())
            }
        }
    }

    fn mixed_exports(package: &Path) -> bool {
        // enhanced-resolve also treats "#" as a subpath prefix. Check the
        // actual map before emitting Node's diagnostic for "." keys.
        let Ok(text) = fs::read_to_string(package) else {
            return false;
        };
        let Ok(value) =
            serde_json::from_str::<serde_json::Value>(text.trim_start_matches('\u{feff}'))
        else {
            return false;
        };
        value
            .get("exports")
            .and_then(serde_json::Value::as_object)
            .is_some_and(|map| {
                map.keys().any(|key| key.starts_with('.'))
                    && map.keys().any(|key| !key.starts_with('.'))
            })
    }

    fn require_file(path: &Path, directory_only: bool) -> Option<Target> {
        fn extensions(path: &Path) -> Option<Target> {
            [".js", ".json", ".node"].iter().find_map(|extension| {
                let mut filename = path.as_os_str().to_os_string();
                filename.push(extension);
                let candidate = PathBuf::from(filename);
                candidate
                    .is_file()
                    .then(|| File::from_path(&candidate).ok().map(Target::File))
                    .flatten()
            })
        }
        fn load_file(path: &Path) -> Option<Target> {
            if path.is_file() {
                return File::from_path(path).ok().map(Target::File);
            }
            extensions(path)
        }
        if !directory_only && let Some(target) = load_file(path) {
            return Some(target);
        }
        if !path.is_dir() {
            return None;
        }
        if let Ok(text) = fs::read_to_string(path.join("package.json"))
            && let Ok(value) = serde_json::from_str::<serde_json::Value>(&text)
            && let Some(main) = value.get("main").and_then(serde_json::Value::as_str)
        {
            let main = path.join(main);
            if let Some(target) = load_file(&main).or_else(|| extensions(&main.join("index"))) {
                return Some(target);
            }
        }
        extensions(&path.join("index"))
    }

    fn file_url(url: Url) -> Result<Target, String> {
        if url.scheme() != "file" {
            return Err(format!(
                "not supported yet: module URL scheme `{}`",
                url.scheme()
            ));
        }
        let lower = url.path().to_ascii_lowercase();
        if lower.contains("%2f") || lower.contains("%5c") {
            return Err("ERR_INVALID_MODULE_SPECIFIER: encoded path separator".into());
        }
        let path = url
            .to_file_path()
            .map_err(|()| "ERR_INVALID_FILE_URL_PATH".to_owned())?;
        if path.is_dir() {
            return Err(format!("ERR_UNSUPPORTED_DIR_IMPORT: {}", path.display()));
        }
        if !path.is_file() {
            return Err(format!("ERR_MODULE_NOT_FOUND: {}", path.display()));
        }
        let mut file = File::from_path(&path)?;
        file.url.set_query(url.query());
        file.url.set_fragment(url.fragment());
        Ok(Target::File(file))
    }
}
