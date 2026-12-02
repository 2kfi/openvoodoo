use std::{env, fs, path::PathBuf, process::Command};

fn main() {
    let root = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let src = root.join("../src");
    let include = root.join("../include");
    let out = PathBuf::from(env::var("OUT_DIR").unwrap());

    let mut sources: Vec<PathBuf> = fs::read_dir(&src)
        .unwrap()
        .map(|entry| entry.unwrap().path())
        .filter(|path| {
            path.extension().and_then(|ext| ext.to_str()) == Some("cpp")
                // The Rust crate currently builds the software-only runtime.
                // Native Vulkan is CMake-opt-in and needs the pinned Khronos
                // headers; never pull it into a default cargo build by globbing.
                && path.file_name().and_then(|name| name.to_str())
                    != Some("vulkan_runtime_native.cpp")
        })
        .collect();
    sources.sort();

    println!("cargo:rerun-if-env-changed=CXX");
    println!("cargo:rerun-if-env-changed=AR");
    println!("cargo:rerun-if-changed=../src/vulkan_runtime_native.cpp");
    println!("cargo:rerun-if-changed=../src/vulkan_runtime_disabled.cpp");
    let msvc = matches!(env::var("CARGO_CFG_TARGET_ENV").as_deref(), Ok("msvc"));
    let (default_cxx, default_ar) = if msvc {
        ("cl.exe", "lib.exe")
    } else {
        ("g++", "ar")
    };
    let cxx = env::var("CXX").unwrap_or_else(|_| default_cxx.into());
    let mut cxx_parts = cxx.split_whitespace();
    let cxx = cxx_parts.next().unwrap_or(default_cxx).to_owned();
    let cxx_args: Vec<String> = cxx_parts.map(str::to_owned).collect();
    let ar = env::var("AR").unwrap_or_else(|_| default_ar.into());
    let mut ar_parts = ar.split_whitespace();
    let ar = ar_parts.next().unwrap_or(default_ar).to_owned();
    let ar_args: Vec<String> = ar_parts.map(str::to_owned).collect();

    let mut objects = Vec::new();
    for source in &sources {
        let stem = source.file_stem().unwrap();
        let object = if msvc {
            out.join(stem).with_extension("obj")
        } else {
            out.join(stem).with_extension("o")
        };
        let status = if msvc {
            Command::new(&cxx)
                .args(&cxx_args)
                .args([
                    "/nologo",
                    "/std:c++17",
                    "/O2",
                    "/EHsc",
                    "/MD",
                    "/DNOMINMAX=1",
                    "/c",
                ])
                .arg("/I")
                .arg(&include)
                .arg(source)
                .arg(format!("/Fo{}", object.display()))
                .status()
                .unwrap()
        } else {
            Command::new(&cxx)
                .args(&cxx_args)
                .args(["-std=c++17", "-O2", "-fPIC", "-I"])
                .arg(&include)
                .arg("-c")
                .arg(source)
                .arg("-o")
                .arg(&object)
                .status()
                .unwrap()
        };
        assert!(status.success(), "failed to compile {}", source.display());
        objects.push(object);
        println!("cargo:rerun-if-changed={}", source.display());
    }

    let archive = if msvc {
        out.join("ov_core.lib")
    } else {
        out.join("libov_core.a")
    };
    let _ = fs::remove_file(&archive);
    let status = if msvc {
        Command::new(&ar)
            .args(&ar_args)
            .arg("/nologo")
            .arg(format!("/OUT:{}", archive.display()))
            .args(&objects)
            .status()
            .unwrap()
    } else {
        Command::new(&ar)
            .args(&ar_args)
            .arg("rcs")
            .arg(&archive)
            .args(&objects)
            .status()
            .unwrap()
    };
    assert!(status.success(), "failed to create {}", archive.display());

    println!("cargo:rustc-link-search=native={}", out.display());
    println!("cargo:rustc-link-lib=static=ov_core");
    if !msvc {
        println!("cargo:rustc-link-lib=stdc++");
    }
    println!("cargo:rerun-if-changed={}", src.display());
    println!("cargo:rerun-if-changed={}", include.display());
}
