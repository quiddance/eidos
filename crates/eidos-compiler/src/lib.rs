//! Prepare a native host project from an Eidos application's Cargo manifest.
//!
//! For a build tool, parse the platform with [`Target::parse`] and pass the
//! result to [`build_rust`]. The CLI exposes the same operation as `eidos build`.
//! Run `scripts/build.py` on the generated directory to compile and link the app.
mod assets;
use serde::Deserialize;
use std::path::Path;

struct ProjectConfig {
    name: String,
    identifier: Option<String>,
    title: String,
    width: f32,
    height: f32,
}
impl ProjectConfig {
    fn identifier(&self) -> String {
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
    fn validate(&self) -> Result<(), String> {
        let id = self.identifier();
        if id.len() > 128
            || id.split('.').count() < 2
            || !id.split('.').all(|p| {
                !p.is_empty()
                    && p.len() <= 63
                    && p.as_bytes()[0].is_ascii_alphabetic()
                    && p.bytes().all(|c| c.is_ascii_alphanumeric())
            })
        {
            return Err("identifier must be a reverse-DNS name with letter-led ASCII segments (128 characters maximum)".into());
        }
        if self.title.contains('\0') {
            return Err("title cannot contain NUL".into());
        }
        if !self.width.is_finite()
            || !self.height.is_finite()
            || self.width <= 0.
            || self.height <= 0.
        {
            return Err("initial dimensions must be finite and positive".into());
        }
        Ok(())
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
#[derive(Deserialize, Default)]
#[serde(deny_unknown_fields)]
struct RustConfig {
    title: Option<String>,
    identifier: Option<String>,
    width: Option<f32>,
    height: Option<f32>,
    #[serde(default)]
    native: std::collections::BTreeMap<String, assets::Native>,
    #[serde(default)]
    apple: assets::Apple,
}
/// Copies a native host, ABI header and package assets to a new or empty directory.
///
/// `manifest` can be a package directory or its `Cargo.toml`. The package must
/// declare a `staticlib` target. Pass the Eidos checkout root as `repository`.
/// The generated `eidos-build.json` points back to the Rust package.
///
/// # Errors
///
/// Returns an error if Cargo cannot read the package, validation fails,
/// the output directory contains files or the generator cannot copy its inputs.
pub fn build_rust(
    manifest: &Path,
    target: Target,
    out: &Path,
    repository: &Path,
) -> Result<(), String> {
    let manifest = if manifest.is_dir() {
        manifest.join("Cargo.toml")
    } else {
        manifest.to_path_buf()
    };
    let manifest = manifest.canonicalize().map_err(|e| e.to_string())?;
    let result = std::process::Command::new("cargo")
        .args([
            "metadata",
            "--format-version",
            "1",
            "--no-deps",
            "--manifest-path",
        ])
        .arg(&manifest)
        .output()
        .map_err(|e| e.to_string())?;
    if !result.status.success() {
        return Err(String::from_utf8_lossy(&result.stderr).into_owned());
    }
    let metadata: serde_json::Value =
        serde_json::from_slice(&result.stdout).map_err(|e| e.to_string())?;
    let package = metadata["packages"]
        .as_array()
        .ok_or("cargo returned no packages")?
        .iter()
        .find(|p| {
            p["manifest_path"]
                .as_str()
                .and_then(|path| Path::new(path).canonicalize().ok())
                .as_ref()
                == Some(&manifest)
        })
        .ok_or("manifest is not a package")?;
    let name = package["name"].as_str().ok_or("package has no name")?;
    let library = package["targets"]
        .as_array()
        .ok_or("package has no targets")?
        .iter()
        .find(|t| {
            t["crate_types"]
                .as_array()
                .is_some_and(|types| types.iter().any(|t| t == "staticlib"))
        })
        .ok_or("application [lib] must include crate-type = [\"staticlib\"]")?;
    let config: RustConfig = if package["metadata"]["eidos"].is_null() {
        RustConfig::default()
    } else {
        serde_json::from_value(package["metadata"]["eidos"].clone()).map_err(|e| e.to_string())?
    };
    let assets = assets::prepare(
        manifest.parent().unwrap(),
        target.name(),
        &config.native,
        &config.apple,
    )?;
    let app = ProjectConfig {
        name: name.into(),
        identifier: config.identifier,
        title: config.title.unwrap_or_else(|| name.into()),
        width: config.width.unwrap_or(800.),
        height: config.height.unwrap_or(600.),
    };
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
    for (source, destination) in &assets.copies {
        let destination = out.join(destination);
        if source.is_dir() {
            copy_tree(source, &destination)?;
        } else {
            std::fs::create_dir_all(destination.parent().unwrap()).map_err(|e| e.to_string())?;
            std::fs::copy(source, destination).map_err(|e| e.to_string())?;
        }
    }
    std::fs::copy(
        repository.join("include/eidos_ui.h"),
        out.join("eidos_ui.h"),
    )
    .map_err(|e| e.to_string())?;
    if target == Target::Android {
        let path = out.join("AndroidManifest.xml");
        let xml = std::fs::read_to_string(&path).map_err(|e| e.to_string())?;
        let xml = xml
            .replace(
                "package=\"dev.eidos\"",
                &format!("package=\"{}\"", app.identifier()),
            )
            .replace(
                "android:name=\".EidosHost\"",
                "android:name=\"dev.eidos.EidosHost\" android:resizeableActivity=\"true\"",
            )
            .replace("</application>", &format!("<provider android:name=\"dev.eidos.EidosDragProvider\" android:authorities=\"{}.eidos.drag\" android:exported=\"false\" android:grantUriPermissions=\"true\"/></application>", app.identifier()))
            .replace(
                "android:label=\"Eidos\"",
                "android:label=\"@string/eidos_app_title\"",
            );
        std::fs::write(path, xml).map_err(|e| e.to_string())?;
        std::fs::create_dir_all(out.join("res/values")).map_err(|e| e.to_string())?;
        std::fs::write(
            out.join("res/values/strings.xml"),
            android_title(&app.title),
        )
        .map_err(|e| e.to_string())?;
    }
    let repository = repository.canonicalize().map_err(|e| e.to_string())?;
    let relative = manifest
        .strip_prefix(&repository)
        .unwrap_or(&manifest)
        .to_string_lossy()
        .replace('\\', "/");
    let build = serde_json::json!({"format":2,"frontend":"rust","target":target.name(),"name":name,"title":app.title,"identifier":app.identifier(),"width":app.width,"height":app.height,"cargo_manifest":relative,"cargo_package":name,"cargo_library":library["name"],"native":assets.native,"apple":assets.apple});
    std::fs::write(
        out.join("eidos-build.json"),
        serde_json::to_string_pretty(&build).unwrap() + "\n",
    )
    .map_err(|e| e.to_string())?;
    Ok(())
}

#[cfg(test)]
mod rust_project_tests {
    use super::*;
    #[test]
    fn rust_apps_prepare_all_native_hosts_without_a_runtime_declaration() {
        let root = Path::new(env!("CARGO_MANIFEST_DIR"))
            .join("../..")
            .canonicalize()
            .unwrap();
        let temporary =
            std::env::temp_dir().join(format!("eidos-rust-hosts-{}", std::process::id()));
        if temporary.exists() {
            std::fs::remove_dir_all(&temporary).unwrap();
        }
        for target in [
            Target::Macos,
            Target::Ios,
            Target::Ipados,
            Target::Windows,
            Target::Linux,
            Target::Android,
        ] {
            let out = temporary.join(target.name());
            build_rust(
                &root.join("examples/rust-task-manager/Cargo.toml"),
                target,
                &out,
                &root,
            )
            .unwrap();
            let metadata: serde_json::Value = serde_json::from_str(
                &std::fs::read_to_string(out.join("eidos-build.json")).unwrap(),
            )
            .unwrap();
            assert_eq!(metadata["frontend"], "rust");
            assert_eq!(
                metadata["cargo_manifest"],
                "examples/rust-task-manager/Cargo.toml"
            );
            assert_eq!(metadata["identifier"], "dev.eidos.tasks");
            assert!(out.join("eidos_ui.h").is_file());
            assert!(std::fs::read_to_string(out.join("eidos_ui.h"))
                .unwrap()
                .contains("eidos_ui_focus(EidosUi *app, EidosBytes snapshot)"));
            assert!(std::fs::read_to_string(out.join("eidos_ui.h"))
                .unwrap()
                .contains("eidos_ui_shortcut(EidosUi *app, EidosBytes invocation)"));
            assert!(std::fs::read_to_string(out.join("eidos_ui.h"))
                .unwrap()
                .contains("eidos_ui_environment(EidosUi *app, EidosBytes snapshot)"));
            let dialogs_source = match target {
                Target::Macos | Target::Ios | Target::Ipados => "NativeDialogs.swift",
                Target::Android => "NativeDialogs.java",
                Target::Windows | Target::Linux => "dialogs.h",
            };
            assert!(out.join(dialogs_source).is_file());
            let editing_sources: &[&str] = match target {
                Target::Macos | Target::Ios | Target::Ipados => &[
                    "NativeEditor.swift",
                    "NativePickers.swift",
                    "NativeSplit.swift",
                ],
                Target::Android => &[
                    "NativeEditor.java",
                    "NativePickers.java",
                    "NativeSplitDivider.java",
                ],
                Target::Windows | Target::Linux => &["editor.h", "pickers.h", "divider.h"],
            };
            for source in editing_sources {
                assert!(out.join(source).is_file(), "missing {source}");
            }

            let header = std::fs::read_to_string(out.join("eidos_ui.h")).unwrap();
            for export in [
                "eidos_ui_pointer_v2",
                "eidos_ui_gesture",
                "eidos_ui_transfer",
                "eidos_ui_menu",
                "eidos_window_claim",
                "eidos_ui_window_token",
                "eidos_window_event",
                "eidos_windows_shutdown",
                "eidos_ui_host_capabilities",
            ] {
                assert!(header.contains(export), "missing {export}");
            }
            let service_source = match target {
                Target::Macos | Target::Ios | Target::Ipados => "SystemServices.swift",
                Target::Android => "SystemServices.java",
                Target::Windows | Target::Linux => "system_services.h",
            };
            assert!(
                out.join(service_source).is_file(),
                "missing {service_source}"
            );
            let file_source = match target {
                Target::Macos | Target::Ios | Target::Ipados => "FileDialogs.swift",
                Target::Android => "FileDialogs.java",
                Target::Windows | Target::Linux => "file_dialogs.h",
            };
            assert!(out.join(file_source).is_file(), "missing {file_source}");
            if matches!(target, Target::Windows | Target::Linux) {
                assert!(out.join("images.h").is_file());
            }
            assert!(!out.join("generated_app.c").exists());
            if matches!(target, Target::Macos | Target::Ios | Target::Ipados) {
                assert!(out.join("NativeInteractionEvents.swift").is_file());
            }
            if target == Target::Android {
                let manifest = std::fs::read_to_string(out.join("AndroidManifest.xml")).unwrap();
                assert_eq!(
                    manifest
                        .matches("android:name=\"dev.eidos.EidosDragProvider\"")
                        .count(),
                    1
                );
                assert_eq!(
                    manifest
                        .matches("android:authorities=\"dev.eidos.tasks.eidos.drag\"")
                        .count(),
                    1
                );
                assert!(manifest
                    .contains("android:exported=\"false\" android:grantUriPermissions=\"true\""));
                for source in [
                    "NativeInteractionEvents.java",
                    "NativeTransfers.java",
                    "NativeTransferData.java",
                    "EidosDragProvider.java",
                ] {
                    assert!(out.join(source).is_file(), "missing {source}");
                }
                assert!(std::fs::read_to_string(out.join("AndroidManifest.xml"))
                    .unwrap()
                    .contains("package=\"dev.eidos.tasks\""));
                assert!(out.join("res/values/strings.xml").is_file());
            }
            assert!(build_rust(
                &root.join("examples/rust-task-manager/Cargo.toml"),
                target,
                &out,
                &root
            )
            .is_err());
        }
        std::fs::remove_dir_all(temporary).unwrap();
    }
}

#[cfg(test)]
mod validation_tests {
    use super::*;
    fn config() -> ProjectConfig {
        ProjectConfig {
            name: "example".into(),
            identifier: None,
            title: "Example".into(),
            width: 640.,
            height: 480.,
        }
    }
    #[test]
    fn invalid_native_metadata_is_rejected() {
        let mut value = config();
        assert!(value.validate().is_ok());
        value.title = "NUL\0".into();
        assert!(value.validate().is_err());
        value.title = "Example".into();
        for dimension in [-1., 0., f32::NAN, f32::INFINITY] {
            value.width = dimension;
            assert!(value.validate().is_err());
        }
        value.width = 640.;
        for id in [
            "single",
            "org..bad",
            "org.1bad",
            "org.bad_name",
            "org.bad-name",
            "org.example\"",
        ] {
            value.identifier = Some(id.into());
            assert!(value.validate().is_err());
        }
        assert!(serde_json::from_str::<RustConfig>(r#"{"unknown":true}"#).is_err());
    }
    #[test]
    fn defaults_are_unique_and_android_titles_are_literal() {
        let mut first = config();
        first.name = "some-name".into();
        let mut second = config();
        second.name = "some_name".into();
        assert_ne!(first.identifier(), second.identifier());
        let xml = android_title("@? \" & < > 日本語 \\ end\n");
        assert!(xml.contains(r#"\@\? \" &amp; &lt; &gt; 日本語 \\ end\u000a"#));
        assert!(xml.contains("formatted=\"false\""));
    }
}
