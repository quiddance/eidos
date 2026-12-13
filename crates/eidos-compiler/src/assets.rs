use serde::{Deserialize, Serialize};
use std::{
    collections::BTreeMap,
    path::{Component, Path, PathBuf},
};

#[derive(Clone, Default, Deserialize, Serialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct Native {
    #[serde(default)]
    pub sources: Vec<String>,
    pub init: Option<String>,
    #[serde(default)]
    pub entry: Option<Entry>,
}
#[derive(Clone, Copy, Default, Deserialize, Serialize, PartialEq)]
#[serde(rename_all = "snake_case")]
pub(crate) enum Entry {
    #[default]
    Application,
    External,
}
#[derive(Default, Deserialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct Apple {
    pub entitlements: Option<String>,
    pub macos_entitlements: Option<String>,
    pub provisioning_profile: Option<String>,
    pub signing_identity: Option<String>,
    #[serde(default)]
    pub extensions: Vec<String>,
    #[serde(default)]
    pub info_plist: BTreeMap<String, serde_json::Value>,
}
pub(crate) struct Assets {
    pub copies: Vec<(PathBuf, String)>,
    pub native: Native,
    pub apple: serde_json::Value,
}
fn local(package: &Path, value: &str) -> Result<PathBuf, String> {
    if value.is_empty()
        || value.contains(['\\', '\0'])
        || Path::new(value)
            .components()
            .any(|c| !matches!(c, Component::Normal(_)))
    {
        return Err(format!(
            "native asset must be a package-relative path without traversal: {value}"
        ));
    }
    let path = package
        .join(value)
        .canonicalize()
        .map_err(|e| format!("asset {value}: {e}"))?;
    if !path.starts_with(package) {
        return Err(format!("asset escapes package: {value}"));
    }
    Ok(path)
}
fn check_tree(package: &Path, path: &Path) -> Result<(), String> {
    if !path
        .canonicalize()
        .map_err(|e| e.to_string())?
        .starts_with(package)
    {
        return Err("asset symlink escapes package".into());
    }
    if path.is_dir() {
        for item in std::fs::read_dir(path).map_err(|e| e.to_string())? {
            let path = item.map_err(|e| e.to_string())?.path();
            if std::fs::symlink_metadata(&path)
                .map_err(|e| e.to_string())?
                .file_type()
                .is_symlink()
            {
                return Err(format!(
                    "asset trees cannot contain symlinks: {}",
                    path.display()
                ));
            }
            check_tree(package, &path)?;
        }
    }
    Ok(())
}
pub(crate) fn prepare(
    package: &Path,
    target: &str,
    configs: &BTreeMap<String, Native>,
    apple: &Apple,
) -> Result<Assets, String> {
    for key in configs.keys() {
        if ![
            "apple", "macos", "ios", "ipados", "windows", "linux", "android",
        ]
        .contains(&key.as_str())
        {
            return Err(format!("unknown native target: {key}"));
        }
    }
    let is_apple = ["macos", "ios", "ipados"].contains(&target);
    let mut native = if is_apple {
        configs.get("apple").cloned().unwrap_or_default()
    } else {
        Native::default()
    };
    if let Some(specific) = configs.get(target) {
        native.sources.extend(specific.sources.clone());
        native.init = specific.init.clone().or(native.init);
        native.entry = specific.entry.or(native.entry);
    }
    if let Some(init) = &native.init {
        if init.is_empty()
            || !init.split('.').all(|s| {
                s.as_bytes()
                    .first()
                    .is_some_and(|b| b.is_ascii_alphabetic() || *b == b'_')
                    && s.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'_')
            })
            || (target != "android" && init.contains('.'))
        {
            return Err(
                "native init must be an identifier (Android may use a qualified static method)"
                    .into(),
            );
        }
    }
    native.entry = Some(native.entry.unwrap_or_default());
    let mut copies = Vec::new();
    let mut seen = std::collections::BTreeSet::new();
    let mut sources = Vec::new();
    for (index, value) in native.sources.iter().enumerate() {
        let path = local(package, value)?;
        if !seen.insert(path.clone()) {
            return Err(format!("duplicate native source directory: {value}"));
        }
        if !path.is_dir() {
            return Err(format!("native source must be a directory: {value}"));
        }
        check_tree(package, &path)?;
        let dest = format!("native/{index}");
        copies.push((path, dest.clone()));
        sources.push(dest);
    }
    native.sources = sources;
    let mut settings = serde_json::Map::new();
    if is_apple {
        let entitlements = if target == "macos" {
            apple
                .macos_entitlements
                .as_ref()
                .or(apple.entitlements.as_ref())
        } else {
            apple.entitlements.as_ref()
        };
        for (key, value) in [
            ("entitlements", entitlements),
            ("provisioning_profile", apple.provisioning_profile.as_ref()),
        ] {
            if let Some(value) = value {
                let path = local(package, value)?;
                if !path.is_file() {
                    return Err(format!("{key} must be a file"));
                }
                let dest = format!(
                    "packaging/{key}.{}",
                    if key == "entitlements" {
                        "plist"
                    } else {
                        "mobileprovision"
                    }
                );
                copies.push((path, dest.clone()));
                settings.insert(key.into(), dest.into());
            }
        }
        if let Some(identity) = &apple.signing_identity {
            if identity.is_empty() || identity.contains('\0') {
                return Err("invalid signing identity".into());
            }
            settings.insert("signing_identity".into(), identity.clone().into());
        }
        for key in apple.info_plist.keys() {
            if [
                "CFBundleIdentifier",
                "CFBundleExecutable",
                "CFBundleName",
                "CFBundlePackageType",
            ]
            .contains(&key.as_str())
            {
                return Err(format!("reserved Info.plist key: {key}"));
            }
        }
        settings.insert(
            "info_plist".into(),
            serde_json::to_value(&apple.info_plist).unwrap(),
        );
        let mut extensions = Vec::new();
        for (i, value) in apple.extensions.iter().enumerate() {
            let path = local(package, value)?;
            if !path.is_dir() || path.extension().and_then(|e| e.to_str()) != Some("appex") {
                return Err("embedded extension must be an .appex directory".into());
            }
            check_tree(package, &path)?;
            let dest = format!("packaging/extensions/{i}.appex");
            copies.push((path, dest.clone()));
            extensions.push(dest);
        }
        settings.insert(
            "extensions".into(),
            serde_json::to_value(extensions).unwrap(),
        );
    }
    Ok(Assets {
        copies,
        native,
        apple: settings.into(),
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    fn directory() -> PathBuf {
        use std::sync::atomic::{AtomicUsize, Ordering};
        static NEXT: AtomicUsize = AtomicUsize::new(0);
        let path = std::env::temp_dir().join(format!(
            "eidos-assets-{}-{}-{}",
            NEXT.fetch_add(1, Ordering::Relaxed),
            std::process::id(),
            std::time::SystemTime::now()
                .duration_since(std::time::UNIX_EPOCH)
                .unwrap()
                .as_nanos()
        ));
        std::fs::create_dir_all(path.join("native")).unwrap();
        path.canonicalize().unwrap()
    }
    #[test]
    fn package_assets_and_shared_sources_are_portable() {
        let root = directory();
        std::fs::write(root.join("native/extension.swift"), "import AppKit").unwrap();
        let mut configs = BTreeMap::from([(
            "apple".into(),
            Native {
                sources: vec!["native".into()],
                init: Some("registerBrowser".into()),
                entry: Some(Entry::External),
            },
        )]);
        configs.insert(
            "macos".into(),
            Native {
                init: Some("targetInit".into()),
                ..Native::default()
            },
        );
        let result = prepare(&root, "macos", &configs, &Apple::default()).unwrap();
        assert_eq!(result.native.sources, vec!["native/0"]);
        assert!(result.native.entry == Some(Entry::External));
        assert_eq!(result.copies[0].0, root.join("native"));
        configs
            .get_mut("macos")
            .unwrap()
            .sources
            .push("native".into());
        assert!(prepare(&root, "macos", &configs, &Apple::default()).is_err());
        std::fs::remove_dir_all(root).unwrap();
    }
    #[test]
    fn rejects_escape_bad_init_and_reserved_identity_before_copy() {
        let root = directory();
        for path in ["../outside", "/tmp", "native/../native", "native\\escape"] {
            assert!(local(&root, path).is_err());
        }
        let configs = BTreeMap::from([(
            "linux".into(),
            Native {
                init: Some("register();".into()),
                ..Native::default()
            },
        )]);
        assert!(prepare(&root, "linux", &configs, &Apple::default()).is_err());
        let apple = Apple {
            info_plist: BTreeMap::from([("CFBundleIdentifier".into(), "wrong".into())]),
            ..Apple::default()
        };
        assert!(prepare(&root, "macos", &BTreeMap::new(), &apple).is_err());
        #[cfg(unix)]
        {
            std::os::unix::fs::symlink("/tmp", root.join("escape")).unwrap();
            assert!(local(&root, "escape").is_err());
        }
        std::fs::remove_dir_all(root).unwrap();
    }
    #[test]
    fn macos_entitlements_do_not_leak_to_mobile_packages() {
        let root = directory();
        std::fs::write(root.join("macos.plist"), "<plist><dict/></plist>").unwrap();
        std::fs::write(root.join("common.plist"), "<plist><dict/></plist>").unwrap();
        let mut apple = Apple {
            macos_entitlements: Some("macos.plist".into()),
            ..Apple::default()
        };
        let mac = prepare(&root, "macos", &BTreeMap::new(), &apple).unwrap();
        assert_eq!(mac.apple["entitlements"], "packaging/entitlements.plist");
        assert!(mac
            .copies
            .iter()
            .any(|(source, _)| source == &root.join("macos.plist")));
        for target in ["ios", "ipados"] {
            let mobile = prepare(&root, target, &BTreeMap::new(), &apple).unwrap();
            assert!(mobile.apple.get("entitlements").is_none());
            assert!(mobile.copies.is_empty());
        }
        apple.entitlements = Some("common.plist".into());
        let ios = prepare(&root, "ios", &BTreeMap::new(), &apple).unwrap();
        assert!(ios
            .copies
            .iter()
            .any(|(source, _)| source == &root.join("common.plist")));
        let mac = prepare(&root, "macos", &BTreeMap::new(), &apple).unwrap();
        assert!(mac
            .copies
            .iter()
            .any(|(source, _)| source == &root.join("macos.plist")));
        apple.macos_entitlements = Some("../outside.plist".into());
        assert!(prepare(&root, "macos", &BTreeMap::new(), &apple).is_err());
        std::fs::remove_dir_all(root).unwrap();
    }
}
