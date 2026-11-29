//! test262 runner. Mode `parse`: Script/Module parsing and early errors,
//! in-process through the tsllvm front end. A test passes iff it fails to
//! parse exactly when its `negative.phase` is `parse`.
//!
//! `conformance/test262-parse.txt` lists expected failures and works as a
//! ratchet: new failures fail the run, and so do listed tests that now pass.

use std::collections::{BTreeMap, BTreeSet};
use std::path::{Path, PathBuf};
use std::process::Command;
use std::time::Instant;

use tsllvm::ParseMode;

#[derive(Default, Debug, PartialEq)]
pub struct Meta {
    pub flags: BTreeSet<String>,
    pub negative_phase: Option<String>,
}

/// Parse the frontmatter fields the runner needs.
pub fn parse_meta(src: &str) -> Meta {
    let mut meta = Meta::default();
    let Some(start) = src.find("/*---") else {
        return meta;
    };
    let Some(len) = src[start..].find("---*/") else {
        return meta;
    };
    let mut key = "";
    for raw in src[start + 5..start + len].lines() {
        let line = raw.trim();
        if line.is_empty() || line.starts_with('#') {
            continue;
        }
        let indented = raw.starts_with([' ', '\t']);
        if !indented {
            let Some((k, v)) = line.split_once(':') else {
                key = "";
                continue;
            };
            key = k.trim();
            let v = v.trim();
            if key == "flags" && v.starts_with('[') {
                meta.flags.extend(
                    v.trim_matches(['[', ']'])
                        .split(',')
                        .map(|f| f.trim().to_string())
                        .filter(|f| !f.is_empty()),
                );
            }
        } else if key == "flags" && line.starts_with("- ") {
            meta.flags.insert(line[2..].trim().to_string());
        } else if key == "negative"
            && let Some(v) = line.strip_prefix("phase:")
        {
            meta.negative_phase = Some(v.trim().to_string());
        }
    }
    meta
}

/// (suffix, mode) variants per test262 INTERPRETING.md.
fn variants(meta: &Meta) -> Vec<(&'static str, ParseMode)> {
    let f = |s: &str| meta.flags.contains(s);
    if f("module") {
        vec![(
            "module",
            ParseMode {
                module: true,
                strict: false,
            },
        )]
    } else if f("raw") || f("noStrict") {
        vec![("sloppy", ParseMode::default())]
    } else if f("onlyStrict") {
        vec![(
            "strict",
            ParseMode {
                module: false,
                strict: true,
            },
        )]
    } else {
        vec![
            ("sloppy", ParseMode::default()),
            (
                "strict",
                ParseMode {
                    module: false,
                    strict: true,
                },
            ),
        ]
    }
}

fn fnv1a(s: &str) -> u64 {
    s.bytes().fold(0xcbf29ce484222325, |h, b| {
        (h ^ u64::from(b)).wrapping_mul(0x100000001b3)
    })
}

fn fetch(root: &Path) -> Result<PathBuf, String> {
    let rev = std::fs::read_to_string(root.join("conformance/test262.revision"))
        .map_err(|e| format!("test262.revision: {e}"))?;
    let rev = rev.trim();
    let dest = root.join("third_party/test262");
    let stamp = dest.join(".revision");
    if std::fs::read_to_string(&stamp).is_ok_and(|s| s.trim() == rev) {
        return Ok(dest);
    }
    let _ = std::fs::remove_dir_all(&dest);
    std::fs::create_dir_all(&dest).map_err(|e| e.to_string())?;
    let url = format!("https://codeload.github.com/tc39/test262/tar.gz/{rev}");
    let script = format!(
        "curl -fsSL '{url}' | tar -xz -C '{}' --strip-components=1 --wildcards '*/test/*' '*/harness/*'",
        dest.display()
    );
    let ok = Command::new("bash")
        .args(["-o", "pipefail", "-c", &script])
        .status()
        .is_ok_and(|s| s.success());
    if !ok {
        return Err(format!("failed to download test262 {rev}"));
    }
    std::fs::write(&stamp, rev).map_err(|e| e.to_string())?;
    Ok(dest)
}

fn discover(dir: &Path, out: &mut Vec<PathBuf>) {
    let Ok(entries) = std::fs::read_dir(dir) else {
        return;
    };
    for e in entries.flatten() {
        let p = e.path();
        if p.is_dir() {
            discover(&p, out);
        } else if p.extension().is_some_and(|x| x == "js")
            && !p
                .file_name()
                .unwrap()
                .to_string_lossy()
                .contains("_FIXTURE")
        {
            out.push(p);
        }
    }
}

struct Case {
    id: String,
    path: PathBuf,
    mode: ParseMode,
    expect_fail: bool,
}

