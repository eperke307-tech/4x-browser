use std::{
    env, fs,
    path::{Path, PathBuf},
};

fn copy_tree(source: &Path, destination: &Path) -> std::io::Result<()> {
    fs::create_dir_all(destination)?;
    for entry in fs::read_dir(source)? {
        let entry = entry?;
        let target = destination.join(entry.file_name());
        if entry.file_type()?.is_dir() {
            copy_tree(&entry.path(), &target)?;
        } else {
            fs::copy(entry.path(), target)?;
        }
    }
    Ok(())
}

fn find_loader_in_build(profile_dir: &Path, arch: &str) -> Option<PathBuf> {
    let builds = fs::read_dir(profile_dir.join("build/webview2-com-sys")).ok()?;
    for build in builds.flatten() {
        let path = build
            .path()
            .join("out")
            .join(arch)
            .join("WebView2Loader.dll");
        if path.is_file() {
            return Some(path);
        }
    }
    None
}

fn find_loader_in_registry(arch: &str) -> Option<PathBuf> {
    let cargo_home = env::var_os("CARGO_HOME")
        .map(PathBuf::from)
        .or_else(|| env::var_os("USERPROFILE").map(|home| PathBuf::from(home).join(".cargo")))?;
    let indexes = fs::read_dir(cargo_home.join("registry/src")).ok()?;
    for index in indexes.flatten() {
        let crates = fs::read_dir(index.path()).ok()?;
        for crate_dir in crates.flatten() {
            if !crate_dir
                .file_name()
                .to_string_lossy()
                .starts_with("webview2-com-sys-")
            {
                continue;
            }
            let path = crate_dir
                .path()
                .join(arch)
                .join("WebView2Loader.dll");
            if path.is_file() {
                return Some(path);
            }
        }
    }
    None
}

fn main() {
    if env::var("CARGO_CFG_TARGET_OS").as_deref() != Ok("windows") {
        return;
    }
    println!("cargo:rerun-if-env-changed=CARGO_HOME");
    let arch = match env::var("CARGO_CFG_TARGET_ARCH").as_deref() {
        Ok("x86_64") => "x64",
        Ok("aarch64") => "arm64",
        Ok("x86") => "x86",
        _ => return,
    };
    let Some(profile_dir) = env::var_os("OUT_DIR")
        .map(PathBuf::from)
        .and_then(|path| path.ancestors().nth(4).map(PathBuf::from))
    else {
        panic!("Could not determine the Cargo profile output directory");
    };
    let manifest_dir = PathBuf::from(env::var_os("CARGO_MANIFEST_DIR").expect("manifest directory"));
    let extension_source = manifest_dir.join("extensions");
    println!("cargo:rerun-if-changed={}", extension_source.display());
    if extension_source.join("ublock-origin-lite").join("manifest.json").is_file() {
        if let Err(error) = copy_tree(&extension_source, &profile_dir.join("extensions")) {
            panic!("Could not package uBlock Origin Lite: {error}");
        }
    }

    let loader = find_loader_in_build(&profile_dir, arch)
        .or_else(|| find_loader_in_registry(arch))
        .unwrap_or_else(|| panic!("WebView2Loader.dll was not found for {arch}"));
    let destination = profile_dir.join("WebView2Loader.dll");
    if let Err(error) = fs::copy(&loader, &destination) {
        panic!("Could not package WebView2Loader.dll: {error}");
    }
    println!("cargo:rerun-if-changed={}", loader.display());
}
