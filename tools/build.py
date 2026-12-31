"""Configure, compile, test and package an x86 build without changing dependencies."""
from pathlib import Path
import subprocess, os, sys, json, shutil, argparse
root=Path(__file__).resolve().parents[1]
parser=argparse.ArgumentParser()
parser.add_argument('--deps-root',default='C:/dev/sourcemod-project')
parser.add_argument('--debug',action='store_true',help='Build an unoptimized extension and emit full debug symbols')
args=parser.parse_args()
deps=Path(args.deps_root);env=os.environ.copy()
configuration='debug' if args.debug else 'release'
package=root/('build/package-debug' if args.debug else 'build/package')/'addons/sourcemod'
if os.name=='nt':
    vswhere=Path(os.environ.get('ProgramFiles(x86)','C:/Program Files (x86)'))/'Microsoft Visual Studio/Installer/vswhere.exe'
    vs=subprocess.check_output([str(vswhere),'-latest','-products','*','-requires','Microsoft.VisualStudio.Component.VC.Tools.x86.x64','-property','installationPath'],text=True).strip()
    vc=max((Path(vs)/'VC/Tools/MSVC').iterdir(),key=lambda p:tuple(int(v) for v in p.name.split('.')))
    kits=Path(os.environ.get('ProgramFiles(x86)','C:/Program Files (x86)'))/'Windows Kits/10'
    version=max(p.name for p in (kits/'Include').iterdir() if (p/'um/Windows.h').exists())
    env['PATH']=str(vc/'bin/Hostx64/x86')+';'+str(kits/'bin'/version/'x64')+';'+env['PATH']
    env['INCLUDE']=';'.join(str(p) for p in [vc/'include',kits/'Include'/version/'ucrt',kits/'Include'/version/'shared',kits/'Include'/version/'um',kits/'Include'/version/'winrt'])
    env['LIB']=';'.join(str(p) for p in [vc/'lib/x86',kits/'Lib'/version/'ucrt/x86',kits/'Lib'/version/'um/x86'])
def run(command,cwd=root):
    command=[str(x) for x in command]
    command[0]=shutil.which(command[0],path=env['PATH']) or command[0]
    subprocess.run(command,cwd=cwd,env=env,check=True)