pub fn main(args: &[String]) -> Result<bool, String> {
    let mut shard = (1u64, 1u64);
    let mut update = false;
    let mut prefixes = Vec::new();
    let mut it = args.iter();
    while let Some(a) = it.next() {
        match a.as_str() {
            "--update-baseline" => update = true,
            "--shard" => {
                let v = it.next().ok_or("--shard needs I/N")?;
                let (i, n) = v.split_once('/').ok_or("--shard needs I/N")?;
                shard = (
                    i.parse().map_err(|_| "bad shard")?,
                    n.parse().map_err(|_| "bad shard")?,
                );
            }
            s if s.starts_with('-') => return Err(format!("unknown flag {s}")),
            s => prefixes.push(s.to_string()),
        }
    }
    if update && (!prefixes.is_empty() || shard.1 != 1) {
        return Err("--update-baseline needs a full, unsharded run".into());
    }
    let root = crate::root();
    let t262 = fetch(&root)?;
    let t0 = Instant::now();
    let test_dir = t262.join("test");
    let mut files = Vec::new();
    discover(&test_dir, &mut files);
    files.sort();

    let mut cases = Vec::new();
    for path in files {
        let rel = path
            .strip_prefix(&test_dir)
            .unwrap()
            .to_string_lossy()
            .replace('\\', "/");
        if !prefixes.is_empty() && !prefixes.iter().any(|p| rel.starts_with(p)) {
            continue;
        }
        let src = std::fs::read_to_string(&path).unwrap_or_default();
        let meta = parse_meta(&src);
        for (suffix, mode) in variants(&meta) {
            let id = format!("{rel}:{suffix}");
            if shard.1 > 1 && fnv1a(&id) % shard.1 != shard.0 - 1 {
                continue;
            }
            let expect_fail = meta.negative_phase.as_deref() == Some("parse");
            cases.push(Case {
                id,
                path: path.clone(),
                mode,
                expect_fail,
            });
        }
    }

    let threads = std::thread::available_parallelism().map_or(2, |n| n.get());
    let failures: BTreeMap<String, &'static str> = std::thread::scope(|s| {
        let chunks: Vec<_> = cases.chunks(cases.len().div_ceil(threads).max(1)).collect();
        let handles: Vec<_> = chunks
            .into_iter()
            .map(|chunk| {
                s.spawn(move || {
                    let mut f = Vec::new();
                    for c in chunk {
                        let src = std::fs::read_to_string(&c.path).unwrap_or_default();
                        let r = std::panic::catch_unwind(|| tsllvm::check(&c.path, &src, c.mode));
                        let why = match r {
                            Err(_) => Some("crash"),
                            Ok(o) if o.ok == c.expect_fail => Some(if o.ok {
                                "accepted invalid"
                            } else {
                                "rejected valid"
                            }),
                            Ok(_) => None,
                        };
                        if let Some(w) = why {
                            f.push((c.id.clone(), w));
                        }
                    }
                    f
                })
            })
            .collect();
        handles
            .into_iter()
            .flat_map(|h| h.join().unwrap())
            .collect()
    });

    let total = cases.len();
    let passed = total - failures.len();
    println!(
        "test262 parse shard {}/{}: {passed}/{total} passed ({:.2}%) in {:.1}s",
        shard.0,
        shard.1,
        100.0 * passed as f64 / total.max(1) as f64,
        t0.elapsed().as_secs_f64()
    );
    let out = root.join("out");
    std::fs::create_dir_all(&out).map_err(|e| e.to_string())?;
    let list: String = failures.keys().map(|k| format!("{k}\n")).collect();
    std::fs::write(
        out.join(format!(
            "test262-parse-{}of{}.failures.txt",
            shard.0, shard.1
        )),
        &list,
    )
    .map_err(|e| e.to_string())?;

    let baseline_path = root.join("conformance/test262-parse.txt");
    if update {
        std::fs::write(&baseline_path, &list).map_err(|e| e.to_string())?;
        println!(
            "wrote {} expected failures to {}",
            failures.len(),
            baseline_path.display()
        );
        return Ok(true);
    }
    let in_scope: BTreeSet<&str> = cases.iter().map(|c| c.id.as_str()).collect();
    let known: BTreeSet<String> = std::fs::read_to_string(&baseline_path)
        .unwrap_or_default()
        .lines()
        .map(str::trim)
        .filter(|l| !l.is_empty() && in_scope.contains(l))
        .map(String::from)
        .collect();
    let new: Vec<_> = failures.keys().filter(|k| !known.contains(*k)).collect();
    let fixed: Vec<_> = known
        .iter()
        .filter(|k| !failures.contains_key(*k))
        .collect();
    for t in new.iter().take(200) {
        println!("NEW FAILURE ({}): {t}", failures[*t]);
    }
    for t in fixed.iter().take(200) {
        println!("NOW PASSING (remove from baseline): {t}");
    }
    if !new.is_empty() || !fixed.is_empty() {
        eprintln!(
            "{} new failures, {} newly passing. If intended: cargo xtask test262 --update-baseline",
            new.len(),
            fixed.len()
        );
        return Ok(false);
    }
    Ok(true)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn frontmatter() {
        let m = parse_meta(
            "/*---\nesid: x\ndescription: >\n  a: b\nflags: [onlyStrict, async]\nincludes:\n  - a.js\nnegative:\n  phase: parse\n  type: SyntaxError\n---*/\n",
        );
        assert!(m.flags.contains("onlyStrict") && m.flags.contains("async"));
        assert_eq!(m.negative_phase.as_deref(), Some("parse"));
        assert_eq!(parse_meta("var x;"), Meta::default());
        let m = parse_meta("/*---\nnegative:\n  phase: runtime\n---*/");
        assert_eq!(m.negative_phase.as_deref(), Some("runtime"));
    }
}
