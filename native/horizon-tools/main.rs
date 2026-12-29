// SPDX-License-Identifier: GPL-3.0-only
//! Headless Decoctum adapter over Horizon's existing launcher core.
use horizon_launcher::{
    backend,
    browser::{self, horizon, installed, java, Source},
    native_mods, native_source, packs, rust_toolchain,
};
use horizon_mods::{index::native, Content, Package};
use serde::Deserialize;
use serde_json::{json, Value};
use std::{
    fs,
    path::{Component, Path, PathBuf},
};

const PROFILE: &str = include_str!("decoctum-engine-profile.json");
const GAME_PATCHES: &[(&str, &str)] = &[
    (
        "horizon-explicit-metal.patch",
        include_str!("horizon-explicit-metal.patch"),
    ),
    (
        "horizon-raid-uuid-resolver.patch",
        include_str!("horizon-raid-uuid-resolver.patch"),
    ),
];
fn configure_engine_patches() -> Result<(), String> {
    let profile: Value = serde_json::from_str(PROFILE).map_err(error)?;
    if profile["horizon_mixins_revision"] != native_mods::MIXINS_REV {
        return Err("Embedded engine profile differs from the native mixins revision.".into());
    }
    let patches = profile["patches"]
        .as_array()
        .ok_or("Missing pinned engine patches")?;
    let mut plan = Vec::new();
    for entry in patches.iter().filter(|p| p["component"] == "game") {
        let name = entry["name"].as_str().ok_or("Missing engine patch name")?;
        let content = GAME_PATCHES
            .iter()
            .find(|(n, _)| *n == name)
            .ok_or("Engine profile names an unknown game patch")?
            .1;
        plan.push((
            name,
            content,
            entry["sha256"]
                .as_str()
                .ok_or("Missing engine patch SHA256")?,
        ));
    }
    if plan.len() != GAME_PATCHES.len() {
        return Err("Engine profile must pin every embedded game patch exactly once.".into());
    }
    native_source::configure(
        profile["horizon_revision"]
            .as_str()
            .ok_or("Missing source pin")?,
        &plan,
    )
}
#[derive(Debug, Deserialize)]
#[serde(deny_unknown_fields)]
struct Request {
    action: String,
    home: PathBuf,
    base_build: PathBuf,
    path: Option<PathBuf>,
    id: Option<String>,
    enabled: Option<bool>,
    order: Option<Vec<String>>,
    profile: Option<String>,
    base_provenance: Option<PathBuf>,
}
fn error(e: impl std::fmt::Display) -> String {
    e.to_string()
}
fn require_absolute(path: &Path) -> Result<(), String> {
    if !path.is_absolute() || path.components().any(|p| matches!(p, Component::ParentDir)) {
        return Err(format!(
            "An absolute path without '..' is required: {}",
            path.display()
        ));
    }
    Ok(())
}
fn absolute_existing(path: &Path) -> Result<PathBuf, String> {
    require_absolute(path)?;
    path.canonicalize().map_err(error)
}
fn require_storage_root(path: &Path, root: Option<&Path>) -> Result<(), String> {
    if let Some(root) = root.filter(|root| !path.starts_with(root)) {
        return Err(format!("Managed files must stay within {}.", root.display()));
    }
    Ok(())
}
fn engine_files() -> [String; 3] {
    [
        native_mods::Target::Client.binary(),
        format!("horizon-prepare{}", std::env::consts::EXE_SUFFIX),
        "research-lock.json".into(),
    ]
}
fn safe_id(id: &str) -> Result<&str, String> {
    if id.is_empty() || id == "." || id == ".." || id.contains(['/', '\\', ':', '\n', '\r']) {
        return Err("An id must be one plain filename or package id.".into());
    }
    Ok(id)
}
/// Refuse links, including dangling links, in every file/folder a mutation may touch.
fn no_links(path: &Path, depth: usize) -> Result<(), String> {
    let meta = match fs::symlink_metadata(path) {
        Ok(m) => m,
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => return Ok(()),
        Err(e) => return Err(error(e)),
    };
    if meta.file_type().is_symlink() {
        return Err(format!(
            "Linked managed paths are refused: {}",
            path.display()
        ));
    }
    if meta.is_dir() {
        if depth > 48 {
            return Err("Managed directory nesting is too deep.".into());
        }
        for item in fs::read_dir(path).map_err(error)? {
            no_links(&item.map_err(error)?.path(), depth + 1)?;
        }
    }
    Ok(())
}
/// OS advisory locks serialize separate helper processes and release automatically on crash.
fn process_lock(path: &Path) -> Result<fs::File, String> {
    no_links(path, 0)?;
    let mut options = fs::OpenOptions::new();
    options.read(true).write(true).create(true);
    #[cfg(unix)]
    {
        use std::os::unix::fs::OpenOptionsExt;
        options.custom_flags(libc::O_NOFOLLOW);
    }
    let file = options.open(path).map_err(error)?;
    match file.try_lock() {
        Ok(()) => {}
        Err(fs::TryLockError::WouldBlock) => return Err("Another helper is changing this instance or building in this cache; retry after it finishes.".into()),
        Err(fs::TryLockError::Error(err)) => return Err(error(err)),
    }
    Ok(file)
}

