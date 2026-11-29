//! Differential tests: compile each tests/e2e program with tsllvm and compare
//! with `node`. Stdout must match byte for byte, exit status must match, and
//! when Node dies of an uncaught error, tsllvm must report the same error
//! class. A timeout on either side is a failure.

use std::path::{Path, PathBuf};
use std::process::Command;
use std::time::{Duration, Instant};

use crate::proc::{Outcome, run};

fn error_class(stderr: &[u8]) -> Option<String> {
    let s = String::from_utf8_lossy(stderr);
    s.match_indices("Error:").find_map(|(i, _)| {
        let start = s[..i]
            .rfind(|c: char| !c.is_ascii_alphanumeric())
            .map_or(0, |j| j + 1);
        let name = &s[start..i + 5];
        name.starts_with(|c: char| c.is_ascii_uppercase())
            .then(|| name.to_string())
    })
}

fn tests(dir: &Path, out: &mut Vec<PathBuf>) {
    let Ok(entries) = std::fs::read_dir(dir) else {
        return;
    };
    for e in entries.flatten() {
        let p = e.path();
        if p.is_dir() {
            tests(&p, out);
        } else if p.extension().is_some_and(|x| x == "js" || x == "ts") {
            out.push(p);
        }
    }
}

fn diff(want: &[u8], got: &[u8]) -> String {
    let w = String::from_utf8_lossy(want);
    let g = String::from_utf8_lossy(got);
    let (wl, gl): (Vec<_>, Vec<_>) = (w.lines().collect(), g.lines().collect());
    let first = wl
        .iter()
        .zip(&gl)
        .position(|(a, b)| a != b)
        .unwrap_or(wl.len().min(gl.len()));
    let mut s = format!("stdout differs at line {}:\n", first + 1);
    for (tag, lines) in [("- node  ", &wl), ("+ tsllvm", &gl)] {
        for l in lines.iter().skip(first.saturating_sub(1)).take(4) {
            s.push_str(&format!("  {tag} {l:?}\n"));
        }
    }
    s
}

struct Ctx {
    tsllvm: PathBuf,
    node: String,
    opt: String,
    timeout: Duration,
    work: PathBuf,
}

fn check(i: usize, test: &Path, cx: &Ctx) -> Option<String> {
    let dir = cx.work.join(i.to_string());
    std::fs::create_dir_all(&dir).ok()?;
    let exe = dir.join("a.out");
    let built = run(
        Command::new(&cx.tsllvm)
            .arg("build")
            .arg(test)
            .arg("-o")
            .arg(&exe)
            .arg(format!("-O{}", cx.opt)),
        Duration::from_secs(180),
    );
    match built {
        Ok(Outcome { code: Some(0), .. }) => {}
        Ok(o) => {
            return Some(format!(
                "compile failed:\n{}",
                String::from_utf8_lossy(&o.stderr)
            ));
        }
        Err(e) => return Some(format!("cannot run tsllvm: {e}")),
    }
    let want = run(
        Command::new(&cx.node)
            .arg(test)
            .env_remove("NODE_OPTIONS")
            .env_remove("FORCE_COLOR")
            .env("NO_COLOR", "1"),
        cx.timeout,
    )
    .ok()?;
    let got = match run(&mut Command::new(&exe), cx.timeout) {
        Ok(o) => o,
        Err(e) => return Some(format!("cannot run executable: {e}")),
    };
    let mut msg = Vec::new();
    if want.timed_out || got.timed_out {
        msg.push(format!(
            "timeout: node={} tsllvm={}",
            want.timed_out, got.timed_out
        ));
    }
    if want.code != got.code {
        msg.push(format!(
            "exit status: node={:?} tsllvm={:?}",
            want.code, got.code
        ));
    }
    if want.stdout != got.stdout {
        msg.push(diff(&want.stdout, &got.stdout));
    }
    if want.code != Some(0) && error_class(&want.stderr) != error_class(&got.stderr) {
        msg.push(format!(
            "error class: node={:?} tsllvm={:?}",
            error_class(&want.stderr),
            error_class(&got.stderr)
        ));
    }
    if msg.is_empty() {
        return None;
    }
    if !got.stderr.is_empty() {
        let tail = &got.stderr[got.stderr.len().saturating_sub(2000)..];
        msg.push(format!("tsllvm stderr:\n{}", String::from_utf8_lossy(tail)));
    }
    Some(msg.join("\n"))
}

pub fn main(args: &[String]) -> Result<bool, String> {
    let root = crate::root();
    let mut cx = Ctx {
        tsllvm: root.join("target/ci/tsllvm"),
        node: "node".into(),
        opt: "2".into(),
        timeout: Duration::from_secs(30),
        work: std::env::temp_dir().join(format!("tsllvm-difftest-{}", std::process::id())),
    };
    let mut files = Vec::new();
    let mut it = args.iter();
    while let Some(a) = it.next() {
        match a.as_str() {
            "--opt" => cx.opt = it.next().ok_or("--opt needs a level")?.clone(),
            "--tsllvm" => cx.tsllvm = it.next().ok_or("--tsllvm needs a path")?.into(),
            "--node" => cx.node = it.next().ok_or("--node needs a path")?.clone(),
            s if s.starts_with('-') => return Err(format!("unknown flag {s}")),
            s => files.push(PathBuf::from(s)),
        }
    }
    if files.is_empty() {
        tests(&root.join("tests/e2e"), &mut files);
    }
    files.sort();
    if files.is_empty() {
        return Err("difftest: no tests found".into());
    }
    let t0 = Instant::now();
    let threads = std::thread::available_parallelism().map_or(2, |n| n.get());
    let indexed: Vec<(usize, &PathBuf)> = files.iter().enumerate().collect();
    let failures: Vec<(String, String)> = std::thread::scope(|s| {
        let cx = &cx;
        let handles: Vec<_> = indexed
            .chunks(indexed.len().div_ceil(threads).max(1))
            .map(|chunk| {
                s.spawn(move || {
                    chunk
                        .iter()
                        .filter_map(|(i, t)| check(*i, t, cx).map(|m| (t.display().to_string(), m)))
                        .collect::<Vec<_>>()
                })
            })
            .collect();
        handles
            .into_iter()
            .flat_map(|h| h.join().unwrap())
            .collect()
    });
    for (name, msg) in &failures {
        println!("FAIL {name}\n{msg}\n");
    }
    println!(
        "difftest [-O{}]: {}/{} passed in {:.1}s",
        cx.opt,
        files.len() - failures.len(),
        files.len(),
        t0.elapsed().as_secs_f64()
    );
    if failures.is_empty() {
        let _ = std::fs::remove_dir_all(&cx.work);
    } else {
        println!("artifacts kept in {}", cx.work.display());
    }
    Ok(failures.is_empty())
}
