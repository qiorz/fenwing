"""Build a fresh Fenwing staging tree, then explicitly promote it to the new shell."""
import argparse
import json
from pathlib import Path
import shutil
import struct
import subprocess

from package_omni import DIST, TOOLCHAIN, WORK, check_omni, package, require, sha

SDK = TOOLCHAIN / "ohos-sdk-native"
LLVM = SDK / "llvm/bin"
PERMISSION = WORK / "fenwing-esr153-win/ports/ohos/permission.json"
SHELL = WORK / "fenwing/app/entry"
LIBDIR = Path("libs/arm64-v8a")
OMNI = Path("src/main/resources/rawfile/omni.ja")
STAMP = OMNI.with_suffix(".sha256")
XUL = "libxul.so"
GV = "libgeckoview.so"
XC = "libgeckoxcomp.so"
RUNTIME = "libc++_shared.so"
NDK = {"libohinputmethod.so", "libtime_service_ndk.so"}
DIST_LIBS = {f"lib{base}.so" for base in (
    "freebl3 geckoview gkcodecs lgpllibs mozavcodec mozavutil mozinference mozsqlite3 "
    "nspr4 nss3 nssutil3 plc4 plds4 smime3 softokn3 ssl3 xul"
 ).split()}
LIBS = DIST_LIBS | NDK | {XC, RUNTIME}


def llvm(tool, *args):
    subprocess.run([LLVM / f"llvm-{tool}.exe", *args], check=True)


def check_elf(path):
    # ELF64 little-endian ET_DYN, EM_AARCH64. Read only required section headers.
    with path.open("rb") as f:
        def read_at(offset, size):
            f.seek(offset)
            return f.read(size)

        h = f.read(64)
        require(h[:6] == b"\x7fELF\x02\x01" and struct.unpack_from("<HH", h, 16) == (3, 183),
                f"not an AArch64 shared object: {path}")
        table = struct.unpack_from("<Q", h, 40)[0]
        width, count, index = struct.unpack_from("<HHH", h, 58)
        require(width == 64 and 0 < index < count, f"bad section headers: {path}")
        headers = read_at(table, width * count)
        names = read_at(*struct.unpack_from("<QQ", headers, index * width + 24))
        sections = {}
        for pos in range(0, width * count, width):
            offset = struct.unpack_from("<I", headers, pos)[0]
            name = names[offset:names.index(b"\0", offset)]
            sections[name] = struct.unpack_from("<QQ", headers, pos + 24)
        if path.name == XUL:
            permission = read_at(*sections[b".permission"])
            require(len(permission) == 0x138 and permission == PERMISSION.read_bytes(),
                    "libxul .permission differs from ESR153 source")
        if path.name in (GV, XC):
            require((b".note.gnu.build-id" in sections) == (path.name == GV),
                    f"incorrect build-id policy: {path.name}")


def inventory(root):
    libs = root / LIBDIR
    names = {p.name for p in libs.iterdir()}
    if ".gitkeep" in names and (libs / ".gitkeep").stat().st_size == 0:
        names.remove(".gitkeep")
    require(names == LIBS, f"expected exactly 21 libraries under {libs}")
    check_omni(root / OMNI)
    if (root / STAMP).exists():
        require((root / STAMP).read_bytes() == sha(root / OMNI).encode("ascii"), "bad omni fingerprint")
    for name in LIBS:
        check_elf(libs / name)
    return {p.as_posix(): sha(root / p) for p in [OMNI, *(LIBDIR / name for name in sorted(LIBS))]}


def create(stage):
    stage.mkdir(parents=True, exist_ok=False)
    libs = stage / LIBDIR
    libs.mkdir(parents=True)
    inputs = {name: DIST / name for name in DIST_LIBS}
    inputs.update({name: SDK / "sysroot/usr/lib/aarch64-linux-ohos" / name for name in NDK})
    inputs[RUNTIME] = SDK / "llvm/lib/aarch64-linux-ohos" / RUNTIME
    fingerprints = {name: sha(path) for name, path in inputs.items()}
    for name, src in inputs.items():
        if name != XUL:
            shutil.copyfile(src, libs / name)
    llvm("objcopy", "--remove-section=.note.gnu.build-id", libs / GV, libs / XC)
    stripped = stage / "libxul.stripped.so"
    llvm("strip", "--strip-unneeded", inputs[XUL], "-o", stripped)
    llvm("objcopy", "--add-section", f".permission={PERMISSION}", stripped, libs / XUL)
    package(stage / OMNI)
    (stage / STAMP).write_bytes(sha(stage / OMNI).encode("ascii"))
    payload = inventory(stage)
    for name, path in inputs.items():
        require(sha(path) == fingerprints[name], f"input changed during staging: {name}")
        if name != XUL:
            require(payload[(LIBDIR / name).as_posix()] == fingerprints[name], f"bad copy: {name}")
    manifest = {"inputs": fingerprints, "payload": payload}
    (stage / "stage.json").write_text(json.dumps(manifest, indent=2, sort_keys=True), encoding="utf-8")
    print("Verified 21 ELF libraries and omni:", stage)


def validated(stage):
    payload = json.loads((stage / "stage.json").read_text(encoding="utf-8"))["payload"]
    require(inventory(stage) == payload, "stage changed after creation")
    return payload


def install(stage, entry):
    entry = entry.resolve(strict=True)
    require(entry == SHELL and not stage.is_relative_to(entry), "only the Fenwing entry is supported")
    require(stage.drive == entry.drive, "stage and shell must be on the same volume")
    paths = (LIBDIR, OMNI, STAMP)
    for p in paths:
        require((entry / p).resolve(strict=p != STAMP) == entry / p, "unexpected redirection in shell")
    expected = validated(stage)
    previous = inventory(entry)
    backup, prepared = stage / "backup", stage / "prepared"
    backup.mkdir()
    prepared.mkdir()
    for p in paths:
        (backup / p).parent.mkdir(parents=True, exist_ok=True)
        (prepared / p).parent.mkdir(parents=True, exist_ok=True)
    shutil.copytree(stage / LIBDIR, prepared / LIBDIR)
    if (entry / LIBDIR / ".gitkeep").is_file():
        (prepared / LIBDIR / ".gitkeep").touch()
    shutil.copyfile(stage / OMNI, prepared / OMNI)
    shutil.copyfile(stage / STAMP, prepared / STAMP)
    require(inventory(prepared) == expected, "pre-install copy failed validation")
    (backup / "previous.json").write_text(json.dumps(previous, indent=2), encoding="utf-8")
    moved = []
    try:
        for p in paths:
            if (entry / p).exists():
                (entry / p).rename(backup / p)
            moved.append(p)
            (prepared / p).rename(entry / p)
        require(inventory(entry) == expected, "installed payload mismatch")
    except BaseException:
        for p in reversed(moved):
            if (entry / p).exists():
                (entry / p).rename(prepared / p)
            if (backup / p).exists():
                (backup / p).rename(entry / p)
        require(inventory(entry) == previous, "rollback did not restore old payload")
        raise
    print("Installed and verified. Kept previous shell payload at", backup)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="action", required=True)
    sub.add_parser("create").add_argument("--stage", type=Path, required=True)
    promote = sub.add_parser("install")
    promote.add_argument("--stage", type=Path, required=True)
    promote.add_argument("--entry", type=Path, required=True)
    args = parser.parse_args()
    if args.action == "create":
        create(args.stage.resolve())
    else:
        install(args.stage.resolve(strict=True), args.entry)
