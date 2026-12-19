use serde_json::{Map, Value};
use std::collections::{BTreeMap, HashSet};

type Result<T> = std::result::Result<T, String>;
type Tokens = BTreeMap<String, Token>;
struct Token {
    kind: Option<String>,
    value: Literal,
}
#[derive(Clone, Debug)]
pub enum Literal {
    Color(u32),
    Number(f32),
    Boolean(bool),
    Text(String),
    Alias(String),
}

fn object(v: &Value) -> Result<&Map<String, Value>> {
    v.as_object().ok_or_else(|| "expected an object".into())
}
fn string<'a>(v: &'a Value, key: &str) -> Result<&'a str> {
    v[key]
        .as_str()
        .filter(|s| !s.trim().is_empty())
        .ok_or_else(|| format!("missing or invalid {key}"))
}
fn insert(tokens: &mut Tokens, name: String, token: Token) -> Result<()> {
    if name.trim().is_empty() || name.contains('\0') || tokens.contains_key(&name) {
        return Err(format!("empty or duplicate token name {name:?}"));
    }
    tokens.insert(name, token);
    Ok(())
}

pub fn parse(json: &str, mode: Option<&str>) -> Result<Vec<(String, Literal)>> {
    let root: Value = serde_json::from_str(json).map_err(|e| e.to_string())?;
    let mut tokens = Tokens::new();
    if root["meta"].get("variables").is_some() {
        variables(&root["meta"], mode, &mut tokens)?;
    } else {
        if mode.is_some() {
            return Err("--mode requires a Figma local variables response".into());
        }
        group(&root, "", None, &mut tokens)?;
    }
    if tokens.is_empty() {
        return Err("no tokens found".into());
    }
    let mut entries = Vec::new();
    let mut emitted = HashSet::new();
    for name in tokens.keys() {
        let mut key = name;
        let mut chain = Vec::new();
        let mut seen = HashSet::new();
        let mut kind = None;
        loop {
            if !seen.insert(key) {
                return Err(format!("alias cycle at {key:?}"));
            }
            let token = tokens
                .get(key)
                .ok_or_else(|| format!("{name:?}: missing alias target {key:?}"))?;
            if let Some(k) = &token.kind {
                if kind.is_some_and(|expected| expected != k) {
                    return Err(format!("{name:?}: alias type mismatch at {key:?}"));
                }
                kind = Some(k);
            }
            chain.push((key, &token.value));
            match &token.value {
                Literal::Alias(target) => key = target,
                _ => break,
            }
        }
        for (key, value) in chain.into_iter().rev() {
            if emitted.insert(key) {
                entries.push((key.clone(), value.clone()));
            }
        }
    }
    Ok(entries)
}

pub fn generate(json: &str, mode: Option<&str>) -> Result<String> {
    let mut code = String::from(
        "pub fn design_tokens() -> eidos::DesignTokens {\n    let mut tokens = eidos::DesignTokens::new();\n",
    );
    for (key, value) in parse(json, mode)? {
        let expr = match value {
            Literal::Color(rgba) => format!("eidos::Color(0x{rgba:08x})"),
            Literal::Number(n) => format!("{n:?}_f32"),
            Literal::Boolean(b) => b.to_string(),
            Literal::Text(s) => format!("{s:?}"),
            Literal::Alias(target) => {
                code.push_str(&format!("    tokens.alias({key:?}, {target:?});\n"));
                continue;
            }
        };
        code.push_str(&format!("    tokens.set({key:?}, {expr});\n"));
    }
    code.push_str("    tokens\n}\n");
    Ok(code)
}

fn variables(meta: &Value, mode: Option<&str>, tokens: &mut Tokens) -> Result<()> {
    let vars = object(&meta["variables"])?;
    let mut selected = BTreeMap::new();
    let mut matched = false;
    for (id, c) in object(&meta["variableCollections"])? {
        let mut chosen = None;
        for m in c["modes"]
            .as_array()
            .ok_or_else(|| format!("{id}: missing modes"))?
        {
            if mode == Some(string(m, "name")?) {
                if chosen.is_some() {
                    return Err(format!("{id}: ambiguous mode {mode:?}"));
                }
                chosen = Some(string(m, "modeId")?);
                matched = true;
            }
        }
        selected.insert(id.as_str(), chosen.unwrap_or(string(c, "defaultModeId")?));
    }
    if let Some(name) = mode.filter(|_| !matched) {
        return Err(format!("unknown mode {name:?}"));
    }
    for var in vars.values() {
        let name = string(var, "name")?;
        let collection = string(var, "variableCollectionId")?;
        let id = *selected
            .get(collection)
            .ok_or_else(|| format!("{name}: missing collection {collection}"))?;
        let v = var["valuesByMode"]
            .get(id)
            .ok_or_else(|| format!("{name}: missing mode value {id}"))?;
        let kind = match string(var, "resolvedType")? {
            "COLOR" => "color",
            "FLOAT" => "number",
            "STRING" => "string",
            "BOOLEAN" => "boolean",
            k => return Err(format!("{name}: unsupported type {k}")),
        };
        let value = if v["type"] == "VARIABLE_ALIAS" {
            let target = string(v, "id")?;
            let target = vars
                .get(target)
                .ok_or_else(|| format!("{name}: missing alias target {target}"))?;
            Literal::Alias(string(target, "name")?.into())
        } else {
            literal(kind, v).map_err(|e| format!("{name}: {e}"))?
        };
        insert(
            tokens,
            name.into(),
            Token {
                kind: Some(kind.into()),
                value,
            },
        )?;
    }
    Ok(())
}

