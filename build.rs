use std::{env, path::PathBuf, process::Command};

fn main() {
    println!("cargo:rerun-if-changed=native");
    println!("cargo:rerun-if-env-changed=MACOSX_DEPLOYMENT_TARGET");

    let target = env::var("TARGET").expect("Cargo must set TARGET");
    let arch = match target.as_str() {
        "aarch64-apple-darwin" => "arm64",
        "x86_64-apple-darwin" => "x86_64",
        _ => panic!("breathless requires a macOS target"),
    };
    let minimum = env::var("MACOSX_DEPLOYMENT_TARGET").expect("set a deployment target");
    let out = PathBuf::from(env::var_os("OUT_DIR").expect("Cargo must set OUT_DIR"));
    for module in [
        "app",
        "discussion",
        "counts",
        "binder",
        "scrivener",
        "scrivrtf",
        "backups",
        "planning",
        "inspector",
        "material",
        "manuscript",
        "publish",
        "editor",
        "equation",
        "format",
        "glass",
        "dialogs",
        "history",
        "browser",
        "shortcuts",
        "latex",
        "texcompiler",
    ] {
        let object = out.join(format!("{module}.o"));
        let status = Command::new("xcrun")
            .args(["--sdk", "macosx", "clang", "-arch", arch])
            .arg(format!("-mmacosx-version-min={minimum}"))
            .args([
                "-fobjc-arc",
                "-Wall",
                "-Wextra",
                "-Werror=unguarded-availability",
                "-c",
            ])
            .arg(format!("native/{module}.m"))
            .arg("-o")
            .arg(&object)
            .status()
            .expect("could not run the Xcode command line tools");
        assert!(status.success(), "failed to compile the macOS interface");

        println!("cargo:rustc-link-arg={}", object.display());
    }
    // Clang's @available guard for the glass surface relies on compiler-rt.
    // Rust links the object files directly and does not add this runtime.
    let runtime = Command::new("xcrun")
        .args([
            "--sdk",
            "macosx",
            "clang",
            "-print-file-name=libclang_rt.osx.a",
        ])
        .output()
        .expect("could not locate the Clang runtime");
    assert!(
        runtime.status.success(),
        "could not locate the Clang runtime"
    );
    println!(
        "cargo:rustc-link-arg={}",
        String::from_utf8_lossy(&runtime.stdout).trim()
    );
    println!("cargo:rustc-link-lib=framework=AppKit");
    println!("cargo:rustc-link-lib=framework=LocalAuthentication");
    println!("cargo:rustc-link-lib=framework=PDFKit");
    println!("cargo:rustc-link-lib=archive");
    println!("cargo:rustc-link-lib=z");
    println!("cargo:rustc-link-lib=framework=AVFoundation");
    println!("cargo:rustc-link-lib=framework=Vision");
    println!("cargo:rustc-link-lib=framework=ImageIO");
    println!("cargo:rustc-link-lib=framework=CoreMedia");
    println!("cargo:rustc-link-lib=framework=Foundation");
    println!("cargo:rustc-link-lib=framework=QuartzCore");
    println!("cargo:rustc-link-lib=framework=UniformTypeIdentifiers");
}
