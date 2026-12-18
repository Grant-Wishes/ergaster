#!/usr/bin/env python3
"""Build a local development bundle, only from genuine Darwin ARM64 binaries."""
from pathlib import Path
import os,platform,plistlib,re,shutil,subprocess,sys
from xml.sax.saxutils import escape
root=Path(__file__).resolve().parents[1]
if platform.system()!='Darwin' or platform.machine()!='arm64':
    sys.exit('Requires native Darwin/arm64; packaging is not a cross-build validation.')
build=Path(sys.argv[1] if len(sys.argv)>1 else root/'build/release').resolve()
identity=dict(re.findall(r'#define LAB_PRODUCT_(NAME|ID|VERSION) "([^"]+)"',(root/'include/lab/platform.h').read_text()))
for name in ('lab','labctl'):
    arches=subprocess.check_output(['lipo','-archs',str(build/name)],text=True).split()
    if arches!=['arm64']:sys.exit(f'{name}: expected arm64, got {arches}')
app=root/'build'/f"{identity['NAME']}.app"
mac=app/'Contents/MacOS';resources=app/'Contents/Resources'
mac.mkdir(parents=True,exist_ok=True);(resources/'tools').mkdir(parents=True,exist_ok=True)
# Replace the inode atomically: never mutate a mapped, code-signed executable.
# A running app retains its old inode; future launches see the complete new file.
for name in ('lab','labctl'):
    temporary=mac/(name+'.new')
    temporary.unlink(missing_ok=True)
    shutil.copy2(build/name,temporary)
    os.replace(temporary,mac/name)
shutil.copy2(root/'tools/agent_provider.py',resources/'tools/agent_provider.py')
(resources/'docs').mkdir(exist_ok=True)
shutil.copy2(root/'docs/READABLE_MODEL.md',resources/'docs/READABLE_MODEL.md')
# Ship the product licence and the notices for code compiled into the binaries.
for rel in ('LICENSE','third_party/sokol/LICENSE','third_party/stb/LICENSE'):
    (resources/rel).parent.mkdir(parents=True,exist_ok=True)
    shutil.copy2(root/rel,resources/rel)
shutil.copytree(root/'assets/fonts',resources/'assets/fonts',dirs_exist_ok=True)
text=(root/'packaging/macos/Info.plist.in').read_text()
for key,value in identity.items():text=text.replace(f'@{key}@',escape(value))
plistlib.loads(text.encode());(app/'Contents/Info.plist').write_text(text)
subprocess.run(['codesign','--force','--sign','-',str(app)],check=True)
subprocess.run(['codesign','--verify','--deep','--strict',str(app)],check=True)
print(f'{app}: local development bundle prepared; no distribution signing/notarization')
