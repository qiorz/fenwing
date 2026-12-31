"""Import only the engine from Fenwing v2.0.0 into a clean checkout (Python 3.11+)."""
import argparse
import hashlib
from pathlib import Path
import shutil
from zipfile import ZipFile

SHA256 = "1d9b3dcf116c93501a6356c68164dacf7618a6bd45e15e65815e0d50be9a8bbc"
ENTRY = Path(__file__).resolve().parents[1] / "app/entry"
LIBS = (
    "libs/arm64-v8a/libc++_shared.so",
    "libs/arm64-v8a/libfreebl3.so",
    "libs/arm64-v8a/libgeckoview.so",
    "libs/arm64-v8a/libgeckoxcomp.so",
    "libs/arm64-v8a/libgkcodecs.so",
    "libs/arm64-v8a/liblgpllibs.so",
    "libs/arm64-v8a/libmozavcodec.so",
    "libs/arm64-v8a/libmozavutil.so",
    "libs/arm64-v8a/libmozinference.so",
    "libs/arm64-v8a/libmozsqlite3.so",
    "libs/arm64-v8a/libnspr4.so",
    "libs/arm64-v8a/libnss3.so",
    "libs/arm64-v8a/libnssutil3.so",
    "libs/arm64-v8a/libohinputmethod.so",
    "libs/arm64-v8a/libplc4.so",
    "libs/arm64-v8a/libplds4.so",
    "libs/arm64-v8a/libsmime3.so",
    "libs/arm64-v8a/libsoftokn3.so",
    "libs/arm64-v8a/libssl3.so",
    "libs/arm64-v8a/libtime_service_ndk.so",
    "libs/arm64-v8a/libxul.so",
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("hap", type=Path)
    args = parser.parse_args()
    if not (ENTRY / "src/main/module.json5").is_file():
        raise SystemExit("Expected an app/entry module")
    targets = {name: ENTRY / name for name in LIBS}
    for suffix in ("ja", "sha256"):
        name = "resources/rawfile/omni." + suffix
        targets[name] = ENTRY / "src/main" / name
    with args.hap.open("rb") as src:
        if hashlib.file_digest(src, "sha256").hexdigest() != SHA256:
            raise SystemExit("Not the original v2.0.0 unsigned HAP (SHA-256 mismatch)")
        with ZipFile(src) as archive:
            for name, target in targets.items():
                archive.getinfo(name)
                if target.exists() or target.resolve() != target:
                    raise SystemExit(f"Refusing to replace or follow {target}")
            for name, target in targets.items():
                target.parent.mkdir(parents=True, exist_ok=True)
                with archive.open(name) as data, target.open("xb") as dst:
                    shutil.copyfileobj(data, dst, length=1024 * 1024)
    print("Imported 21 arm64 libraries, omni.ja and its fingerprint.")


if __name__ == "__main__":
    main()