fn group(node: &Value, path: &str, inherited: Option<&str>, tokens: &mut Tokens) -> Result<()> {
    let fields = object(node).map_err(|_| format!("{path}: expected token or group"))?;
    let kind = if fields.contains_key("$type") {
        Some(string(node, "$type")?)
    } else {
        inherited
    };
    if let Some(v) = fields.get("$value") {
        if fields.keys().any(|k| !k.starts_with('$')) {
            return Err(format!("{path}: token also contains children"));
        }
        let value = if let Some(target) = v
            .as_str()
            .and_then(|s| s.strip_prefix('{')?.strip_suffix('}'))
        {
            Literal::Alias(target.trim_end_matches(".$root").replace('.', "/"))
        } else {
            literal(kind.ok_or_else(|| format!("{path}: missing $type"))?, v)
                .map_err(|e| format!("{path}: {e}"))?
        };
        return insert(
            tokens,
            path.into(),
            Token {
                kind: kind.map(String::from),
                value,
            },
        );
    }
    for (key, child) in fields {
        if key == "$root" {
            group(child, path, kind, tokens)?
        } else if !key.starts_with('$') {
            let child_path = if path.is_empty() {
                key.clone()
            } else {
                format!("{path}/{key}")
            };
            group(child, &child_path, kind, tokens)?;
        }
    }
    Ok(())
}

fn literal(kind: &str, v: &Value) -> Result<Literal> {
    let invalid = || format!("invalid {kind} value");
    let expr = match kind {
        "color" => Literal::Color(color(v)?),
        "boolean" => Literal::Boolean(v.as_bool().ok_or_else(invalid)?),
        "string" | "fontFamily" => {
            let value = v.as_str().ok_or_else(invalid)?;
            if value.contains('\0')
                || (kind == "fontFamily"
                    && (value.trim().is_empty() || value.chars().any(char::is_control)))
            {
                return Err(invalid());
            }
            Literal::Text(value.to_owned())
        }
        "fontWeight" if v.is_string() => {
            let weight = match v.as_str().unwrap() {
                "thin" | "hairline" => 100,
                "extra-light" | "ultra-light" => 200,
                "light" => 300,
                "normal" | "regular" | "book" => 400,
                "medium" => 500,
                "semi-bold" | "demi-bold" => 600,
                "bold" => 700,
                "extra-bold" | "ultra-bold" => 800,
                "black" | "heavy" => 900,
                "extra-black" | "ultra-black" => 950,
                _ => return Err(invalid()),
            };
            Literal::Number(weight as f32)
        }
        "number" | "dimension" | "fontWeight" => {
            let n = if kind == "dimension" {
                if v["unit"] != "px" {
                    return Err("expected dimension in px".into());
                }
                &v["value"]
            } else {
                v
            };
            let f = n.as_f64().ok_or_else(invalid)? as f32;
            if !f.is_finite()
                || (kind == "fontWeight" && (!(1.0..=1000.0).contains(&f) || f.fract() != 0.))
            {
                return Err(invalid());
            }
            Literal::Number(f)
        }
        _ => return Err(format!("unsupported type {kind}")),
    };
    Ok(expr)
}

