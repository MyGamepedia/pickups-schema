"""Generate module-specific mapping hooks from the inspected platform contract."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
LINUX_ONLY_SERVER = {'AmmoNameToAmmoID', 'ClassnameToItemID'}
MAPPING_NAMES = ['WeaponIDToClassname', 'ClassnameToWeaponID', 'AmmoIDToAmmoName',
                 'AmmoNameToAmmoID', 'ItemIDToClassname', 'ClassnameToItemID']

def mapping_hooks(platform, client=False):
    if platform not in ('windows', 'linux'):
        raise ValueError(f'Unsupported platform: {platform}')
    names = [name for name in MAPPING_NAMES
             if not (client and name == 'ClassnameToItemID')
             and not (not client and platform == 'windows' and name in LINUX_ONLY_SERVER)]
    return [name + ('_Client' if client else '') for name in names]

def validate_mapping_signatures(data):
    """Check required entries, including entries absent from the signature list."""
    required = {}
    for platform, client in [('windows', False), ('windows', True), ('linux', False), ('linux', True)]:
        side = 'client' if client else 'server'
        names = mapping_hooks(platform, client)
        for name in names:
            signature = data.get('Signatures', {}).get(name, {})
            if not signature.get(platform):
                raise ValueError(f'Missing mandatory {platform} {side} mapping signature: {name}')
            if signature.get('library') != side:
                raise ValueError(f'Incorrect library for {platform} {side} mapping: {name}')
        required[f'{platform}_{side}'] = names
    return required

def render_mappings():
    """Keep the generated hooks readable without requiring a formatter at runtime."""
    lines = ['#include "extension.h"', '', 'namespace ps', '{']
    for side in ['Server', 'Client']:
        for table, entry, name_field, first_id, to_name, to_id in [
            ('Weapon', 'Weapon', 'classname', 16, 'WeaponIDToClassname', 'ClassnameToWeaponID'),
            ('Ammo', 'Ammo', 'name', 17, 'AmmoIDToAmmoName', 'AmmoNameToAmmoID'),
            ('Item', 'Item', 'classname', 30, 'ItemIDToClassname', 'ClassnameToItemID'),
        ]:
            id_argument = f'i{table}ID'
            entry_pointer = f'p{entry}Entry'
            lines += [
                '//-----------------------------------------------------------------------------',
                f'// Purpose: Resolves custom {table.lower()} IDs while retaining the retail {side.lower()} lookup.',
                '//-----------------------------------------------------------------------------',
                f'DETOUR_DECL_STATIC1( {side}{to_name}, const char *, int, {id_argument} )',
                '{',
                f'\tif ( {id_argument} < {first_id} )',
                '\t{',
                f'\t\treturn DETOUR_STATIC_CALL( {side}{to_name} )( {id_argument} );',
                '\t}',
                '',
                f'\tconst {entry} *{entry_pointer} = g_PickupsSchema.Get{entry}( {id_argument} );',
                f'\treturn {entry_pointer} ? {entry_pointer}->{name_field}.c_str() : nullptr;',
                '}',
                '',
            ]
            if side == 'Client' and to_id == 'ClassnameToItemID':
                continue
            linux_only = side == 'Server' and to_id in LINUX_ONLY_SERVER
            if linux_only:
                lines += [
                    '// Retail Windows server has no separate inverse helper for this table.',
                    '#if !defined _WIN32',
                ]
            lines += [
                '//-----------------------------------------------------------------------------',
                f'// Purpose: Resolves registered {table.lower()} names before falling back to the retail lookup.',
                '//-----------------------------------------------------------------------------',
                f'DETOUR_DECL_STATIC1( {side}{to_id}, int, const char *, pszName )',
                '{',
                f'\tint {id_argument} = pszName ? g_PickupsSchema.{table}Id( pszName ) : -1;',
                f'\treturn {id_argument} >= {first_id} ? {id_argument} : DETOUR_STATIC_CALL( {side}{to_id} )( pszName );',
                '}',
            ]
            if linux_only:
                lines += ['#endif']
            lines += ['']
    lines += [
        '//-----------------------------------------------------------------------------',
        '// Purpose: Installs only the mapping helpers present on the requested side and platform.',
        '//-----------------------------------------------------------------------------',
        'bool InitMappings( bool bClient )',
        '{',
    ]
    for side in ['Server', 'Client']:
        lines += ['\tif ( bClient )' if side == 'Client' else '\tif ( !bClient )', '\t{']
        for key in mapping_hooks('linux', side == 'Client'):
            linux_only = side == 'Server' and key in LINUX_ONLY_SERVER
            if linux_only:
                lines += ['#if !defined _WIN32']
            name = key.removesuffix('_Client')
            lines += [f'\t\tAddDetour( DETOUR_CREATE_STATIC( {side}{name}, "{key}" ), "{key}" );']
            if linux_only:
                lines += ['#endif']
        lines += ['\t}']
    lines += ['\treturn true;', '}', '}']
    return '\n'.join(lines) + '\n'

if __name__ == '__main__':
    (root / 'Extension/pickups_schema/shared/pickups_schema_lookup.cpp').write_text(render_mappings())
