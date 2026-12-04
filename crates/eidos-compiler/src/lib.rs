use serde::{Deserialize, Deserializer};
use std::collections::{BTreeMap, BTreeSet};
use std::path::Path;

fn unique_map<'de, D, V>(d: D) -> Result<BTreeMap<String, V>, D::Error>
where
    D: Deserializer<'de>,
    V: Deserialize<'de>,
{
    struct Visitor<V>(std::marker::PhantomData<V>);
    impl<'de, V: Deserialize<'de>> serde::de::Visitor<'de> for Visitor<V> {
        type Value = BTreeMap<String, V>;
        fn expecting(&self, f: &mut std::fmt::Formatter) -> std::fmt::Result {
            f.write_str("an object with unique keys")
        }
        fn visit_map<M: serde::de::MapAccess<'de>>(
            self,
            mut map: M,
        ) -> Result<Self::Value, M::Error> {
            let mut out = BTreeMap::new();
            while let Some((key, value)) = map.next_entry::<String, V>()? {
                if out.insert(key.clone(), value).is_some() {
                    return Err(serde::de::Error::custom(format!("duplicate name: {key}")));
                }
            }
            Ok(out)
        }
    }
    d.deserialize_map(Visitor(std::marker::PhantomData))
}
#[derive(Debug, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct App {
    pub name: String,
    pub identifier: Option<String>,
    pub title: String,
    pub width: f32,
    pub height: f32,
    #[serde(default, deserialize_with = "unique_map")]
    pub state: BTreeMap<String, Scalar>,
    #[serde(default, deserialize_with = "unique_map")]
    pub computed: BTreeMap<String, String>,
    pub root: Node,
}
#[derive(Debug, Deserialize, Clone)]
#[serde(untagged)]
pub enum Scalar {
    Text(String),
    Number(f64),
    Bool(bool),
}
impl Scalar {
    pub fn text(&self) -> String {
        match self {
            Self::Text(s) => s.clone(),
            Self::Number(n) => n.to_string(),
            Self::Bool(b) => b.to_string(),
        }
    }
}
#[derive(Debug, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Node {
    pub id: String,
    pub kind: Kind,
    #[serde(default)]
    pub text: String,
    pub binding: Option<String>,
    pub on_press: Option<Action>,
    #[serde(default)]
    pub style: Style,
    #[serde(default)]
    pub children: Vec<Node>,
}
#[derive(Debug, Deserialize, Clone, Copy, PartialEq)]
#[serde(rename_all = "lowercase")]
pub enum Kind {
    Column,
    Row,
    Text,
    Button,
    Input,
    Toggle,
}
impl Kind {
    pub fn code(self) -> u32 {
        self as u32
    }
}
#[derive(Debug, Deserialize, Default)]
#[serde(deny_unknown_fields)]
pub struct Style {
    pub gap: Option<f32>,
    pub padding: Option<f32>,
    pub grow: Option<f32>,
    pub width: Option<f32>,
    pub height: Option<f32>,
}
#[derive(Debug, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Action {
    pub kind: ActionKind,
    pub state: String,
    pub value: Option<Scalar>,
}
#[derive(Debug, Deserialize, PartialEq)]
#[serde(rename_all = "lowercase")]
pub enum ActionKind {
    Increment,
    Toggle,
    Set,
}
fn identifier(s: &str) -> bool {
    !s.is_empty()
        && s.bytes()
            .enumerate()
            .all(|(i, c)| c.is_ascii_alphabetic() || c == b'_' || (i > 0 && c.is_ascii_digit()))
}
fn refs(s: &str) -> Result<Vec<&str>, String> {
    let mut names = Vec::new();
    let mut tail = s;
    while let Some(i) = tail.find(['{', '}']) {
        if tail.as_bytes()[i] == b'}' {
            return Err("unmatched closing brace in template".into());
        }
        tail = &tail[i + 1..];
        let end = tail.find('}').ok_or("unclosed template reference")?;
        if !identifier(&tail[..end]) {
            return Err("invalid template reference".into());
        }
        names.push(&tail[..end]);
        tail = &tail[end + 1..];
    }
    Ok(names)
}
pub fn parse(source: &str) -> Result<App, String> {
    let app: App = serde_json::from_str(source).map_err(|e| e.to_string())?;
    app.validate()?;
    Ok(app)
}
impl App {
    pub fn identifier(&self) -> String {
        self.identifier.clone().unwrap_or_else(|| {
            if self
                .name
                .as_bytes()
                .first()
                .is_some_and(u8::is_ascii_alphabetic)
                && self.name.bytes().all(|c| c.is_ascii_alphanumeric())
            {
                format!("dev.eidos.{}", self.name)
            } else {
                format!(
                    "dev.eidos.encoded.n{}",
                    self.name
                        .bytes()
                        .map(|c| format!("{c:02x}"))
                        .collect::<String>()
                )
            }
        })
    }
    pub fn validate(&self) -> Result<(), String> {
        let app_identifier = self.identifier();
        if app_identifier.len() > 128
            || app_identifier.split('.').count() < 2
            || !app_identifier.split('.').all(|part| {
                !part.is_empty()
                    && part.len() <= 63
                    && part.as_bytes()[0].is_ascii_alphabetic()
                    && part.bytes().all(|c| c.is_ascii_alphanumeric())
            })
        {
            return Err(
                "identifier must be a reverse-DNS name with letter-led ASCII segments".into(),
            );
        }
        if !identifier(&self.name) {
            return Err("app name must be an ASCII identifier".into());
        }
        if !(self.width.is_finite()
            && self.height.is_finite()
            && self.width > 0.0
            && self.height > 0.0)
        {
            return Err("window dimensions must be finite and positive".into());
        }
        if self.title.contains('\0') {
            return Err("title cannot contain NUL".into());
        }
        let mut known = BTreeSet::new();
        for (name, value) in &self.state {
            if !identifier(name) {
                return Err(format!("invalid state name: {name}"));
            }
            if value.text().contains('\0') || matches!(value,Scalar::Number(v) if !v.is_finite()) {
                return Err(format!("invalid state value: {name}"));
            }
            known.insert(name.as_str());
        }
        let mut pending = self.computed.clone();
        for (name, text) in &pending {
            if !identifier(name) || known.contains(name.as_str()) {
                return Err(format!("invalid or duplicate computed name: {name}"));
            }
            if text.contains('\0') {
                return Err("template cannot contain NUL".into());
            }
            refs(text)?;
        }
        // Resolve dependency order independently of object key ordering.
        while !pending.is_empty() {
            let ready: Vec<_> = pending
                .iter()
                .filter(|(_, v)| refs(v).unwrap().iter().all(|r| known.contains(r)))
                .map(|(k, _)| k.clone())
                .collect();
            if ready.is_empty() {
                return Err(format!(
                    "unknown or cyclic computed reference: {}",
                    pending.keys().next().unwrap()
                ));
            }
            for name in ready {
                known.insert(self.computed.get_key_value(&name).unwrap().0.as_str());
                pending.remove(&name);
            }
        }
        let mut ids = BTreeSet::new();
        self.validate_node(&self.root, &known, &mut ids, 0)
    }
    fn validate_node(
        &self,
        n: &Node,
        known: &BTreeSet<&str>,
        ids: &mut BTreeSet<String>,
        depth: usize,
    ) -> Result<(), String> {
        if depth > 64 {
            return Err("node tree exceeds 64 levels".into());
        }
        if !identifier(&n.id) || !ids.insert(n.id.clone()) {
            return Err(format!("invalid or duplicate node id: {}", n.id));
        }
        if n.text.contains('\0') {
            return Err(format!("{}: text cannot contain NUL", n.id));
        }
        if matches!(n.kind, Kind::Input | Kind::Toggle) && n.text.contains(['{', '}']) {
            return Err(format!(
                "{}: input and toggle labels are static and cannot contain template references",
                n.id
            ));
        }
        for r in refs(&n.text)? {
            if !known.contains(r) {
                return Err(format!("{}: unknown reference {r}", n.id));
            }
        }
        for v in [
            n.style.gap,
            n.style.padding,
            n.style.grow,
            n.style.width,
            n.style.height,
        ]
        .into_iter()
        .flatten()
        {
            if !v.is_finite() || v < 0.0 {
                return Err(format!(
                    "{}: style dimensions must be finite and nonnegative",
                    n.id
                ));
            }
        }
        if !matches!(n.kind, Kind::Column | Kind::Row) && !n.children.is_empty() {
            return Err(format!("{}: only rows and columns accept children", n.id));
        }
        if let Some(binding) = &n.binding {
            let state = self
                .state
                .get(binding)
                .ok_or(format!("{}: unknown binding {binding}", n.id))?;
            if !matches!(
                (n.kind, state),
                (Kind::Input, Scalar::Text(_)) | (Kind::Toggle, Scalar::Bool(_))
            ) {
                return Err(format!(
                    "{}: input needs a string binding; toggle needs a boolean binding",
                    n.id
                ));
            }
        } else if matches!(n.kind, Kind::Input | Kind::Toggle) {
            return Err(format!("{}: control requires binding", n.id));
        }
        if let Some(a) = &n.on_press {
            if n.kind != Kind::Button {
                return Err(format!("{}: on_press requires a button", n.id));
            }
            let current = self
                .state
                .get(&a.state)
                .ok_or(format!("{}: unknown action state {}", n.id, a.state))?;
            match (&a.kind, current, &a.value) {
                (ActionKind::Toggle, Scalar::Bool(_), None) => {}
                (ActionKind::Increment, Scalar::Number(_), None | Some(Scalar::Number(_))) => {}
                (ActionKind::Set, Scalar::Text(_), Some(Scalar::Text(_)))
                | (ActionKind::Set, Scalar::Number(_), Some(Scalar::Number(_)))
                | (ActionKind::Set, Scalar::Bool(_), Some(Scalar::Bool(_))) => {}
                _ => return Err(format!("{}: action value/type mismatch", n.id)),
            }
            if a.value.as_ref().is_some_and(|v| v.text().contains('\0')) {
                return Err("action value cannot contain NUL".into());
            }
        }
        for child in &n.children {
            self.validate_node(child, known, ids, depth + 1)?;
        }
        Ok(())
    }
    pub fn nodes(&self) -> Vec<(&Node, i32)> {
        fn walk<'a>(n: &'a Node, parent: i32, out: &mut Vec<(&'a Node, i32)>) {
            let id = out.len() as i32;
            out.push((n, parent));
            for c in &n.children {
                walk(c, id, out);
            }
        }
        let mut out = Vec::new();
        walk(&self.root, -1, &mut out);
        out
    }
}
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Target {
    Macos,
    Ios,
    Ipados,
    Windows,
    Linux,
    Android,
}
impl Target {
    pub fn parse(s: &str) -> Result<Self, String> {
        match s {
            "macos" => Ok(Self::Macos),
            "ios" => Ok(Self::Ios),
            "ipados" => Ok(Self::Ipados),
            "windows" => Ok(Self::Windows),
            "linux" => Ok(Self::Linux),
            "android" => Ok(Self::Android),
            _ => Err(format!("unknown target: {s}")),
        }
    }
    pub fn name(self) -> &'static str {
        match self {
            Self::Macos => "macos",
            Self::Ios => "ios",
            Self::Ipados => "ipados",
            Self::Windows => "windows",
            Self::Linux => "linux",
            Self::Android => "android",
        }
    }
}
// Octal byte escapes cannot absorb following hexadecimal digits in C source.
fn c_string(s: &str) -> String {
    let mut out = String::from("\"");
    for b in s.bytes() {
        match b {
            b'"' => out.push_str("\\\""),
            b'\\' => out.push_str("\\\\"),
            b'?' => out.push_str("\\077"),
            32..=126 => out.push(b as char),
            _ => out.push_str(&format!("\\{b:03o}")),
        }
    }
    out.push('"');
    out
}
fn float(n: f32) -> String {
    format!("{n:?}f")
}
fn runtime_source(app: &App) -> String {
    let mut out =
        String::from("#include \"generated_app.h\"\nint eidos_configure(EidosApp *app) {\n");
    for (name, value) in &app.state {
        out.push_str(&format!(
            "  if (!eidos_signal(app, {}, {})) return 0;\n",
            c_string(name),
            c_string(&value.text())
        ));
    }
    let mut pending = app.computed.clone();
    let mut known: BTreeSet<_> = app.state.keys().cloned().collect();
    while !pending.is_empty() {
        let ready: Vec<_> = pending
            .iter()
            .filter(|(_, v)| refs(v).unwrap().iter().all(|r| known.contains(*r)))
            .map(|(k, _)| k.clone())
            .collect();
        for name in ready {
            let v = pending.remove(&name).unwrap();
            out.push_str(&format!(
                "  if (!eidos_computed(app, {}, {})) return 0;\n",
                c_string(&name),
                c_string(&v)
            ));
            known.insert(name);
        }
    }
    for (id, (n, parent)) in app.nodes().iter().enumerate() {
        let text = if matches!(n.kind, Kind::Input | Kind::Toggle) {
            format!("{{{}}}", n.binding.as_ref().unwrap())
        } else {
            n.text.clone()
        };
        let s = &n.style;
        out.push_str(&format!("  EidosStyle style{id} = {{{},{},{},{},{}}};\n  if (!eidos_node(app, {id}, {parent}, {}, {}, style{id})) return 0;\n",float(s.gap.unwrap_or(0.0)),float(s.padding.unwrap_or(0.0)),float(s.grow.unwrap_or(0.0)),float(s.width.unwrap_or(-1.0)),float(s.height.unwrap_or(-1.0)),n.kind.code(),c_string(&text)));
    }
    out.push_str("  return 1;\n}\n");
    out
}
fn copy_tree(src: &Path, dst: &Path) -> Result<(), String> {
    std::fs::create_dir_all(dst).map_err(|e| e.to_string())?;
    let mut paths = std::fs::read_dir(src)
        .map_err(|e| format!("{}: {e}", src.display()))?
        .map(|e| e.map(|e| e.path()))
        .collect::<Result<Vec<_>, _>>()
        .map_err(|e| e.to_string())?;
    paths.sort();
    for path in paths {
        let dest = dst.join(path.file_name().unwrap());
        if path.is_dir() {
            copy_tree(&path, &dest)?;
        } else {
            std::fs::copy(&path, &dest).map_err(|e| e.to_string())?;
        }
    }
    Ok(())
}
fn native_string(s: &str, target: Target) -> String {
    if matches!(target, Target::Linux | Target::Windows) {
        return c_string(s);
    }
    let mut out = String::from("\"");
    for c in s.chars() {
        match c {
            '"' => out.push_str("\\\""),
            '\\' => out.push_str("\\\\"),
            '\n' => out.push_str("\\n"),
            '\r' => out.push_str("\\r"),
            '\t' => out.push_str("\\t"),
            c if c.is_control() => {
                if target == Target::Android {
                    out.push_str(&format!("\\u{:04x}", c as u32));
                } else {
                    out.push_str(&format!("\\u{{{:x}}}", c as u32));
                }
            }
            c => out.push(c),
        }
    }
    out.push('"');
    out
}
pub fn native_source(app: &App, target: Target) -> (&'static str, String) {
    let (file,mut out)=match target {
        Target::Macos|Target::Ios|Target::Ipados=>("GeneratedApp.swift",String::from("func buildUI(_ host: EidosHost) {\n")),
        Target::Android=>("GeneratedApp.java",String::from("package dev.eidos;\nfinal class GeneratedApp {\n  static void buildUI(EidosHost host) {\n")),
        Target::Linux=>("generated_ui.c",String::from("#include \"host.h\"\nvoid build_ui(EidosHost *host) {\n")),
        Target::Windows=>("generated_ui.cpp",String::from("#include \"host.h\"\nvoid buildUI(EidosHost& host) {\n")),
    };
    for (id, (n, parent)) in app.nodes().iter().enumerate() {
        let (action, state, arg) = if let Some(a) = &n.on_press {
            (
                match a.kind {
                    ActionKind::Set => 0,
                    ActionKind::Increment => 1,
                    ActionKind::Toggle => 2,
                },
                a.state.as_str(),
                a.value.as_ref().map(Scalar::text).unwrap_or_else(|| {
                    if a.kind == ActionKind::Increment {
                        "1".into()
                    } else {
                        String::new()
                    }
                }),
            )
        } else {
            (-1, "", String::new())
        };
        let prefix = if target == Target::Linux {
            "eidos_host_node(host, "
        } else {
            "host.node("
        };
        let suffix = if matches!(target, Target::Macos | Target::Ios | Target::Ipados) {
            ")\n"
        } else {
            ");\n"
        };
        out.push_str(&format!(
            "  {prefix}{id}, {parent}, {}, {}, {}, {action}, {}, {}{suffix}",
            n.kind.code(),
            native_string(&n.text, target),
            native_string(n.binding.as_deref().unwrap_or(""), target),
            native_string(state, target),
            native_string(&arg, target)
        ));
    }
    out.push_str("}\n");
    if target == Target::Android {
        out.push_str("}\n");
    }
    (file, out)
}
fn android_title(title: &str) -> String {
    let mut escaped = String::from("\"");
    for c in title.chars() {
        match c {
            '&' => escaped.push_str("&amp;"),
            '<' => escaped.push_str("&lt;"),
            '>' => escaped.push_str("&gt;"),
            '\\' => escaped.push_str("\\\\"),
            '"' => escaped.push_str("\\\""),
            '@' => escaped.push_str("\\@"),
            '?' => escaped.push_str("\\?"),
            c if c.is_control() => escaped.push_str(&format!("\\u{:04x}", c as u32)),
            c => escaped.push(c),
        }
    }
    escaped.push('"');
    format!("<resources><string name=\"eidos_app_title\" formatted=\"false\">{escaped}</string></resources>\n")
}
pub fn build(app: &App, target: Target, out: &Path, repository: &Path) -> Result<(), String> {
    app.validate()?;
    if out.exists()
        && std::fs::read_dir(out)
            .map_err(|e| e.to_string())?
            .next()
            .is_some()
    {
        return Err(format!("output directory is not empty: {}", out.display()));
    }
    let backend = if matches!(target, Target::Macos | Target::Ios | Target::Ipados) {
        "apple"
    } else {
        target.name()
    };
    copy_tree(&repository.join("backends").join(backend), out)?;
    if target == Target::Android {
        let path = out.join("AndroidManifest.xml");
        let manifest = std::fs::read_to_string(&path).map_err(|e| e.to_string())?;
        let manifest = manifest
            .replace(
                "package=\"dev.eidos\"",
                &format!("package=\"{}\"", app.identifier()),
            )
            .replace(
                "android:name=\".EidosHost\"",
                "android:name=\"dev.eidos.EidosHost\"",
            );
        let manifest = manifest.replace(
            "android:label=\"Eidos\"",
            "android:label=\"@string/eidos_app_title\"",
        );
        std::fs::write(path, manifest).map_err(|e| e.to_string())?;
        let resources = out.join("res/values");
        std::fs::create_dir_all(&resources).map_err(|e| e.to_string())?;
        std::fs::write(resources.join("strings.xml"), android_title(&app.title))
            .map_err(|e| e.to_string())?;
    }
    std::fs::copy(repository.join("include/eidos.h"), out.join("eidos.h"))
        .map_err(|e| e.to_string())?;
    let header=format!("#ifndef EIDOS_GENERATED_APP_H\n#define EIDOS_GENERATED_APP_H\n#include \"eidos.h\"\n#define EIDOS_APP_IDENTIFIER {}\n#define EIDOS_TITLE {}\n#define EIDOS_WIDTH {}\n#define EIDOS_HEIGHT {}\n#define EIDOS_NODE_COUNT {}\n#ifdef __cplusplus\nextern \"C\" {{\n#endif\nint eidos_configure(EidosApp *app);\nconst char *eidos_app_title(void);\n#ifdef __cplusplus\n}}\n#endif\n#endif\n",c_string(&app.identifier()),c_string(&app.title),app.width,app.height,app.nodes().len());
    std::fs::write(out.join("generated_app.h"), header).map_err(|e| e.to_string())?;
    let source = format!(
        "{}\nconst char *eidos_app_title(void) {{ return {}; }}\n",
        runtime_source(app),
        c_string(&app.title)
    );
    std::fs::write(out.join("generated_app.c"), source).map_err(|e| e.to_string())?;
    let (file, source) = native_source(app, target);
    std::fs::write(out.join(file), source).map_err(|e| e.to_string())?;
    let manifest = serde_json::json!({"format":1,"name":app.name,"title":app.title,"identifier":app.identifier(),"target":target.name(),"node_count":app.nodes().len(),"runtime":"eidos-runtime","source":"generated_app.c"});
    std::fs::write(
        out.join("eidos-build.json"),
        serde_json::to_string_pretty(&manifest).unwrap() + "\n",
    )
    .map_err(|e| e.to_string())?;
    Ok(())
}
#[cfg(test)]
mod tests {
    use super::*;
    const BASE: &str = r#"{"name":"hello","title":"Hello","width":640,"height":480,"state":{"count":0},"root":{"id":"root","kind":"column","children":[{"id":"label","kind":"text","text":"Count: {count}"},{"id":"add","kind":"button","text":"Add","on_press":{"kind":"increment","state":"count"}}]}}"#;
    #[test]
    fn android_title_escapes_xml_and_resource_syntax() {
        let xml = android_title("@? \" & < > 日本語 \\ end\n");
        assert!(xml.contains(r#"\@\? \" &amp; &lt; &gt; 日本語 \\ end\u000a"#));
        assert!(xml.contains("formatted=\"false\""));
    }
    #[test]
    fn control_labels_reject_templates() {
        let mut app = parse(include_str!("../../../examples/bindings/app.eidos")).unwrap();
        app.root.children[0].text = "{name}".into();
        assert!(app.validate().unwrap_err().contains("labels are static"));
        app.root.children[0].text = "Name".into();
        app.root.children[1].text = "{enabled}".into();
        assert!(app.validate().unwrap_err().contains("labels are static"));
    }
    #[test]
    fn platform_identifiers_are_safe_and_unique() {
        let app = parse(BASE).unwrap();
        assert_eq!(app.identifier(), "dev.eidos.hello");
        let mut app = app;
        app.name = "hello_world".into();
        assert_eq!(
            app.identifier(),
            "dev.eidos.encoded.n68656c6c6f5f776f726c64"
        );
        app.identifier = Some("org.example.Counter".into());
        assert!(app.validate().is_ok());
        for id in [
            "single",
            "org..example",
            "org.1app",
            "org.bad_name",
            "org.bad-name",
            "org.example\"",
            "org.日本",
        ] {
            app.identifier = Some(id.into());
            assert!(app.validate().is_err(), "{id}");
        }
    }
    #[test]
    fn valid_and_deterministic() {
        let a = parse(BASE).unwrap();
        assert_eq!(runtime_source(&a), runtime_source(&a));
        assert_eq!(a.nodes().len(), 3);
        for t in [
            Target::Macos,
            Target::Ios,
            Target::Ipados,
            Target::Windows,
            Target::Linux,
            Target::Android,
        ] {
            assert!(native_source(&a, t).1.contains("host"));
        }
    }
    #[test]
    fn rejects_duplicates_and_unknowns() {
        assert!(parse(&BASE.replace("\"count\":0", "\"count\":0,\"count\":1")).is_err());
        assert!(parse(&BASE.replace("\"label\"", "\"root\"")).is_err());
        assert!(parse(&BASE.replace("{count}", "{missing}")).is_err());
        assert!(parse(&BASE.replace("\"width\":640", "\"width\":-1")).is_err());
        assert!(parse(&BASE.replace("\"title\":", "\"typo\":")).is_err());
    }
    #[test]
    fn rejects_wrong_action_and_binding() {
        assert!(parse(&BASE.replace("\"increment\"", "\"toggle\"")).is_err());
        assert!(parse(&BASE.replace("\"text\",\"text\"", "\"input\",\"text\"")).is_err());
    }
    #[test]
    fn escaping() {
        assert_eq!(c_string("a\n\"\\é"), "\"a\\012\\\"\\\\\\303\\251\"");
        assert_eq!(native_string("\\(evil)", Target::Macos), "\"\\\\(evil)\"");
    }
    #[test]
    fn computed_topological_order() {
        let a = parse(&BASE.replace(
            "\"root\":",
            "\"computed\":{\"a\":\"{z}\",\"z\":\"{count}\"},\"root\":",
        ))
        .unwrap();
        let s = runtime_source(&a);
        assert!(s.find("\"z\", \"{count}\"").unwrap() < s.find("\"a\", \"{z}\"").unwrap());
        assert!(parse(&BASE.replace(
            "\"root\":",
            "\"computed\":{\"a\":\"{z}\",\"z\":\"{a}\"},\"root\":"
        ))
        .is_err());
    }
}

#[cfg(test)]
mod generation_tests {
    use super::*;
    use std::sync::atomic::{AtomicUsize, Ordering};
    static NEXT: AtomicUsize = AtomicUsize::new(0);
    fn temp() -> std::path::PathBuf {
        std::env::temp_dir().join(format!(
            "eidos-generation-{}-{}",
            std::process::id(),
            NEXT.fetch_add(1, Ordering::Relaxed)
        ))
    }
    fn fixture() -> App {
        parse(include_str!("../../../examples/strings/app.eidos")).unwrap()
    }
    #[test]
    fn six_targets_emit_deterministically_and_c_compiles() {
        let root = Path::new(env!("CARGO_MANIFEST_DIR")).join("../..");
        let dir = temp();
        for target in [
            Target::Macos,
            Target::Ios,
            Target::Ipados,
            Target::Windows,
            Target::Linux,
            Target::Android,
        ] {
            let out = dir.join(target.name());
            build(&fixture(), target, &out, &root).unwrap();
            let manifest: serde_json::Value = serde_json::from_str(
                &std::fs::read_to_string(out.join("eidos-build.json")).unwrap(),
            )
            .unwrap();
            assert_eq!(manifest["identifier"], "dev.eidos.strings");
            if target == Target::Android {
                let xml = std::fs::read_to_string(out.join("AndroidManifest.xml")).unwrap();
                assert!(xml.contains("package=\"dev.eidos.strings\""));
                assert!(xml.contains("android:name=\"dev.eidos.EidosHost\""));
            }
            let twin = dir.join(format!("{}-twin", target.name()));
            build(&fixture(), target, &twin, &root).unwrap();
            for file in [
                "generated_app.c",
                "generated_app.h",
                "eidos-build.json",
                native_source(&fixture(), target).0,
            ] {
                assert_eq!(
                    std::fs::read(out.join(file)).unwrap(),
                    std::fs::read(twin.join(file)).unwrap()
                );
            }
            if cfg!(unix) {
                let result = std::process::Command::new("cc")
                    .args(["-std=c11", "-Wall", "-Wextra", "-Werror", "-fsyntax-only"])
                    .arg("-I")
                    .arg(&out)
                    .arg(out.join("generated_app.c"))
                    .output()
                    .expect("C compiler required for generated source check");
                assert!(
                    result.status.success(),
                    "{}",
                    String::from_utf8_lossy(&result.stderr)
                );
            }
        }
        std::fs::remove_dir_all(dir).unwrap();
    }
    #[test]
    fn invalid_app_writes_nothing_and_existing_output_survives() {
        let root = Path::new(env!("CARGO_MANIFEST_DIR")).join("../..");
        let out = temp();
        let mut app = fixture();
        app.width = -1.0;
        assert!(build(&app, Target::Macos, &out, &root).is_err());
        assert!(!out.exists());
        std::fs::create_dir_all(&out).unwrap();
        std::fs::write(out.join("keep"), "original").unwrap();
        assert!(build(&fixture(), Target::Macos, &out, &root).is_err());
        assert_eq!(
            std::fs::read_to_string(out.join("keep")).unwrap(),
            "original"
        );
        assert_eq!(std::fs::read_dir(&out).unwrap().count(), 1);
        std::fs::remove_dir_all(out).unwrap();
    }
}