fn check_managed(home: &Path) -> Result<(), String> {
    for p in [
        "options.txt",
        "horizon-graphics.txt",
        "horizon-mods.txt",
        "mod-browser.json",
        "mod-browser",
        java::MODS_DIR,
        native_mods::INSTALLED,
        "resourcepacks",
        "shaderpacks",
    ] {
        no_links(&home.join(p), 0)?;
    }
    Ok(())
}
fn required_id(req: &Request) -> Result<&str, String> {
    safe_id(req.id.as_deref().ok_or("This action requires id.")?)
}
fn required_path(req: &Request) -> Result<PathBuf, String> {
    absolute_existing(
        req.path
            .as_deref()
            .ok_or("This action requires an absolute path.")?,
    )
}
fn enabled(req: &Request) -> Result<bool, String> {
    req.enabled
        .ok_or("This action requires enabled: true or false.".into())
}
fn atomic_copy(from: &Path, to: &Path) -> Result<(), String> {
    if to.exists() {
        return Err(format!(
            "{} already exists; remove it explicitly first.",
            to.display()
        ));
    }
    fs::create_dir_all(to.parent().ok_or("Missing destination directory")?).map_err(error)?;
    let stage = to.with_extension(format!("{}.part", std::process::id()));
    fs::copy(from, &stage).map_err(error)?;
    fs::rename(&stage, to).map_err(error)
}
fn validate_content(
    home: &Path,
    path: &Path,
    manifest: &horizon_mods::Manifest,
) -> Result<(), String> {
    let content = Content::read(path, manifest)?;
    for other in horizon_mods::manifest::find(&home.join(java::MODS_DIR)) {
        let package = Package::read(&other)?;
        if !java::is_enabled(home, &package.manifest.id) {
            continue;
        }
        let installed = Content::read(&other, &package.manifest)?;
        if let Some(reason) = horizon_mods::content::clash(
            (&manifest.id, &content.namespaces),
            (&package.manifest.id, &installed.namespaces),
        ) {
            return Err(reason);
        }
    }
    Ok(())
}

