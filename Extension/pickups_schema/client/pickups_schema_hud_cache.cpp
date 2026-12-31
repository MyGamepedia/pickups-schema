#include "extension.h"
#include <vgui/ISurface.h>
#include <materialsystem/imaterialsystem.h>
#include <materialsystem/imaterial.h>
#include <materialsystem/imaterialvar.h>
#include <stdexcept>
#if defined _WIN32
#include <Windows.h>
#else
#include <cstring>
#include <dlfcn.h>
#include <link.h>
#endif
namespace ps
{
struct HudImage
{
	int textureId = -1;
	float scaleX = 1, scaleY = 1;
	bool valid = false;
	bool attempted = false;
	bool owned = false;
};
static std::vector<HudImage> s_HudImages[3]; // HUD categories: WEAPON=0, AMMO=1, ITEM=2.
static vgui::ISurface *s_pSurface = nullptr;
static IMaterialSystem *s_pMaterials = nullptr;

//-----------------------------------------------------------------------------
// Purpose: Distinguishes custom IDs within the three retail HUD categories.
//-----------------------------------------------------------------------------
static bool Custom( int iCategory, int iSchemaID )
{
	if ( iCategory == 0 )
	{
		return iSchemaID >= kFirstWeapon;
	}
	if ( iCategory == 1 )
	{
		return iSchemaID >= kFirstAmmo;
	}
	return iCategory == 2 && iSchemaID >= kFirstItem;
}

//-----------------------------------------------------------------------------
// Purpose: Lazily resolves an icon material and remembers both successful and failed attempts.
//-----------------------------------------------------------------------------
static HudImage *Image( int iCategory, int iSchemaID )
{
	if ( iCategory < 0 || iCategory > 2 || iSchemaID < 0 ||
	     static_cast<size_t>( iSchemaID ) >= s_HudImages[iCategory].size() )
	{
		return nullptr;
	}
	HudImage &hudImage = s_HudImages[iCategory][iSchemaID];
	if ( hudImage.attempted )
	{
		return &hudImage;
	}
	// A failed material lookup is cached too, until the explicit image-cache reload.
	hudImage.attempted = true;
	std::string materialName;
	if ( iCategory == 0 )
	{
		const Weapon *pWeaponEntry = g_PickupsSchema.GetWeapon( iSchemaID );
		if ( !pWeaponEntry || !( pWeaponEntry->flags & WeaponIcon ) )
		{
			return &hudImage;
		}
		materialName = pWeaponEntry->classname;
	}
	if ( iCategory == 1 )
	{
		const Ammo *pAmmoEntry = g_PickupsSchema.GetAmmo( iSchemaID );
		if ( !pAmmoEntry || !pAmmoEntry->showIcon )
		{
			return &hudImage;
		}
		materialName = "ammo_" + pAmmoEntry->name;
	}
	if ( iCategory == 2 )
	{
		const Item *pItemEntry = g_PickupsSchema.GetItem( iSchemaID );
		if ( !pItemEntry || !( pItemEntry->flags & ItemIcon ) )
		{
			return &hudImage;
		}
		const Weapon *pWeaponEntry = g_PickupsSchema.GetWeapon( pItemEntry->weaponId );
		materialName = pWeaponEntry ? pWeaponEntry->classname : pItemEntry->classname;
	}
	materialName = "vgui/hud/" + materialName;
	IMaterial *pMaterial = s_pMaterials->FindMaterial( materialName.c_str(), "VGUI", false );
	if ( !pMaterial || pMaterial->IsErrorMaterial() )
	{
		LogOnce( "icon:" + materialName, "Missing pickup HUD material " + materialName );
		return &hudImage;
	}
	bool bFound = false;
	IMaterialVar *pMaterialVar = pMaterial->FindVar( "$horizontal_scale", &bFound, false );
	if ( bFound && pMaterialVar )
	{
		hudImage.scaleX = pMaterialVar->GetFloatValue();
	}
	bFound = false;
	pMaterialVar = pMaterial->FindVar( "$vertical_scale", &bFound, false );
	if ( bFound && pMaterialVar )
	{
		hudImage.scaleY = pMaterialVar->GetFloatValue();
	}
	if ( !( hudImage.scaleX > 0 ) )
	{
		hudImage.scaleX = 1;
	}
	if ( !( hudImage.scaleY > 0 ) )
	{
		hudImage.scaleY = 1;
	}
	hudImage.textureId = s_pSurface->DrawGetTextureId( materialName.c_str() );
	if ( hudImage.textureId == -1 )
	{
		hudImage.textureId = s_pSurface->CreateNewTextureID( false, false );
		hudImage.owned = true;
		s_pSurface->DrawSetTextureFile( hudImage.textureId, materialName.c_str(), 1, false );
	}
	hudImage.valid = hudImage.textureId != -1;
	return &hudImage;
}

//-----------------------------------------------------------------------------
// Purpose: Returns cached custom textures while retaining the original retail texture lookup.
//-----------------------------------------------------------------------------
DETOUR_DECL_STATIC2( Texture, int, int, iCategory, int, iSchemaID )
{
	if ( !Custom( iCategory, iSchemaID ) )
	{
		return DETOUR_STATIC_CALL( Texture )( iCategory, iSchemaID );
	}
	HudImage *pHudImage = Image( iCategory, iSchemaID );
	return pHudImage && pHudImage->valid ? pHudImage->textureId : -1;
}

//-----------------------------------------------------------------------------
// Purpose: Returns custom icon scales while preserving the retail scale path.
//-----------------------------------------------------------------------------
DETOUR_DECL_STATIC4( Scale, void, int, iCategory, int, iSchemaID, float *, pHorizontalScale, float *, pVerticalScale )
{
	if ( !Custom( iCategory, iSchemaID ) )
	{
		DETOUR_STATIC_CALL( Scale )( iCategory, iSchemaID, pHorizontalScale, pVerticalScale );
		return;
	}
	HudImage *pHudImage = Image( iCategory, iSchemaID );
	if ( pHorizontalScale )
	{
		*pHorizontalScale = pHudImage ? pHudImage->scaleX : 1;
	}
	if ( pVerticalScale )
	{
		*pVerticalScale = pHudImage ? pHudImage->scaleY : 1;
	}
}

//-----------------------------------------------------------------------------
// Purpose: Destroys only textures owned by this cache before discarding image records.
//-----------------------------------------------------------------------------
void ClearHud()
{
	for ( std::vector<HudImage> &categoryImages : s_HudImages )
	{
		for ( HudImage &hudImage : categoryImages )
		{
			if ( hudImage.owned && hudImage.textureId != -1 && s_pSurface )
			{
				s_pSurface->DestroyTextureID( hudImage.textureId );
			}
		}
		categoryImages.clear();
	}
}

//-----------------------------------------------------------------------------
// Purpose: Rebuilds the category tables after clearing owned texture resources.
//-----------------------------------------------------------------------------
void ReloadHud()
{
	ClearHud();
	s_HudImages[0].resize( g_PickupsSchema.Weapons().size() );
	s_HudImages[1].resize( g_PickupsSchema.Ammunition().size() );
	s_HudImages[2].resize( g_PickupsSchema.Items().size() );
}
#if defined _WIN32

//-----------------------------------------------------------------------------
// Purpose: Requires a loaded module's factory without loading another module instance.
//-----------------------------------------------------------------------------
static CreateInterfaceFn ModuleFactory( const char *pszModuleName )
{
	HMODULE hModule = GetModuleHandleA( pszModuleName );
	CreateInterfaceFn pfnCreateInterface =
	    hModule ? reinterpret_cast<CreateInterfaceFn>( GetProcAddress( hModule, CREATEINTERFACE_PROCNAME ) ) : nullptr;
	if ( !pfnCreateInterface )
	{
		throw std::runtime_error( std::string( "Missing module factory " ) + pszModuleName );
	}
	return pfnCreateInterface;
}
#else
struct ModuleSearch
{
	const char *pszModuleName;
	std::string modulePath;
};

//-----------------------------------------------------------------------------
// Purpose: Remembers the full path of a loaded module with the requested file name.
//-----------------------------------------------------------------------------
static int FindLoadedModule( dl_phdr_info *pModuleInfo, size_t, void *pUserData )
{
	ModuleSearch *pSearch = static_cast<ModuleSearch *>( pUserData );
	const char *pszModulePath = pModuleInfo->dlpi_name;
	if ( !pszModulePath )
	{
		return 0;
	}
	const char *pszFileName = strrchr( pszModulePath, '/' );
	pszFileName = pszFileName ? pszFileName + 1 : pszModulePath;
	if ( strcmp( pszFileName, pSearch->pszModuleName ) )
	{
		return 0;
	}
	pSearch->modulePath = pszModulePath;
	return 1; // Stop the enumeration.
}

//-----------------------------------------------------------------------------
// Purpose: Requires a loaded module's factory without loading another module instance.
//-----------------------------------------------------------------------------
static CreateInterfaceFn ModuleFactory( const char *pszModuleName )
{
	// The game libraries have no DT_SONAME, so dlopen cannot match them by a bare
	// file name. Take the path from the loader and only borrow the existing handle.
	ModuleSearch moduleSearch{ pszModuleName, std::string() };
	dl_iterate_phdr( FindLoadedModule, &moduleSearch );
	void *hModule = moduleSearch.modulePath.empty()
	                    ? nullptr
	                    : dlopen( moduleSearch.modulePath.c_str(), RTLD_NOW | RTLD_NOLOAD );
	CreateInterfaceFn pfnCreateInterface =
	    hModule ? reinterpret_cast<CreateInterfaceFn>( dlsym( hModule, CREATEINTERFACE_PROCNAME ) ) : nullptr;
	if ( hModule )
	{
		dlclose( hModule ); // Drops only the reference added by dlopen.
	}
	if ( !pfnCreateInterface )
	{
		throw std::runtime_error( std::string( "Missing module factory " ) + pszModuleName );
	}
	return pfnCreateInterface;
}
#endif

//-----------------------------------------------------------------------------
// Purpose: Acquires mandatory HUD interfaces and installs custom texture and scale wrappers.
//-----------------------------------------------------------------------------
bool InitHud()
{
#if defined _WIN32
	const char *pszSurfaceModule = "vguimatsurface.dll";
	const char *pszMaterialModule = "materialsystem.dll";
#else
	const char *pszSurfaceModule = "vguimatsurface.so";
	const char *pszMaterialModule = "materialsystem.so";
#endif
	s_pSurface =
	    static_cast<vgui::ISurface *>( ModuleFactory( pszSurfaceModule )( VGUI_SURFACE_INTERFACE_VERSION, nullptr ) );
	s_pMaterials = static_cast<IMaterialSystem *>(
	    ModuleFactory( pszMaterialModule )( MATERIAL_SYSTEM_INTERFACE_VERSION, nullptr ) );
	if ( !s_pSurface || !s_pMaterials )
	{
		throw std::runtime_error( "Missing mandatory HUD surface/material interface" );
	}
	ReloadHud();
	AddDetour( DETOUR_CREATE_STATIC( Texture, "HudImageCache_GetTextureID" ), "HUD texture wrapper" );
	AddDetour( DETOUR_CREATE_STATIC( Scale, "HudImageCache_GetScale" ), "HUD scale wrapper" );
	return true;
}
} // namespace ps
