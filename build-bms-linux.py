"""Cross-build the native Black Mesa x86 extension with the SourceMod Zig toolchain."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import zipfile

root = Path(__file__).resolve().parent
os.chdir(root)
parser = argparse.ArgumentParser()
parser.add_argument('--deps-root', type=Path, default=root.parent, help='Folder with sourcemod, metamod-source, hl2sdk-bms and CBaseNPC-master')
parser.add_argument('--zig', type=Path, default=root.parents[1]/'mmlauncher/build/zig15/ziglang/zig.exe')
parser.add_argument('--spcomp', type=Path, help='SourcePawn compiler for the helper and test plugins')
args = parser.parse_args()
# Relative paths keep the command line short and user directories out of the build log.
deps = Path(os.path.relpath(args.deps_root, root)).as_posix()
sm, sdk, mm, npc = (f'{deps}/{name}' for name in ('sourcemod', 'hl2sdk-bms', 'metamod-source', 'CBaseNPC-master'))
spcomp = args.spcomp or Path(sm, 'build/package/addons/sourcemod/scripting/spcomp.exe').resolve()
work = Path('build/linux')
work.mkdir(parents=True, exist_ok=True)
os.environ['ZIG_GLOBAL_CACHE_DIR'] = str((work/'cache').resolve())
manifests = [json.loads(p.read_text()) for p in Path(sm, 'hl2sdk-manifests/manifests').glob('*.json')]
bms = next(m for m in manifests if m['name'] == 'bms')
target = '-target x86-linux-gnu.2.15 -O2 -fPIC -fvisibility=hidden -DNDEBUG -D_FILE_OFFSET_BITS=64 -fno-strict-aliasing'.split()
flags = '''-std=gnu++17 -shared -s -fvisibility-inlines-hidden -fno-threadsafe-statics
-fno-delete-null-pointer-checks -Wno-c++11-narrowing -Wno-date-time -Wno-inconsistent-missing-override
-Wno-expansion-to-defined -Wno-deprecated-declarations -Wno-register -Wno-invalid-offsetof
-DLINUX -D_LINUX -DPOSIX -DGNUC -DHAVE_STDINT_H -DRAD_TELEMETRY_DISABLED -DCOMPILER_GCC -DHL2_DLL -DHL2MP
-fdelayed-template-parsing -ffunction-sections -fdata-sections -Wl,--gc-sections'''.split()
flags += [f"-DSE_{m['define']}={m['code']}" for m in manifests]
flags += [f"-DSOURCE_ENGINE={bms['code']}"] + ['-D'+d for d in bms['linux']['defines']]
includes = ['Extension', npc+'/extension/shared', mm+'/core', mm+'/core/sourcehook']
includes += [sm+'/'+d for d in ('public', 'public/amtl', 'public/amtl/amtl', 'public/extensions', 'sourcepawn/include',
                                'public/safetyhook/include', 'public/safetyhook/zydis')]
includes += [sdk+'/'+d for d in bms['include_paths']+['public/toolframework']] + [sdk]
flags += ['-I'+d for d in includes]
sources = sorted(p.as_posix() for p in Path('Extension').rglob('*.cpp'))
sources += [sm+'/public/smsdk_ext.cpp', sm+'/public/CDetour/detours.cpp', mm+'/support/linux-bms/finalize.cpp']
# SourceMod's SafetyHook copy can relocate the GCC PIC thunks in Linux function prologues.
sources += [sm+'/public/safetyhook/src/'+s+'.cpp' for s in ('allocator', 'inline_hook', 'utility', 'os.linux')]
sources += [sdk+'/tier1/'+s+'.cpp' for s in ('interface', 'convar', 'tier1', 'strtools', 'KeyValues', 'utlbuffer',
                                           'utlstring', 'utlsymbol', 'characterset')]
sources += [sdk+'/mathlib/'+s+'.cpp' for s in ('mathlib_base', 'sse', 'sseconst', 'color_conversion')]
# The SDK's mempool.cpp expects the unqualified max from the Windows headers.
pool = work/'mempool.cpp'
pool.write_text('#include <algorithm>\nusing std::max;\n#include <tier1/mempool.cpp>\n')
sources.append(pool.as_posix())
script = work/'exports.map'
script.write_text('{ global: GetSMExtAPI; CreateInterface_MMS; local: *; };\n')
binary = work/'pickups_schema.ext.2.bms.so'
plugins = work/'plugins'
plugins.mkdir(exist_ok=True)
with (work/'build.log').open('wb') as log:
    def run(*command):
        subprocess.run([str(c) for c in command], check=True, stdout=log, stderr=subprocess.STDOUT)
    zydis = sm+'/public/safetyhook/zydis'
    run(args.zig, 'cc', '-I'+zydis, *target, '-c', zydis+'/Zydis.c', '-o', work/'zydis.o')
    run(args.zig, 'c++', *target, *flags, *sources, work/'zydis.o', '-Wl,--version-script='+script.as_posix(),
        '-ldl', '-lpthread', '-lrt', '-lm', '-o', binary)
    for plugin in ('Pawn/pickups_schema.sp', 'tests/linux_schema.sp'):
        run(spcomp, plugin, *['-i'+d for d in ('Pawn/include', sm+'/plugins/include', npc+'/scripting/include')],
            '-o'+(plugins/Path(plugin).with_suffix('.smx').name).as_posix())
package = work/'pickups_schema-bms-linux-x86.zip'
with zipfile.ZipFile(package, 'w', zipfile.ZIP_DEFLATED) as archive:
    archive.write(binary, 'addons/sourcemod/extensions/'+binary.name)
    # No .autoload file: pickups_schema.smx loads the extension after CBaseNPC, as in the Workshop version.
    # The reverse order would delay the runtime until the first game frame of a map.
    for name in ('pickups_schema.txt', 'pickups_schema_hud.txt'):
        archive.write('gamedata/'+name, 'addons/sourcemod/gamedata/'+name)
    archive.write(plugins/'pickups_schema.smx', 'addons/sourcemod/plugins/pickups_schema.smx')
# Test content for HCAD stays apart from the release package.
test_package = work/'pickups_schema-hcad-test.zip'
fixture = Path('tests/linux-game-fixture')
with zipfile.ZipFile(test_package, 'w', zipfile.ZIP_DEFLATED) as archive:
    archive.write(plugins/'linux_schema.smx', 'addons/sourcemod/plugins/linux_schema.smx')
    for path in sorted(p for p in fixture.rglob('*') if p.is_file()):
        archive.write(path, path.relative_to(fixture).as_posix())
print(binary, package, test_package, sep='\n')