fn channel(v: &Value) -> Result<u32> {
    let n = v
        .as_f64()
        .filter(|n| (0.0..=1.0).contains(n))
        .ok_or("expected color channel in 0..=1")?;
    Ok((n * 255.).round() as u32)
}
fn color(v: &Value) -> Result<u32> {
    if v.get("colorSpace").is_some() && v["colorSpace"] != "srgb" {
        return Err("expected srgb color".into());
    }
    let alpha = v
        .get("alpha")
        .or_else(|| v.get("a"))
        .map(channel)
        .transpose()?
        .unwrap_or(255);
    if let Some(c) = v.get("components") {
        let [r, g, b] = c.as_array().ok_or("expected components")?.as_slice() else {
            return Err("expected three components".into());
        };
        return Ok(channel(r)? << 24 | channel(g)? << 16 | channel(b)? << 8 | alpha);
    }
    if let Some(s) = v.as_str().or_else(|| v["hex"].as_str()) {
        let hex = s.strip_prefix('#').ok_or("expected #RRGGBB or #RRGGBBAA")?;
        let n = u32::from_str_radix(hex, 16).map_err(|_| "invalid hex color")?;
        return match hex.len() {
            6 => Ok(n << 8 | alpha),
            8 => Ok(n),
            _ => Err("expected #RRGGBB or #RRGGBBAA".into()),
        };
    }
    Ok(channel(&v["r"])? << 24 | channel(&v["g"])? << 16 | channel(&v["b"])? << 8 | alpha)
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;
    #[test]
    fn selects_modes_per_collection() {
        let mut data = json!({"meta":{
            "variableCollections":{
                "base":{"defaultModeId":"d","modes":[{"name":"Default","modeId":"d"}]},
                "ui":{"defaultModeId":"l","modes":[{"name":"Light","modeId":"l"},{"name":"Dark","modeId":"x"}]}
            },
            "variables":{
                "1":{"name":"palette/red","variableCollectionId":"base","resolvedType":"COLOR","valuesByMode":{"d":{"r":1,"g":0,"b":0,"a":0.5}}},
                "2":{"name":"accent","variableCollectionId":"ui","resolvedType":"COLOR","valuesByMode":{"l":{"r":0,"g":0,"b":0,"a":1},"x":{"type":"VARIABLE_ALIAS","id":"1"}}},
                "3":{"name":"visible","variableCollectionId":"base","resolvedType":"BOOLEAN","valuesByMode":{"d":true}},
                "4":{"name":"title","variableCollectionId":"base","resolvedType":"STRING","valuesByMode":{"d":"a\"b"}},
                "5":{"name":"size","variableCollectionId":"base","resolvedType":"FLOAT","valuesByMode":{"d":12}}
            }
        }});
        let json = data.to_string();
        assert!(generate(&json, None).unwrap().contains("0x000000ff"));
        let code = generate(&json, Some("Dark")).unwrap();
        for part in [
            r#"set("palette/red", eidos::Color(0xff000080))"#,
            r#"alias("accent", "palette/red")"#,
            r#"set("visible", true)"#,
            r#"set("title", "a\"b")"#,
            r#"set("size", 12.0_f32)"#,
        ] {
            assert!(code.contains(part), "{code}");
        }
        assert!(generate(&json, Some("Unknown"))
            .unwrap_err()
            .contains("unknown mode"));
        data["meta"]["variables"]["2"]["resolvedType"] = json!("STRING");
        assert!(generate(&data.to_string(), Some("Dark"))
            .unwrap_err()
            .contains("mismatch"));
    }

    #[test]
    fn dtcg() {
        let json = json!({
            "palette":{"$type":"color","a":{"$value":{"colorSpace":"srgb","components":[1,0.5,0],"alpha":0.2}},"b":{"$value":"#11223344"}},
            "accent":{"$value":"{palette.a}"},
            "space":{"$type":"dimension","$value":{"unit":"px","value":8}},
            "family":{"$type":"fontFamily","$value":"Inter"},
            "weight":{"$type":"fontWeight","$value":500}
        });
        let code = generate(&json.to_string(), None).unwrap();
        for part in [
            "0xff800033",
            "0x11223344",
            r#"alias("accent", "palette/a")"#,
            "8.0_f32",
            "Inter",
            "500.0_f32",
        ] {
            assert!(code.contains(part), "{code}");
        }
    }

    #[test]
    fn generated_gallery_theme_matches_the_example() {
        let json = include_str!("../../../examples/rust-gallery/tokens.json");
        let source = include_str!("../../../examples/rust-gallery/src/generated.rs");
        assert_eq!(generate(json, None).unwrap(), source);
        assert_eq!(
            literal("fontWeight", &json!("bold")).map(|v| matches!(v, Literal::Number(700.0))),
            Ok(true)
        );
    }

    #[test]
    fn rejects_invalid_graphs() {
        for (input, error) in [
            (json!({"a":{"$value":"{b}"},"b":{"$value":"{a}"}}), "cycle"),
            (json!({"a":{"$value":"{b}"}}), "missing alias"),
            (
                json!({"a":{"$type":"number","$value":"{b}"},"b":{"$type":"string","$value":"foo"}}),
                "mismatch",
            ),
            (
                json!({"a/b":{"$type":"number","$value":1},"a":{"b":{"$type":"number","$value":2}}}),
                "duplicate",
            ),
            (
                json!({"a":{"$type":"dimension","$value":{"value":1,"unit":"rem"}}}),
                "px",
            ),
        ] {
            assert!(generate(&input.to_string(), None)
                .unwrap_err()
                .contains(error));
        }
    }
}
