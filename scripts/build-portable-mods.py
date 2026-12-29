#!/usr/bin/env python3
"""Build the Decoctum collection with cargo-horizon-mod from the exact release."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import zipfile
import tempfile

collection = Path(__file__).resolve().parents[1] / "native/collections/horizon26.4.1"
lock = json.loads((collection / "sources.json").read_text())


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def prepare(work):
    registry = work / "registry"
    if subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=registry, text=True).strip() != lock["registry"]:
        raise ValueError("Wrong horizon-mods revision")
    inputs = work / "incoming"
    inputs.mkdir(exist_ok=True)
    for name in [*lock["official"], *lock["packages"]]:
        dest = work / "sources" / name
        if dest.exists():
            continue
        if name in lock["official"]:
            shutil.copytree(registry / "native" / name, dest)
        else:
            record = lock["packages"][name]
            archive = inputs / (name + ".hmod")
            if not archive.exists():
                subprocess.run(["curl", "-fLsS", "--retry", "3", record["url"], "-o", archive], check=True)
            if digest(archive) != record["sha256"]:
                raise ValueError(f"Corrupt download for {name}")
            with zipfile.ZipFile(archive) as package:
                if sum(e.file_size for e in package.infolist()) > 64 << 20:
                    raise ValueError("Oversize package")
                for e in package.infolist():
                    if e.filename not in {"mod.wasm", "uses.json"}:
                        package.extract(e, dest)
        # These ports use only public hooks. Never discard a native mixin.
        manifest = dest / "horizon-mod.toml"
        body = manifest.read_text()
        if "[[native." in body:
            raise ValueError(f"{name} needs a manual port")
        manifest.write_text(re.split(r"(?m)^\[(?:native|wasm)\]", body)[0].rstrip() + "\n")
        cargo = dest / "Cargo.toml"
        text = cargo.read_text()
        pin = f'sdk = "{lock["sdk"]}"'
        if "[package.metadata.horizon]" in text:
            text = re.sub(r'(?m)^sdk\s*=.*$', pin, text)
        else:
            text += "\n[package.metadata.horizon]\n" + pin + "\n"
        cargo.write_text(text)
    for local in (collection / "mods").glob("*"):
        shutil.copytree(local, work / "sources" / local.name, dirs_exist_ok=True)


def build(work, names):
    # Reuse the expensive Rust standard-library and SDK build between mods.
    tool = work / "target/debug/cargo-horizon-mod"
    output = work / "portable"
    output.mkdir(exist_ok=True)
    current = work / "compiler"
    previous = work / "built-sources"
    previous.mkdir(exist_ok=True)
    failed = []
    for name in names:
        source = work / "sources" / name
        if not source.is_dir() or source.parent != work / "sources" or not re.fullmatch("[a-z0-9_-]+", name):
            raise ValueError(name)
        if current.exists():
            old = Path(tempfile.mkdtemp(dir=previous)) / "source"
            current.rename(old)
            current.mkdir()
            for key in ("target", ".horizon"):
                if (old / key).exists():
                    (old / key).rename(current / key)
        shutil.copytree(source, current, dirs_exist_ok=True)
        mod_id = re.search(r'(?m)^id\s*=\s*"([^"]+)"', (current / "horizon-mod.toml").read_text())[1]
        print(f"Building {name}", flush=True)
        package = current / "target/horizon-mod" / (mod_id + ".hmod")
        with (work / (name + ".log")).open("w") as log:
            for args in (["build", "--wasm"], ["check", str(package)]):
                result = subprocess.run([tool, *args], cwd=current, stdout=log, stderr=subprocess.STDOUT)
                if result.returncode:
                    failed.append(name)
                    break
            else:
                with zipfile.ZipFile(package) as z:
                    assert z.read("mod.wasm")[:4] == b"\x00asm"
                shutil.copy2(package, output)
    if failed:
        raise SystemExit(f"Failed builds: {failed}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("work", type=Path)
    parser.add_argument("--prepare-only", action="store_true")
    parser.add_argument("--only", nargs="+")
    opts = parser.parse_args()
    root = opts.work.resolve()
    prepare(root)
    if not opts.prepare_only:
        build(root, opts.only or sorted(p.name for p in (root / "sources").iterdir() if p.is_dir()))
