"""Offline signature audit of the user's PE builds (stdlib only). tests/check-linux-native.py audits the ELF builds."""
import json, re, struct, pathlib, hashlib
from generate_mappings import validate_mapping_signatures, render_mappings
from generate_hud_gamedata import HUD_CONFIG, validate_hud_config

def kv(text):
    tokens = re.findall(r'"([^"\n]*)"|([{}])', re.sub(r'//[^\n]*', '', text))
    stream = iter([a if not b else b for a,b in tokens])
    def block(end=False):
        out = {}
        for key in stream:
            if key == '}': return out
            value = next(stream)
            out[key] = block(True) if value == '{' else value
        return out
    return block()

class PE:
    def __init__(self, path):
        self.path=path; self.data=pathlib.Path(path).read_bytes()
        p=struct.unpack_from('<I',self.data,60)[0]
        n=struct.unpack_from('<H',self.data,p+6)[0]
        opt=struct.unpack_from('<H',self.data,p+20)[0]
        self.base=struct.unpack_from('<I',self.data,p+52)[0]
        self.sections=[]
        for i in range(n):
            off=p+24+opt+40*i
            size,va,rawsize,raw=struct.unpack_from('<IIII',self.data,off+8)
            self.sections.append((va,raw,rawsize))
    def address(self,off):
        for va,raw,size in self.sections:
            if raw <= off < raw+size: return self.base+va+off-raw
    def read(self,va,count):
        for rva,raw,size in self.sections:
            if self.base+rva <= va < self.base+rva+size:
                return self.data[raw+va-self.base-rva:raw+va-self.base-rva+count]
    def find(self,signature):
        pattern=bytes(int(x,16) for x in re.findall(r'\\x([0-9A-Fa-f]{2})',signature))
        regex=b''.join(b'.' if b==42 else re.escape(bytes([b])) for b in pattern)
        return [self.address(m.start()) for m in re.finditer(regex,self.data,re.S)]

def audit(root):
    data=kv((root/'gamedata/pickups_schema.txt').read_text(encoding='utf-8-sig'))['Games']['#default']
    hud_data=kv((root/f'gamedata/{HUD_CONFIG}.txt').read_text(encoding='utf-8-sig'))['Games']['#default']
    validate_hud_config(data,hud_data)
    required_mappings=validate_mapping_signatures(data)
    generated=(root/'Extension/pickups_schema/shared/pickups_schema_lookup.cpp').read_text()
    assert generated==render_mappings(),'Generated mapping source differs from the audited platform contract'
    images={side:PE(path) for side,path in {
        'server':r'D:\Steam\steamapps\common\Black Mesa\bms\bin\server.dll',
        'client':r'D:\Steam\steamapps\common\Black Mesa\bms\bin\client.dll'}.items()}
    report={}
    for key,sig in data['Signatures'].items():
        if 'windows' in sig:
            found=images[sig['library']].find(sig['windows'])
            report[key]={'matches':len(found),'addresses':[hex(a) if a else None for a in found]}
    (root/'build').mkdir(exist_ok=True)
    (root/'build/signatures.json').write_text(json.dumps(report,indent=2))
    for key in ['CBlackMesaBaseWeapon::CanPlayPickupAnimation','CBlackMesaBaseWeapon::Deploy',
                'CBlackMesaPlayer::BumpWeapon','HudImageCache_GetTextureID','Crossbow_MouseSensitivity',
                'Crossbow_SteamInputLook','weaponParams_t::GetWeaponInfo']:
        print(key,report.get(key))
    print('Nonunique/missing:',{k:v for k,v in report.items() if v['matches']!=1})
    assert all(v['matches']==1 for v in report.values()),'Windows signature audit failed'
    hud_signatures={}
    for key,sig in hud_data['Signatures'].items():
        matches=images[sig['library']].find(sig['windows'])
        assert len(matches)==1,f'Helper HUD signature is not unique: {key}'
        hud_signatures[key]=matches[0]
    patches={}
    for name,patch in hud_data['MemPatches'].items():
        address=hud_signatures[patch['signature']]+int(patch['windows']['offset'][:-1],16)
        verify=bytes(int(x,16) for x in re.findall(r'\\x([0-9A-Fa-f]{2})',patch['windows']['verify']))
        actual=images['client'].read(address,len(verify))
        patches[name]={'address':hex(address),'valid':actual==verify}
        assert actual==verify,f'HUD patch mismatch: {name}'
    relatives={}
    for name,entry in data['Addresses'].items():
        if 'windows' not in entry:continue
        s=entry['windows'];side=data['Signatures'][s['signature']]['library'];image=images[side]
        operand=int(report[s['signature']]['addresses'][0],16)+int(s.get('offset','0'))
        assert image.read(operand-1,1)==b'\xe8',f'Expected E8 before {name}'
        target=operand+4+struct.unpack('<i',image.read(operand,4))[0]
        assert image.read(target,1),f'Invalid relative target {name}'
        relatives[name]={'operand':hex(operand),'target':hex(target)}
    audit_report={'sha256':{s:hashlib.sha256(i.data).hexdigest() for s,i in images.items()},
      'windows_signatures':len(report),'patches':patches,'relative_calls':relatives,
      'required_mappings':required_mappings,'helper_hud_config':HUD_CONFIG,
      'helper_hud_signatures':{key:hex(value) for key,value in hud_signatures.items()}}
    (root/'build/binary-audit.json').write_text(json.dumps(audit_report,indent=2))
    print(f'Validated {len(patches)} HUD patches and {len(relatives)} E8 operands')
    return data, images, report

if __name__=='__main__': audit(pathlib.Path(__file__).resolve().parents[1])
