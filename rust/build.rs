use std::{env, fs, path::PathBuf, process::Command};

fn main() {
    let root = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let src = root.join("../src");
    let include = root.join("../include");
    let out = PathBuf::from(env::var("OUT_DIR").unwrap());

    let mut sources: Vec<PathBuf> = fs::read_dir(&src)
        .unwrap()
        .map(|entry| entry.unwrap().path())
        .filter(|path| path.extension().and_then(|ext| ext.to_str()) == Some("cpp"))
        .collect();
    sources.sort();

    let mut objects = Vec::new();
    for source in &sources {
        let object = out.join(source.file_stem().unwrap()).with_extension("o");
        let status = Command::new("g++")
            .args(["-std=c++17", "-O2", "-fPIC", "-I"])
            .arg(&include)
            .arg("-c")
            .arg(source)
            .arg("-o")
            .arg(&object)
            .status()
            .unwrap();
        assert!(status.success(), "failed to compile {}", source.display());
        objects.push(object);
        println!("cargo:rerun-if-changed={}", source.display());
    }

    let archive = out.join("libov_core.a");
    let _ = fs::remove_file(&archive);
    let status = Command::new("ar")
        .arg("rcs")
        .arg(&archive)
        .args(&objects)
        .status()
        .unwrap();
    assert!(status.success(), "failed to create {}", archive.display());

    println!("cargo:rustc-link-search=native={}", out.display());
    println!("cargo:rustc-link-lib=static=ov_core");
    println!("cargo:rustc-link-lib=stdc++");
    println!("cargo:rerun-if-changed={}", src.display());
    println!("cargo:rerun-if-changed={}", include.display());
}