run([sys.executable, '-m', 'unittest', 'discover', '-s', 'tests', '-p', 'test_*.py'])
if os.name=='nt':
    out=root/('build/windows-x86-debug' if args.debug else 'build/windows-x86');out.mkdir(parents=True,exist_ok=True)
    sdk=deps/'hl2sdk-bms';sm=deps/'sourcemod';npc=deps/'CBaseNPC-master';mms=deps/'metamod-source'
    includes=[root/'Extension',npc/'extension/shared',sm/'public',sm/'public/extensions',sm/'sourcepawn/include',sm/'public/amtl',sm/'public/amtl/amtl',mms/'core',mms/'core/sourcehook',npc/'third_party/safetyhook/include',npc/'third_party/safetyhook/zydis']
    includes += [sdk/p for p in ['public','public/engine','public/mathlib','public/vstdlib','public/tier0','public/tier1','public/toolframework','public/game/server','game/shared','common']]
    # /Z7 embeds compiler symbols in each object. This avoids mspdbsrv version
    # conflicts while the linker still emits the distributable extension PDB.
    build_flags=(['/Od','/Ob0','/Z7'] if args.debug else ['/O2'])
    flags=['/nologo','/std:c++17','/EHsc','/MT',*build_flags,'/Oy-','/GR-','/W3','/DWIN32','/D_WINDOWS','/DHL2_DLL','/DHL2MP','/DNOMINMAX','/DCOMPILER_MSVC32','/D_CRT_SECURE_NO_WARNINGS','/D_CRT_NONSTDC_NO_DEPRECATE','/utf-8']
    for manifest in (sm/'hl2sdk-manifests/manifests').glob('*.json'):
        m=json.loads(manifest.read_text());
        if 'define' in m and 'code' in m: flags.append(f'/DSE_{m["define"]}={m["code"]}')
    flags += ['/DSOURCE_ENGINE=11']+[f'/I{p}' for p in includes]
    sources=list((root/'Extension').rglob('*.cpp'))+[sm/'public/smsdk_ext.cpp',sm/'public/CDetour/detours.cpp']
    safety=npc/'third_party/safetyhook'
    sources += [safety/'src'/f for f in ['allocator.cpp','easy.cpp','inline_hook.cpp','mid_hook.cpp','utility.cpp','vmt_hook.cpp','os.windows.cpp']]
    run(['cl.exe',*flags,'/c','/MP4',*sources],cwd=out)
    run(['cl.exe','/nologo','/EHsc','/MT',*build_flags,'/c',f'/I{root/"Extension/pickups_schema/shared"}',root/'tests/registry_tests.cpp'],cwd=out)
    run(['link.exe','/nologo',out/'registry_tests.obj',out/'pickups_schema_registry.obj',f'/OUT:{out/"registry_tests.exe"}'],cwd=out)
    run([out/'registry_tests.exe'])
    run(['cl.exe','/nologo','/MT',*build_flags,'/c',f'/I{safety/"zydis"}',safety/'zydis/Zydis.c'],cwd=out)
    binary=out/'pickups_schema.ext.2.bms.dll'
    objects=[p for p in out.glob('*.obj') if p.stem!='registry_tests']
    link_flags=(['/DEBUG:FULL','/OPT:NOREF','/OPT:NOICF','/INCREMENTAL:NO',f'/PDB:{out/"pickups_schema.ext.2.bms.pdb"}'] if args.debug else [])
    run(['link.exe','/nologo','/DLL',f'/OUT:{binary}',*link_flags,*objects,*[sdk/'lib/public'/f for f in ['tier0.lib','tier1.lib','vstdlib.lib','mathlib.lib']], 'user32.lib','advapi32.lib'],cwd=out)
    (package/'extensions').mkdir(parents=True,exist_ok=True)
    shutil.copy2(binary,package/'extensions'/binary.name)
    if args.debug:
        shutil.copy2(out/'pickups_schema.ext.2.bms.pdb',package/'extensions'/'pickups_schema.ext.2.bms.pdb')
    (package/'extensions/pickups_schema.autoload').write_text('')
    shutil.copytree(root/'gamedata',package/'gamedata',dirs_exist_ok=True)
    shutil.copytree(root/'Pawn',package/'scripting',dirs_exist_ok=True)
else:
    cmake_build=root/f'build/cmake-{configuration}'
    run(['cmake','-S',root,'-B',cmake_build,f'-DCMAKE_BUILD_TYPE={"Debug" if args.debug else "Release"}',f'-DDEPS_ROOT={deps.as_posix()}'])
    run(['cmake','--build',cmake_build,'--parallel','4'])
    run(['ctest','--test-dir',cmake_build,'--output-on-failure'])
    run(['cmake','--install',cmake_build,'--prefix',package.parents[2]])
spcomp=deps/'sourcemod/build/package/addons/sourcemod/scripting/spcomp.exe'
if os.name=='nt' and spcomp.exists():
    includes=[root/'Pawn/include',deps/'sourcemod/plugins/include',deps/'CBaseNPC-master/scripting/include']
    # SourceScramble is a runtime helper dependency; use the real installed header.
    candidates=[root/'Pawn/include/sourcescramble.inc']+list((deps/'sourcemod').rglob('sourcescramble.inc'))
    if not candidates:
        print('SourceScramble header unavailable: helper plugin source packaged; supply its include to compile.',file=sys.stderr)
    else:
        includes.append(candidates[0].parent)
        plugins=package/'plugins';plugins.mkdir(parents=True,exist_ok=True)
        run([spcomp,root/'Pawn/pickups_schema.sp',*[f'-i{p}' for p in includes],f'-o{plugins/"pickups_schema.smx"}'])
        disabled=plugins/'disabled';disabled.mkdir(exist_ok=True)
        for fixture in ['schema_provider_a','schema_provider_b','schema_entity_creation']:
            run([spcomp,root/'tests'/f'{fixture}.sp',*[f'-i{p}' for p in includes],f'-o{disabled/f"{fixture}.smx"}'])
