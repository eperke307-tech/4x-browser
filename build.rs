use std::{env, fs, path::{Path, PathBuf}};

fn copy_tree(source: &Path, destination: &Path) -> std::io::Result<()> {
    fs::create_dir_all(destination)?;
    for entry in fs::read_dir(source)? {
        let entry = entry?;
        let target = destination.join(entry.file_name());
        if entry.file_type()?.is_dir() { copy_tree(&entry.path(), &target)?; }
        else { fs::copy(entry.path(), target)?; }
    }
    Ok(())
}

fn main() {
    if env::var("CARGO_CFG_TARGET_OS").as_deref() != Ok("windows") { return; }
    let arch = match env::var("CARGO_CFG_TARGET_ARCH").as_deref() {
        Ok("x86_64") => "x64",
        Ok("aarch64") => "arm64",
        Ok("x86") => "x86",
        _ => return,
    };
    let Some(profile_dir) = env::var_os("OUT_DIR").map(PathBuf::from)
        .and_then(|path| path.ancestors().nth(3).map(PathBuf::from)) else { return; };
    let manifest_dir = PathBuf::from(env::var_os("CARGO_MANIFEST_DIR").expect("manifest directory"));
    let extension_source = manifest_dir.join("extensions");
    println!("cargo:rerun-if-changed={}", extension_source.display());
    if extension_source.join("ublock-origin-lite").join("manifest.json").is_file() {
        if let Err(error) = copy_tree(&extension_source, &profile_dir.join("extensions")) {
            panic!("Could not package uBlock Origin Lite: {error}");
        }
    }
    let dependency_builds = profile_dir.join("build").join("webview2-com-sys");
    let Ok(builds) = fs::read_dir(dependency_builds) else { return; };
    for build in builds.flatten() {
        let loader = build.path().join("out").join(arch).join("WebView2Loader.dll");
        if loader.is_file() {
            let destination = profile_dir.join("WebView2Loader.dll");
            if let Err(error) = fs::copy(&loader, &destination) {
                panic!("Could not package WebView2Loader.dll: {error}");
            }
            println!("cargo:rerun-if-changed={}", loader.display());
            return;
        }
    }
    println!("cargo:warning=WebView2Loader.dll was not found; the app will need it beside the executable");
}

