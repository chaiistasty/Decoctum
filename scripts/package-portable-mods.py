#!/usr/bin/env python3
"""Emit the install manifest only after verifying all 16 Decoctum modules."""
import hashlib
import json
import re
import sys
from pathlib import Path
import zipfile

root = Path(sys.argv[1]).resolve()
collection = Path(__file__).resolve().parents[1] / "native/collections/horizon26.4.1"
lock = json.loads((collection / "sources.json").read_text())
expected = (set(lock["packages"]) | {name.replace("-", "_") for name in lock["official"]}
            | {d.name for d in (collection / "mods").iterdir() if d.is_dir()})
files = {p.stem: p for p in root.glob("*.hmod")}
if set(files) != expected or len(files) != 16:
    sys.exit(f"Missing {expected - files.keys()}, unexpected {files.keys() - expected}")
entries = []
for name, path in sorted(files.items()):
    with zipfile.ZipFile(path) as package:
        manifest = package.read("horizon-mod.toml").decode()
        binary = package.read("mod.wasm")
        cargo = package.read("Cargo.toml").decode()
        if not binary.startswith(b"\x00asm") or lock["sdk"] not in cargo or re.search(r"(?m)^\s*\[+native[.\]]", manifest) or not re.search(r"(?m)^\[wasm\]", manifest):
            raise ValueError(f"Wrong module or SDK for {name}")

        def string(key):
            found = re.search(rf'(?m)^{key}\s*=\s*"([^"\n]*)"', manifest)
            return found[1] if found else ""

        if string("id") != name or string("sha512") != hashlib.sha512(binary).hexdigest():
            raise ValueError(f"Bad ID or wasm digest for {name}")
        entries.append({"id": name, "title": string("name"), "version": string("version"),
                        "kind": "WebAssembly", "license": string("license"), "page": string("homepage"),
                        "sha256": hashlib.sha256(path.read_bytes()).hexdigest(), "size": path.stat().st_size})
output = root / "collection.json"
output.with_suffix(".tmp").write_text(json.dumps({"game": lock["game"], "sdk": lock["sdk"], "mods": entries},
                                                indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
output.with_suffix(".tmp").replace(output)
print("Verified", len(entries), "portable mods")
