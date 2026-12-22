"""Builds the release archive from the finished mod folder.

Usage (after build.cmd succeeds): python tools/package_release.py [tag]
Writes dist/GiltUI-<version>.zip: a Bin folder that is merged into the game folder, with the README and the
licenses next to it. With a tag, the version in mod.ini has to be the same.
"""
import os
import re
import subprocess
import sys
import zipfile

os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DLL = 'mod/giltui/blse/plugins/giltui.dll'


def read(path):
    with open(path, encoding='utf-8') as f:
        return f.read()


version = re.search(r'^version\s*=\s*(\S+)', read('mod/giltui/mod.ini'), re.M).group(1)
if f'#define GILTUI_VERSION_STR "{version}"' not in read('src/version.h'):
    raise SystemExit(f'src/version.h is not version {version}')
if len(sys.argv) > 1 and sys.argv[1] != version:
    raise SystemExit(f'tag {sys.argv[1]} does not match version {version} in mod.ini')
if not os.path.exists(DLL):
    raise SystemExit(f'{DLL} is missing: run build.cmd first')

# Only files tracked by git, so settings written by the game stay out, and the plugin that was just built.
tracked = subprocess.run(['git', 'ls-files', '-z', 'mod/giltui'], capture_output=True, text=True, encoding='utf-8',
                         check=True).stdout.split('\0')
files = {f: 'Bin/loader/blse/mods/' + f[len('mod/'):] for f in tracked if f}
files[DLL] = 'Bin/loader/blse/mods/' + DLL[len('mod/'):]
for source, name in (('README.md', 'GiltUI README.md'), ('LICENSE', 'GiltUI LICENSE.txt'),
                     ('NOTICE', 'GiltUI NOTICE.txt'), ('include/BLSE-LICENSE.txt', 'BLSE-LICENSE.txt')):
    files[source] = name

os.makedirs('dist', exist_ok=True)
archive = f'dist/GiltUI-{version}.zip'
with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for source, name in sorted(files.items(), key=lambda i: i[1]):
        z.write(source, name)
print(f'{archive}: {len(files)} files, {os.path.getsize(archive)} bytes')
