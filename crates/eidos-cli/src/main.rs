use eidos_compiler::{parse, Target};
use std::path::PathBuf;
fn run() -> Result<(), String> {
    let args: Vec<_> = std::env::args().skip(1).collect();
    let root = PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../..");
    match args.first().map(String::as_str) {
        Some("--help" | "-h" | "help") => {
            println!("eidos check FILE\neidos build FILE --target macos|ios|ipados|windows|linux|android --out DIR\neidos bench --suite reactivity|layout --output json");
            Ok(())
        },
        Some("check") if args.len()==2=>{let source=std::fs::read_to_string(&args[1]).map_err(|e|format!("{}: {e}",args[1]))?;let app=parse(&source).map_err(|e|format!("{}: {e}",args[1]))?;println!("{}: valid ({} nodes)",args[1],app.nodes().len());Ok(())},
        Some("build") if args.len()==6 && args[2]=="--target" && args[4]=="--out"=>{let source=std::fs::read_to_string(&args[1]).map_err(|e|format!("{}: {e}",args[1]))?;let app=parse(&source).map_err(|e|format!("{}: {e}",args[1]))?;let target=Target::parse(&args[3])?;eidos_compiler::build(&app,target,&PathBuf::from(&args[5]),&root)?;println!("Generated {} native source in {}",target.name(),args[5]);Ok(())},
        Some("bench")=>{let status=std::process::Command::new("cargo").current_dir(root).args(["run","--quiet","--release","-p","eidos-runtime","--example","conformance_bench","--"]).args(&args[1..]).status().map_err(|e|e.to_string())?;if status.success(){Ok(())}else{Err("benchmark failed".into())}},
        _=>Err("usage: eidos check FILE | eidos build FILE --target macos|ios|ipados|windows|linux|android --out DIR | eidos bench --suite reactivity|layout --output json".into()),
    }
}
fn main() {
    if let Err(e) = run() {
        eprintln!("error: {e}");
        std::process::exit(1);
    }
}
