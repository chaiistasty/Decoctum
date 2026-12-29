#!/usr/bin/env python3
"""Collect the DLLs and Qt plugins for the Windows x64 cross-build."""
import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess


def imports(objdump, binary):
    headers = subprocess.check_output([objdump, '-f', '-p', binary], text=True)
    if 'coff-x86-64' not in headers:
        raise ValueError(f'Expected x86-64 PE: {binary}')
    return (name.lower() for name in re.findall(r'DLL Name:\s+(\S+)', headers))


def stage_runtime(stage, sysroot, objdump, system_import_path):
    plugins = sysroot / 'share/qt6/plugins'
    selected = {
        'platforms': ['qwindows.dll', 'qoffscreen.dll'],
        'iconengines': ['qsvgicon.dll'],
        'styles': ['qmodernwindowsstyle.dll'],
        'tls': ['qschannelbackend.dll', 'qcertonlybackend.dll'],
        'imageformats': [dll.name for dll in sorted((plugins / 'imageformats').glob('*.dll'))],
    }
    for directory, names in selected.items():
        output = stage / directory
        output.mkdir(exist_ok=True)
        for name in names:
            shutil.copy2(plugins / directory / name, output / name)

    (stage / 'qt.conf').write_text('[Paths]\nPrefix=.\nPlugins=.\n', encoding='ascii')
    candidates = {dll.name.lower(): dll for dll in (sysroot / 'bin').glob('*.dll')}
    binaries = list(stage.glob('*.exe')) + list(stage.rglob('*.dll'))
    if not all((stage / exe).is_file()
               for exe in ('decoctum.exe', 'decoctum_filelink.exe')):
        raise FileNotFoundError('Windows launcher and file-link helper are required')
    deployed = {binary.name.lower() for binary in binaries}
    system = set()
    for binary in binaries:
        for name in imports(objdump, binary):
            if name in deployed:
                continue
            if name not in candidates:
                system.add(name)
                continue
            output = stage / candidates[name].name
            shutil.copy2(candidates[name], output)
            binaries.append(output)
            deployed.add(name)
    system_import_path.write_text(json.dumps(sorted(system), indent=2) + '\n', encoding='ascii')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('stage', type=Path)
    parser.add_argument('sysroot', type=Path)
    parser.add_argument('objdump', type=Path)
    parser.add_argument('system_import_report', type=Path)
    args = parser.parse_args()
    stage_runtime(args.stage, args.sysroot, args.objdump, args.system_import_report)
