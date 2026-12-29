"""Check the Windows and Apple Silicon release ZIPs on their native runners."""
from pathlib import Path
import hashlib
import os
import platform
import shutil
import subprocess
import sys
import tempfile
import zipfile

mac = sys.platform == "darwin"
label = "macOS-Apple-Silicon" if mac else "Windows-x64"
package = Path("Decoctum-0.3.0-" + label + ".zip")
probe = Path("HorizonDistributionSmoke-arm64" if mac else "HorizonDistributionSmoke.exe")
if sys.argv[1] == "download":
    for path, key in [(package, "PACKAGE_HASH"), (probe, "PROBE_HASH")]:
        subprocess.run(["gh", "release", "download", "v0.3.0", "--pattern", path.name], check=True)
        if hashlib.sha256(path.read_bytes()).hexdigest() != os.environ[key]:
            raise ValueError(path)
    sys.exit()

root = Path(tempfile.mkdtemp(prefix="Clean install ")).resolve()
if mac:
    assert platform.machine() == "arm64"
    subprocess.run(["ditto", "-x", "-k", package, root], check=True)
    app = next(root.glob("*/*.app"))
    subprocess.run(["codesign", "--verify", "--deep", "--strict", app], check=True)
    exe = app / "Contents/MacOS/decoctum"
    data = app / "Contents/Resources/decoctum-horizon"
    (root / "Frameworks").symlink_to(app / "Contents/Frameworks")
    check = root / probe.name
else:
    with zipfile.ZipFile(package) as archive:
        assert archive.testzip() is None
        archive.extractall(root)
    exe = next(root.glob("*/decoctum.exe"))
    data = exe.parent / "decoctum-horizon"
    check = exe.parent / probe.name
    os.environ["QT_QPA_PLATFORM"] = "offscreen"

for name in ("DECOCTUM_TEST_TMPDIR", "HORIZON_HOME", "HORIZON_LAUNCHER_HOME"):
    os.environ[name] = tempfile.mkdtemp(dir=root)
assert len(list(data.glob("*.hmod"))) == 16
version = subprocess.run([exe, "--dir", root / "Profile", "--version"], cwd=root, timeout=60,
                         capture_output=True, check=True)
print(version.stdout, version.stderr)
if mac:
    assert b"0.3.0" in version.stdout + version.stderr
shutil.copy2(probe, check)
check.chmod(0o755)
subprocess.run([check, data], cwd=root, timeout=240, check=True)
