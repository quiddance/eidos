mod figma;
use eidos_compiler::Target;
use std::{
    path::{Path, PathBuf},
    process::Command,
};
const USAGE: &str = "eidos check PATH
eidos build PATH --target macos|ios|ipados|windows|linux|android --out DIR
eidos gallery [PATH] [--watch] [--tokens FILE] [--mode NAME]
eidos gallery --list-devices [--target TARGET]
eidos gallery [PATH] --target android|ios|ipados|ios-simulator|ipados-simulator [--device ID] [--doctor] [--watch [--tokens FILE] [--mode NAME]]
eidos bench --suite reactivity|layout --output json
eidos tokens figma FILE --out FILE.rs [--mode NAME]";
fn rust_manifest(path: &Path) -> Option<PathBuf> {
    if path.is_dir() {
        Some(path.join("Cargo.toml"))
    } else if path.extension().is_some_and(|e| e == "toml") {
        Some(path.into())
    } else {
        None
    }
}
fn run() -> Result<(), String> {
    let args: Vec<_> = std::env::args().skip(1).collect();
    let root = PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../..");
    match args.first().map(String::as_str) {
        Some("--help" | "-h" | "help") => {
            println!("{USAGE}");
            Ok(())
        }
        Some("tokens") if args.get(1).is_some_and(|s| s == "figma") => figma::run(&args[2..]),
        Some("gallery") => {
            let python = if cfg!(windows) { "python" } else { "python3" };
            let status = Command::new(python)
                .arg(root.join("scripts/gallery.py"))
                .arg(std::env::current_exe().map_err(|e| e.to_string())?)
                .args(&args[1..])
                .status()
                .map_err(|e| format!("cannot start Gallery with {python} ({e}). Install Python 3.9 or later from https://www.python.org/downloads/ and add {python} to PATH."))?;
            if !status.success() {
                std::process::exit(status.code().unwrap_or(1));
            }
            Ok(())
        }
        Some("check") if args.len() == 2 => {
            let path = Path::new(&args[1]);
            if let Some(manifest) = rust_manifest(path) {
                let status = Command::new("cargo")
                    .args(["check", "--manifest-path"])
                    .arg(manifest)
                    .status()
                    .map_err(|e| e.to_string())?;
                if !status.success() {
                    return Err("Rust application check failed".into());
                }
            } else {
                return Err("expected a Rust Cargo.toml file or application directory".into());
            }

            Ok(())
        }
        Some("build") if args.len() == 6 && args[2] == "--target" && args[4] == "--out" => {
            let path = Path::new(&args[1]);
            let target = Target::parse(&args[3])?;
            let output = Path::new(&args[5]);
            if let Some(manifest) = rust_manifest(path) {
                eidos_compiler::build_rust(&manifest, target, output, &root)?;
            } else {
                return Err("expected a Rust Cargo.toml file or application directory".into());
            }

            println!(
                "Prepared {} native project in {}",
                target.name(),
                output.display()
            );
            Ok(())
        }
        Some("bench") => {
            let status = Command::new("cargo")
                .current_dir(root)
                .args([
                    "run",
                    "--quiet",
                    "--release",
                    "-p",
                    "eidos",
                    "--example",
                    "conformance_bench",
                    "--",
                ])
                .args(&args[1..])
                .status()
                .map_err(|e| e.to_string())?;
            if status.success() {
                Ok(())
            } else {
                Err("benchmark failed".into())
            }
        }
        _ => Err(format!("usage:\n{USAGE}")),
    }
}
fn main() {
    if let Err(error) = run() {
        eprintln!("error: {error}");
        std::process::exit(1);
    }
}
