use eidos_figma::generate;
use std::fs;

pub fn run(args: &[String]) -> Result<(), String> {
    let [input, flag, output, rest @ ..] = args else {
        return Err(super::USAGE.into());
    };
    let mode = match rest {
        [] => None,
        [key, name] if key == "--mode" && !name.is_empty() => Some(name.as_str()),
        _ => return Err(super::USAGE.into()),
    };
    if flag != "--out" || !output.ends_with(".rs") || input == output {
        return Err(super::USAGE.into());
    }
    let json = fs::read_to_string(input).map_err(|e| format!("{input}: {e}"))?;
    let rust = generate(&json, mode).map_err(|e| format!("{input}: {e}"))?;
    fs::write(output, rust).map_err(|e| format!("{output}: {e}"))
}
