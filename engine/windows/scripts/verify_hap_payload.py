"""Verify a freshly built Fenwing HAP against its exact stage (payload, not certificate validation)."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import tempfile
from zipfile import ZipFile

from package_omni import check_omni, require, sha
from stage_m21 import LIBDIR, LIBS, OMNI, check_elf, llvm, validated

BUNDLE = "com.example.fenwing"
RAW = "resources/rawfile/omni.ja"
STAMP = "resources/rawfile/omni.sha256"
PERMISSIONS = {
    "ohos.permission.INTERNET",
    "ohos.permission.kernel.ALLOW_WRITABLE_CODE_MEMORY",
    "ohos.permission.kernel.DISABLE_CODE_MEMORY_PROTECTION",
}


def verify(hap, stage, out, code, version):
    expected = validated(stage)
    hap_hash = sha(hap)
    payload = {}
    with ZipFile(hap) as z:
        names = set(z.namelist())
        require(len(names) == len(z.infolist()), "duplicate HAP entry")
        require(z.testzip() is None, "HAP CRC error")
        module = json.loads(z.read("module.json"))
        app = module["app"]
        pack = json.loads(z.read("pack.info"))["summary"]["app"]
        require(app["bundleName"] == pack["bundleName"] == BUNDLE, "wrong bundle")
        require(app["versionCode"] == pack["version"]["code"] == code, "wrong versionCode")
        require(app["versionName"] == pack["version"]["name"] == version, "wrong versionName")
        require(module["module"]["name"] == "entry", "not entry")
        permissions = {p["name"] for p in module["module"]["requestPermissions"]}
        require(permissions == PERMISSIONS, "unexpected requestPermissions")
        require({n for n in names if n.endswith(".so")} == {(LIBDIR / lib).as_posix() for lib in LIBS},
                "unexpected native library set")
        require({n for n in names if n.startswith("resources/rawfile/")} == {RAW, STAMP}, "unexpected rawfile")
        require(z.read(STAMP) == expected[OMNI.as_posix()].encode("ascii"), "wrong resource stamp")
        require(z.getinfo("ets/modules.abc").file_size > 0, "empty ArkTS payload")
        payload["ets/modules.abc"] = hashlib.sha256(z.read("ets/modules.abc")).hexdigest()
        out.mkdir(parents=True, exist_ok=False)
        for name in [RAW, *sorted((LIBDIR / lib).as_posix() for lib in LIBS)]:
            target = out / Path(name).name
            with z.open(name) as src, target.open("xb") as dst:
                shutil.copyfileobj(src, dst, 1024 * 1024)
            payload[name] = sha(target)
            if name == RAW:
                check_omni(target)
                require(payload[name] == expected[OMNI.as_posix()], "wrong omni")
            else:
                check_elf(target)
                # Reproduce hvigor DoNativeStrip before comparing the whole ELF.
                with tempfile.TemporaryDirectory(dir=out) as tmp:
                    stripped = Path(tmp) / target.name
                    llvm("strip", "--strip-all", "--keep-section=.permission", stage / name, "-o", stripped)
                    require(payload[name] == sha(stripped), f"HAP does not match stage: {name}")
    require(sha(hap) == hap_hash, "HAP changed during verification")
    result = {"bundleName": BUNDLE, "versionCode": code, "versionName": version,
              "bytes": hap.stat().st_size, "sha256": hap_hash, "payload": payload}
    (out / "verified.json").write_text(json.dumps(result, indent=2, sort_keys=True), encoding="utf-8")
    print(BUNDLE, code, version, "21 ELF + omni verified; HAP bytes", result["bytes"], "SHA256", hap_hash)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hap", type=Path, required=True)
    parser.add_argument("--stage", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True, help="New extraction directory")
    parser.add_argument("--code", type=int, default=200000000)
    parser.add_argument("--version", default="2.0.0")
    verify(**vars(parser.parse_args()))
