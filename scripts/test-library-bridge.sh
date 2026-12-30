#!/bin/sh
# Exercise the actual AppKit controller, C ABI, search index and atomic writer.
# No release app, live user defaults, user library or UI automation is needed.
set -eu
cd "$(dirname "$0")/.."
mkdir -p target
work=$(mktemp -d "$PWD/target/library-bridge.XXXXXX")
trap 'rm -rf "$work"' EXIT
host=$(rustc -vV | awk '/^host: /{print $2}')
export MACOSX_DEPLOYMENT_TARGET=13.0
cargo build --locked --offline --target "$host" --message-format=json-render-diagnostics > "$work/build.json"

# The sole test seam is allocation and disposal of a real Rust App. All
# actions, callbacks, UI controllers and storage come from production code.
cat > "$work/bridge.rs" <<'RUST'
include!("../../src/main.rs");
#[no_mangle]
pub extern "C" fn qa_context() -> *mut c_void {
    let directory = Store::directory().unwrap();
    assert_eq!(directory, std::path::PathBuf::from(env!("QA_DIRECTORY")));
    let (store, journal) = Store::open(directory).unwrap();
    let section = Section::Journal;
    let selected = journal.in_section(section).first().map(|e| e.id);
    Box::into_raw(Box::new(App {
        store, journal, selected, section,
        ui: std::ptr::null_mut(),
        search: String::new(),
        search_index: SearchIndex::default(),
        date: None, pending: 0, start_checkpoint: true,
    })).cast()
}
#[no_mangle]
pub unsafe extern "C" fn qa_end(context: *mut c_void) {
    drop(Box::from_raw(context.cast::<App>()));
}
RUST

# Use Cargo's exact artifacts even if several dependency versions are cached.
# The test includes app.m so exclude its existing object when linking.
export QA_DIRECTORY="$work/data"
python3 - "$work" "$host" <<'PY'
import json, pathlib, subprocess, sys
work = pathlib.Path(sys.argv[1])
rust = ["rustc", "--target", sys.argv[2], "--edition=2021", "-Adead_code", "--crate-type=staticlib"]
objects = []
directories = set()
for line in (work / "build.json").read_text().splitlines():
    message = json.loads(line)
    if message["reason"] == "build-script-executed":
        out = pathlib.Path(message["out_dir"])
        if out.parent.name.startswith("breathless-"):
            objects = [str(o) for o in out.glob("*.o") if o.name != "app.o"]
    if message["reason"] != "compiler-artifact":
        continue
    name = message["target"]["name"]
    for file in message["filenames"]:
        path = pathlib.Path(file)
        if path.suffix in (".rlib", ".dylib"):
            directories.add(str(path.parent))
        if path.suffix == ".rlib" and name in ("chrono", "libc", "serde", "serde_json", "unicode_normalization"):
            rust.extend(["--extern", f"{name}={path}"])
for directory in directories:
    rust.extend(["-L", "dependency=" + directory])
if not objects:
    sys.exit("Missing native objects from the breathless build script")
subprocess.run(rust + [str(work / "bridge.rs"), "-o", str(work / "bridge.a")], check=True)
cmd = ["xcrun", "--sdk", "macosx", "clang", "-mmacosx-version-min=13.0", "-fobjc-arc",
       "-Wall", "-Wextra", "-Werror", "-Inative", "-larchive", "-lz"]
for framework in ("AppKit", "LocalAuthentication", "QuartzCore", "PDFKit", "ImageIO",
                  "UniformTypeIdentifiers", "AVFoundation", "Vision", "CoreMedia", "Security", "SystemConfiguration"):
    cmd.extend(["-framework", framework])
subprocess.run(cmd + objects + ["tests/library-bridge.m", str(work / "bridge.a"), "-o", str(work / "check")], check=True)
PY

mkdir -p "$work/data" "$work/home"
cat > "$work/data/journal.json" <<'EOF'
{"version":6,"next_id":3,"entries":[
 {"id":1,"created_at":1704067200,"title":"Chapter","body":"Text survives","tags":["legacy-private"],"folder":"Book/Part 1","organization":{"aliases":["Research"]}},
 {"id":2,"created_at":1704153600,"title":"Notes","body":"A second file"}]}
EOF
cat > "$work/data/Library preferences.json" <<'EOF'
{"recent":["secret"],"searches":[{"query":"secret","name":"Saved secret"}],"folders":{"Book/Part 1":{"note":"Some note","tags":"legacy-private"}}}
EOF
BREATHLESS_DATA_DIR="$work/data" HOME="$work/home" CFFIXED_USER_HOME="$work/home" "$work/check"