fn install_local(home: &Path, path: &Path) -> Result<Value, String> {
    if !native::is_file(path) {
        return Err(
            "Only .hmod and .hnmod packages are accepted; Java JARs are not native mods.".into(),
        );
    }
    let is_native = native::holds(path);
    let (id, version, title, dir) = if is_native {
        let b = native::Bundle::read(path)?;
        if Package::has_manifest(path) {
            let package = Package::read(path)?;
            if package.wasm.is_some() {
                return Err(native::WASM_GONE.into());
            }
            validate_content(home, path, &package.manifest)?;
        }
        let profile: Value = serde_json::from_str(PROFILE).map_err(error)?;
        if b.manifest.game
            != profile["minecraft"]
                .as_str()
                .ok_or("Missing profile game")?
        {
            return Err("This native mod targets another Minecraft version.".into());
        }
        (
            b.manifest.id.clone(),
            b.manifest.version.clone(),
            b.manifest.id,
            native_mods::INSTALLED,
        )
    } else {
        if path.extension().is_some_and(|x| x == "hnmod") {
            return Err("A .hnmod must contain horizon-native.json.".into());
        }
        let p = Package::read(path)?;
        if p.wasm.is_some() {
            return Err(native::WASM_GONE.into());
        }
        validate_content(home, path, &p.manifest)?;
        (
            p.manifest.id,
            p.manifest.version,
            p.manifest.name,
            java::MODS_DIR,
        )
    };
    safe_id(&id)?;
    // A single id cannot silently replace a package in another native/content folder.
    if mod_rows(home)?.iter().any(|row| row["id"] == id) {
        return Err(format!("Mod {id} is already installed."));
    }
    let ext = if path.extension().is_some_and(|x| x == "hmod") {
        "hmod"
    } else {
        "hnmod"
    };
    let dir = if ext == "hmod" { java::MODS_DIR } else { dir };
    let to = home.join(dir).join(format!("{id}.{ext}"));
    atomic_copy(path, &to)?;
    if let Err(e) = java::set_enabled(home, &id, true) {
        let _ = fs::remove_file(&to);
        return Err(e);
    }
    Ok(json!({"ok":true,"id":id,"title":title,"version":version,"path":to,"native":is_native}))
}
/// Installed rows read only the saved registry: listing never refreshes it over the network.
fn cached_mod_index(home: &Path) -> Option<horizon_mods::index::Index> {
    use std::io::Read;
    const MAX: u64 = 16 << 20;
    let path = home.join("mod-browser/horizon-index.json");
    let metadata = fs::symlink_metadata(&path).ok()?;
    if !metadata.is_file() || metadata.len() > MAX {
        return None;
    }
    let mut text = String::new();
    fs::File::open(path)
        .ok()?
        .take(MAX + 1)
        .read_to_string(&mut text)
        .ok()?;
    if text.len() as u64 > MAX {
        return None;
    }
    horizon_mods::index::Index::parse(&text).ok()
}
fn installed_mod_metadata(
    index: Option<&horizon_mods::index::Index>,
    path: &Path,
    id: &str,
    version: &str,
    is_native: bool,
    bundle: Option<&native::Bundle>,
) -> Result<Value, String> {
    let mut metadata = json!({"source":"local","source_url":null,"page":"","license":null,"license_source":"unknown","title":null});
    if let Some(bundle) = bundle {
        let name = format!("mixins/{id}/LICENSE");
        if let Some(text) = bundle
            .files
            .get(&name)
            .filter(|b| b.len() <= 16 << 10)
            .and_then(|b| std::str::from_utf8(b).ok())
        {
            // Exact complete MIT notice in our two original ports, including its copyright.
            // A heading, a dependency's licence, or a modified notice is insufficient.
            let normalized = text.split_whitespace().collect::<Vec<_>>().join(" ");
            if horizon_mods::index::sha256(normalized.as_bytes())
                == "0da900982e9bbed278a5b6be3b97a0cdc87451dbc69c3e7d83af343e025ac7e0"
            {
                metadata["license"] = json!("MIT");
                metadata["license_source"] = json!(format!("package:{name}"));
            }
        }
    }
    let Some(project) = index.and_then(|i| i.project(id)).filter(|p| {
        p.kind
            == if is_native {
                horizon_mods::index::Kind::NativeMod
            } else {
                horizon_mods::index::Kind::Mod
            }
    }) else {
        return Ok(metadata);
    };
    let size = fs::metadata(path).map_err(error)?.len();
    let candidates: Vec<_> = project
        .versions
        .iter()
        .filter(|v| v.version == version && v.file.size == size)
        .collect();
    if candidates.is_empty() {
        return Ok(metadata);
    }
    let hash = horizon_mods::index::sha256_file(path)?;
    if candidates.iter().any(|v| v.file.sha256 == hash) {
        metadata["source"] = json!("Horizon");
        metadata["source_url"] = json!(project.source);
        // The registry's canonical page route, shared with the launcher browser.
        metadata["page"] = json!(format!("https://playhorizon.dev/mods/{}", project.id));
        metadata["license"] = json!(project.license);
        metadata["license_source"] = json!("registry-cache-artifact-sha256");
        metadata["title"] = json!(project.name);
    }
    Ok(metadata)
}
fn mod_rows(home: &Path) -> Result<Vec<Value>, String> {
    let index = cached_mod_index(home);
    let mut rows = Vec::new();
    for folder in [native_mods::INSTALLED, java::MODS_DIR] {
        for item in fs::read_dir(home.join(folder)).into_iter().flatten() {
            let path = item.map_err(error)?.path();
            if !native::is_file(&path) {
                continue;
            }
            let is_native = native::holds(&path);
            let bundle = is_native.then(|| native::Bundle::read(&path)).transpose()?;
            let (id, title, version) = if let Some(b) = &bundle {
                (
                    b.manifest.id.clone(),
                    b.manifest.id.clone(),
                    b.manifest.version.clone(),
                )
            } else {
                let p = Package::read(&path)?;
                (p.manifest.id, p.manifest.name, p.manifest.version)
            };
            if rows.iter().any(|r: &Value| r["id"] == id) {
                return Err(format!(
                    "Duplicate mod id {id}; remove the duplicate package before building."
                ));
            }
            let metadata = installed_mod_metadata(
                index.as_ref(),
                &path,
                &id,
                &version,
                is_native,
                bundle.as_ref(),
            )?;
            let (compatibility, dependencies) = if let Some(bundle) = &bundle {
                let manifest = bundle
                    .files
                    .iter()
                    .find(|(n, _)| n.ends_with("/horizon-mixin.toml"))
                    .and_then(|(_, b)| std::str::from_utf8(b).ok())
                    .and_then(|s| s.parse::<toml::Table>().ok());
                (
                    serde_json::to_value(&bundle.manifest).map_err(error)?,
                    manifest
                        .and_then(|mut t| t.remove("dependencies"))
                        .map(|v| serde_json::to_value(v).map_err(error))
                        .transpose()?
                        .unwrap_or(json!({})),
                )
            } else {
                (Value::Null, json!({}))
            };
            rows.push(json!({"id":id,"title":metadata["title"].as_str().unwrap_or(&title),"version":version,"enabled":java::is_enabled(home,&id),"path":path,"kind":if is_native {"native"} else {"content"},"source":metadata["source"],"source_url":metadata["source_url"],"page":metadata["page"],"license":metadata["license"],"license_source":metadata["license_source"],"compatibility":compatibility,"dependencies":dependencies,"config_supported":false}));
        }
    }
    rows.sort_by(|a, b| a["id"].as_str().cmp(&b["id"].as_str()));
    Ok(rows)
}
fn pack_rows(home: &Path) -> Vec<Value> {
    [packs::Kind::Resource,packs::Kind::Shader].into_iter().flat_map(|kind|packs::list(home,kind)).map(|p|json!({"id":p.file,"title":p.title,"description":p.description,"path":p.path,"enabled":p.enabled,"kind":if p.kind==packs::Kind::Resource {"resource"} else {"shader"}})).collect()
}
fn find_pack(home: &Path, id: &str) -> Result<packs::Pack, String> {
    packs::find(home, packs::Kind::Resource, id)
        .or_else(|_| packs::find(home, packs::Kind::Shader, id))
}
fn validate_managed_base(managed: &Path, base: &Path) -> Result<(), String> {
    if managed == base || managed.starts_with(base) {
        return Err(
            "Managed launcher storage must be separate from the existing engine build.".into(),
        );
    }
    if base.starts_with(managed) {
        let version = base
            .strip_prefix(managed.join("versions"))
            .ok()
            .filter(|p| p.components().count() == 1);
        let record = fs::read(base.join("native-mods.json"))
            .ok()
            .and_then(|b| serde_json::from_slice::<Value>(&b).ok());
        if version.is_none()
            || !base.join(".installed").is_file()
            || !engine_files()
                .iter()
                .all(|p| base.join(p).is_file())
            || !record.is_some_and(|r| {
                r["target"] == "client"
                    && r["horizon"]
                        .as_str()
                        .is_some_and(|s| s.len() == 40 && s.bytes().all(|b| b.is_ascii_hexdigit()))
            })
        {
            return Err(
                "Select a complete managed engine version, not its cache or staging directory."
                    .into(),
            );
        }
    }
    Ok(())
}
fn no_linked_ancestors(path: &Path) -> Result<(), String> {
    let mut cursor = PathBuf::new();
    for component in path.components() {
        cursor.push(component);
        match fs::symlink_metadata(&cursor) {
            Ok(metadata) if metadata.file_type().is_symlink() => {
                return Err(format!(
                    "Linked managed paths are refused: {}",
                    cursor.display()
                ));
            }
            Ok(_) => {}
            Err(e) if e.kind() == std::io::ErrorKind::NotFound => break,
            Err(e) => return Err(error(e)),
        }
    }
    Ok(())
}
fn managed_env(home: &Path, base: &Path, building: bool, storage_root: Option<&Path>) -> Result<(), String> {
    let managed = match std::env::var_os("HORIZON_LAUNCHER_HOME") {
        Some(p) => PathBuf::from(p),
        None => home.join(".decoctum-horizon-tools"),
    };
    require_absolute(&managed)?;
    no_linked_ancestors(&managed)?;
    let mut ancestor = managed.as_path();
    while !ancestor.exists() {
        ancestor = ancestor.parent().ok_or("No storage ancestor")?;
    }
    require_storage_root(&absolute_existing(ancestor)?, storage_root)?;
    fs::create_dir_all(&managed).map_err(error)?;
    let managed = absolute_existing(&managed)?;
    require_storage_root(&managed, storage_root)?;
    validate_managed_base(&managed, base)?;
    // Only compilation writes this cache. Content operations use the separately
    // checked game paths; traversing every Cargo artifact on each refresh can
    // take a minute on external storage and blocks all subsequent operations.
    if building {
        no_links(&managed, 0)?;
    } else {
        // Removal uses the scoped trash directory even without a compilation.
        no_linked_ancestors(&managed.join("trash"))?;
    }
    for name in ["HORIZON_NATIVE_SOURCE", "HORIZON_RUST_TOOLCHAIN"] {
        if let Some(path) = std::env::var_os(name) {
            require_storage_root(&absolute_existing(Path::new(&path))?, storage_root)?;
        }
    }
    std::env::set_var(
        "CLANG_MODULE_CACHE_PATH",
        managed.join("cache/clang-modules"),
    );
    std::env::set_var("XDG_CACHE_HOME", managed.join("cache"));
    std::env::set_var("TMPDIR", managed.join("tmp"));
    std::env::set_var("HORIZON_LAUNCHER_HOME", &managed);
    std::env::set_var("HORIZON_HOME", home);
    std::env::set_var("HORIZON_LAUNCHER_NO_SELF_UPDATE", "1");
    std::env::set_var("HORIZON_LAUNCHER_TRASH", managed.join("trash"));
    std::env::set_var("CARGO_BUILD_JOBS", "2");
    std::env::set_var("HORIZON_NATIVE_LOG_STDERR", "1");
    Ok(())
}
fn perform(req: Request) -> Result<Value, String> {
    let storage_root = std::env::var_os("DECOCTUM_STORAGE_ROOT")
        .map(|root| absolute_existing(Path::new(&root)))
        .transpose()?;
    let home = absolute_existing(&req.home)?;
    require_storage_root(&home, storage_root.as_deref())?;
    let base = absolute_existing(&req.base_build)?;
    let _operation_lock = process_lock(&home.join(".decoctum-horizon-tools.lock"))?;
    check_managed(&home)?;
    managed_env(&home, &base, req.action == "build", storage_root.as_deref())?;
    configure_engine_patches()?;
    let _lock = browser::lock_home(&home);
    match req.action.as_str() {
        "doctor" => {
            let profile: Value = serde_json::from_str(PROFILE).map_err(error)?;
            Ok(
                json!({"ok":true,"host":rust_toolchain::host().map(|h|h.target),"rust_version":rust_toolchain::VERSION,"rust_installed":rust_toolchain::installed().is_some(),"launcher_home":backend::data_dir(),"base_build":base,"base_executable":base.join(native_mods::Target::Client.binary()).is_file(),"local_source":native_mods::local_source_provenance(profile["horizon_revision"].as_str().ok_or("Missing source pin")?)?,"profile":profile,"config_editing":"unsupported: settings schemas vary by mod; edit documented JSON files manually"}),
            )
        }
        "catalog" => {
            let index = horizon::index()?;
            let mods:Vec<_>=index.projects.iter().filter(|p|matches!(p.kind,horizon_mods::index::Kind::Mod|horizon_mods::index::Kind::NativeMod)).map(|p| {
                let project=horizon::Registry.project(&p.id)?;
                let versions=horizon::Registry.versions(&project)?;
                let support=project.support();
                let choices:Vec<_>=versions.iter().map(|v|json!({"id":v.id,"blocked":v.blocked,"required":v.required,"game_versions":v.game_versions})).collect();
                Ok(json!({"id":p.id,"title":p.name,"summary":p.summary,"license":p.license,"source":p.source,"page":format!("https://playhorizon.dev/mods/{}",p.id),"kind":p.kind,"versions":p.versions,"choices":choices,"support":support.label(),"reason":support.reason(),"runtime_verified":false,"config_supported":false}))
            }).collect::<Result<Vec<_>,String>>()?;
            Ok(json!({"ok":true,"mods":mods}))
        }
        "mods-list" => Ok(json!({"ok":true,"mods":mod_rows(&home)?})),
        "mod-install" => {
            if req.path.is_some() {
                return install_local(&home, &required_path(&req)?);
            }
            let id = required_id(&req)?;
            let project = horizon::Registry.project(id)?;
            if project.kind != browser::Kind::Mod {
                return Err("This id is not a mod.".into());
            }
            let entries =
                horizon::install(&project, &home, &|s, f| eprintln!("{s}: {:.0}%", f * 100.))?;
            Ok(json!({"ok":true,"installed":entries,"mods":mod_rows(&home)?}))
        }
        "mod-update" => {
            let id = required_id(&req)?;
            let list = installed::Installed::load(&home);
            let entry = list.lookup(id).ok_or(
                "Local files have no verified registry update; import a new package explicitly.",
            )?;
            if entry.source != browser::SourceId::Horizon {
                return Err("Only Horizon registry updates are supported.".into());
            }
            let project = horizon::Registry.project(&entry.project)?;
            let entries =
                horizon::install(&project, &home, &|s, f| eprintln!("{s}: {:.0}%", f * 100.))?;
            Ok(json!({"ok":true,"installed":entries,"mods":mod_rows(&home)?}))
        }
        "mod-toggle" | "mod-remove" => {
            let id = required_id(&req)?;
            let rows = mod_rows(&home)?;
            let row = rows
                .iter()
                .find(|r| r["id"] == id)
                .ok_or("No installed mod with this id.")?;
            if req.action == "mod-toggle" {
                java::set_enabled(&home, id, enabled(&req)?)?;
            } else {
                let list = installed::Installed::load(&home);
                if list.lookup(id).is_some() {
                    installed::remove(&home, id)?;
                } else {
                    java::set_enabled(&home, id, false)?;
                    let path = PathBuf::from(row["path"].as_str().ok_or("Missing package path")?);
                    fs::remove_file(path).map_err(error)?;
                }
            }
            Ok(json!({"ok":true,"mods":mod_rows(&home)?}))
        }
        "build" => {
            let _build_lock = process_lock(&backend::data_dir().join(".native-build.lock"))?;
            require_storage_root(&base, storage_root.as_deref())?;
            let metadata: Value = serde_json::from_str(PROFILE).map_err(error)?;
            let revision = metadata["horizon_revision"]
                .as_str()
                .ok_or("Profile has no exact source revision.")?;
            let game = metadata["minecraft"]
                .as_str()
                .ok_or("Profile has no game version.")?;
            let base_info: Value =
                serde_json::from_slice(&fs::read(base.join("research-lock.json")).map_err(error)?)
                    .map_err(error)?;
            if base_info["minecraft"]["version"] != game {
                return Err("Base build game version does not match the validated profile.".into());
            }
            let profile =
                native_mods::Profile::parse(req.profile.as_deref().unwrap_or("performance"))
                    .ok_or("Unknown native build profile.")?;
            let rows = mod_rows(&home)?;
            let requested: Vec<_> = rows
                .iter()
                .filter(|r| r["enabled"] == true && r["kind"] == "native")
                .filter_map(|r| r["id"].as_str().map(str::to_string))
                .collect();
            let staged = if requested.is_empty() {
                let empty = backend::data_dir().join("empty-native-mods");
                fs::create_dir_all(&empty).map_err(error)?;
                if fs::read_dir(&empty).map_err(error)?.next().is_some() {
                    return Err("Empty native build folder is not empty.".into());
                }
                empty
            } else {
                native_mods::installed_mods(&home)?
            };
            let provenance_path = req
                .base_provenance
                .clone()
                .or_else(|| std::env::var_os("DECOCTUM_BASE_PROVENANCE").map(PathBuf::from));
            let supplied_revision = if let Some(path) = provenance_path {
                let path = absolute_existing(&path)?;
                let record: Value =
                    serde_json::from_slice(&fs::read(path).map_err(error)?).map_err(error)?;
                if record["base_build"].as_str() != base.to_str() {
                    return Err("Base provenance names a different build root.".into());
                }
                use sha2::{Digest, Sha256};
                let bytes =
                    fs::read(base.join(native_mods::Target::Client.binary())).map_err(error)?;
                let digest: String = Sha256::digest(&bytes)
                    .iter()
                    .map(|b| format!("{b:02x}"))
                    .collect();
                if record["executable_sha256"].as_str() != Some(&digest) {
                    return Err("Base executable differs from recorded provenance.".into());
                }
                Some(
                    record["horizon_revision"]
                        .as_str()
                        .ok_or("Base provenance has no source revision.")?
                        .to_string(),
                )
            } else {
                None
            };
            let actual_revision = supplied_revision.or_else(||fs::read_to_string(base.join(".horizon-revision")).ok().map(|s|s.trim().to_string()))
                .or_else(||fs::read(base.join("native-mods.json")).ok().and_then(|b|serde_json::from_slice::<Value>(&b).ok()).and_then(|v|v["horizon"].as_str().map(str::to_string)))
                .ok_or("Base build has no recorded source revision; add its verified .horizon-revision record before building.")?;
            let tag = native_mods::register_prepared_base(&base, &actual_revision)?;
            let version =
                native_mods::build_client_strict(&tag, &staged, revision, profile, |s| {
                    eprintln!("{}", s.label())
                })?;
            let root = backend::version_dir(&version)
                .canonicalize()
                .map_err(error)?;
            let record: Value =
                serde_json::from_slice(&fs::read(root.join("native-mods.json")).map_err(error)?)
                    .map_err(error)?;
            if record["left_out"].as_array().is_none_or(|v| !v.is_empty()) {
                return Err("Strict build refused: incomplete native build record.".into());
            }
            let mut built: Vec<_> = record["mods"]
                .as_array()
                .ok_or("Native build record has no mods.")?
                .iter()
                .filter_map(|r| r["id"].as_str().map(str::to_string))
                .collect();
            let mut expected = requested.clone();
            built.sort();
            expected.sort();
            if built != expected {
                return Err("Strict build refused: requested and compiled mod ids differ.".into());
            }
            Ok(
                json!({"ok":true,"build_root":root,"version":version,"mod_ids":built,"left_out":[],"horizon_revision":record["horizon"],"log_path":native_mods::log_path()}),
            )
        }
        "packs-list" => {
            Ok(json!({"ok":true,"packs":pack_rows(&home),"order":packs::resource_order(&home)}))
        }
        "pack-install" => {
            let p = packs::add(&home, &required_path(&req)?)?;
            Ok(
                json!({"ok":true,"id":p.file,"packs":pack_rows(&home),"order":packs::resource_order(&home)}),
            )
        }
        "pack-toggle" => {
            let p = find_pack(&home, required_id(&req)?)?;
            packs::set_enabled(&home, &p, enabled(&req)?)?;
            Ok(json!({"ok":true,"packs":pack_rows(&home),"order":packs::resource_order(&home)}))
        }
        "pack-order" => {
            let order = req
                .order
                .as_deref()
                .ok_or("This action requires order: [enabled pack ids, bottom first].")?;
            for id in order {
                safe_id(id)?;
            }
            packs::set_resource_order(&home, order)?;
            Ok(json!({"ok":true,"packs":pack_rows(&home),"order":packs::resource_order(&home)}))
        }
        "pack-remove" => {
            let p = find_pack(&home, required_id(&req)?)?;
            packs::remove(&home, &p)?;
            Ok(json!({"ok":true,"packs":pack_rows(&home),"order":packs::resource_order(&home)}))
        }
        _ => Err(format!("Unsupported action: {}", req.action)),
    }
}
fn run() -> Result<Value, String> {
    let args: Vec<_> = std::env::args_os().skip(1).collect();
    if args.len() != 2 || args[0] != "--request" {
        return Err("Usage: decoctum-horizon-tools --request /absolute/request.json".into());
    }
    let path = absolute_existing(Path::new(&args[1]))?;
    if fs::metadata(&path).map_err(error)?.len() > 1 << 20 {
        return Err("Request JSON exceeds 1 MiB.".into());
    }
    let req: Request = serde_json::from_slice(&fs::read(path).map_err(error)?).map_err(error)?;
    perform(req)
}
fn main() {
    match run() {
        Ok(value) => println!("{value}"),
        Err(e) => {
            eprintln!("{e}");
            println!("{}", json!({"ok":false,"error":e}));
            std::process::exit(1);
        }
    }
}
include!("decoctum-contract-tests.rs");
