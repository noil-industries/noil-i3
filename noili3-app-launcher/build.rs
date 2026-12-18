use std::{env, path::PathBuf, process::Command};

fn run(cmd: &mut Command) {
    assert!(
        cmd.status()
            .unwrap_or_else(|e| panic!("{cmd:?}: {e}"))
            .success(),
        "{cmd:?}"
    );
}
fn main() {
    for path in [
        "src/quick.cpp",
        "qml",
        "resources.qrc",
        "config/launcher.toml",
    ] {
        println!("cargo:rerun-if-changed={path}");
    }
    println!("cargo:rerun-if-env-changed=CXX");
    let out = PathBuf::from(env::var_os("OUT_DIR").unwrap());
    let tools = Command::new("qmake6")
        .args(["-query", "QT_INSTALL_LIBEXECS"])
        .output()
        .expect("qmake6 is required");
    let tools = PathBuf::from(String::from_utf8(tools.stdout).unwrap().trim());
    let mut compiler = Command::new(env::var_os("CXX").unwrap_or_else(|| "c++".into()));
    let mut moc = Command::new(tools.join("moc"));
    let qt = pkg_config::Config::new()
        .cargo_metadata(false)
        .atleast_version("6.5")
        .probe("Qt6Quick")
        .expect("Qt 6.5+ Quick development files");
    for path in qt.include_paths {
        moc.arg("-I").arg(&path);
        compiler.arg("-I").arg(path);
    }
    for path in pkg_config::Config::new()
        .cargo_metadata(false)
        .probe("librsvg-2.0")
        .unwrap()
        .include_paths
    {
        compiler.arg("-I").arg(path);
    }
    run(moc
        .arg("src/quick.cpp")
        .arg("-o")
        .arg(out.join("quick.moc")));
    run(Command::new(tools.join("rcc"))
        .args(["resources.qrc", "-o"])
        .arg(out.join("resources.cpp")));
    let obj = out.join("quick.o");
    run(compiler
        .arg("-I")
        .arg(&out)
        .args([
            "-std=c++17",
            "-fPIC",
            "-Wall",
            "-Wextra",
            "-O2",
            "-c",
            "src/quick.cpp",
            "-o",
        ])
        .arg(&obj));
    run(Command::new("ar")
        .arg("crs")
        .arg(out.join("libquickbridge.a"))
        .arg(obj));
    println!("cargo:rustc-link-search=native={}", out.display());
    println!("cargo:rustc-link-lib=static=quickbridge");
    for pkg in ["Qt6Quick", "xcb", "librsvg-2.0"] {
        pkg_config::probe_library(pkg).unwrap();
    }
    println!("cargo:rustc-link-lib=stdc++");
}
