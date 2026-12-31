"""Create a fresh, reproducible STORED ESR153 mobile/ohos archive. No in-place writes."""
import argparse
import hashlib
from pathlib import Path
from zipfile import ZIP_STORED, ZipFile, ZipInfo

TOOLCHAIN = Path(__file__).resolve().parents[1]
WORK = TOOLCHAIN.parent
DIST = WORK / "esr153-win-obj-mobile/dist/bin"
DIRS = "actors chrome components contentaccessible defaults dictionaries hyphenation localization modules moz-src res".split()
FILES = "platform.ini chrome.manifest greprefs.js application.ini".split()
MARKER = "__fenwing_build__/source.txt"
REQUIRED = {"chrome/geckoview/content/geckoview.js", "defaults/pref/00-geckoview-prefs.js", MARKER, *FILES}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def sha(path):
    with path.open("rb") as src:
        return hashlib.file_digest(src, "sha256").hexdigest()


def check_omni(source):
    with ZipFile(source) as z:
        names = set(z.namelist())
        require(len(names) == len(z.infolist()), "duplicate omni entries")
        require(REQUIRED <= names, f"missing: {REQUIRED - names}")
        require({n.split("/")[0] for n in names} == {*DIRS, *FILES, "__fenwing_build__"}, "unexpected omni roots")
        require(all(i.compress_type == ZIP_STORED for i in z.infolist()), "omni not STORED")
        require(b"Milestone=153.9.0" in z.read("platform.ini").splitlines(), "wrong ESR milestone")
        require(b"OHOS_INITIAL_URL" in z.read("chrome/geckoview/content/geckoview.js"), "missing OHOS startup")
        require(z.testzip() is None, "omni CRC error")
        return len(names)


def package(output):
    files = [DIST / name for name in FILES]
    for name in DIRS:
        items = sorted(f for f in (DIST / name).rglob("*") if f.is_file())
        require(items, f"missing/empty: {name}")
        files.extend(items)
    for f in files:
        require(f.is_file(), f"missing: {f}")
    output.parent.mkdir(parents=True, exist_ok=True)
    with ZipFile(output, "x", compression=ZIP_STORED) as z:
        for f in files:
            z.writestr(ZipInfo(f.relative_to(DIST).as_posix()), f.read_bytes())
        z.writestr(ZipInfo(MARKER), b"ESR153.9.0esr Windows-native mobile/ohos minimal build")
    print("omni entries", check_omni(output), "SHA256", sha(output))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True, help="New file outside the shell, e.g. stage/omni.ja")
    package(parser.parse_args().out)
