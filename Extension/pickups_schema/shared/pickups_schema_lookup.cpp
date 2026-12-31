#include "extension.h"

namespace ps
{
//-----------------------------------------------------------------------------
// Purpose: Resolves custom weapon IDs while retaining the retail server lookup.
//-----------------------------------------------------------------------------
DETOUR_DECL_STATIC1( ServerWeaponIDToClassname, const char *, int, iWeaponID )
{
	if ( iWeaponID < 16 )
	{
		return DETOUR_STATIC_CALL( ServerWeaponIDToClassname )( iWeaponID );
	}

	const Weapon *pWeaponEntry = g_PickupsSchema.GetWeapon( iWeaponID );
	return pWeaponEntry ? pWeaponEntry->classname.c_str() : nullptr;
}

//-----------------------------------------------------------------------------
// Purpose: Resolves registered weapon names before falling back to the retail lookup.
//-----------------------------------------------------------------------------
DETOUR_DECL_STATIC1( ServerClassnameToWeaponID, int, const char *, pszName )
{
	int iWeaponID = pszName ? g_PickupsSchema.WeaponId( pszName ) : -1;
	return iWeaponID >= 16 ? iWeaponID : DETOUR_STATIC_CALL( ServerClassnameToWeaponID )( pszName );
}

//-----------------------------------------------------------------------------
// Purpose: Resolves custom ammo IDs while retaining the retail server lookup.
//-----------------------------------------------------------------------------
DETOUR_DECL_STATIC1( ServerAmmoIDToAmmoName, const char *, int, iAmmoID )
{
	if ( iAmmoID < 17 )
	{
		return DETOUR_STATIC_CALL( ServerAmmoIDToAmmoName )( iAmmoID );
	}

	const Ammo *pAmmoEntry = g_PickupsSchema.GetAmmo( iAmmoID );
	return pAmmoEntry ? pAmmoEntry->name.c_str() : nullptr;
}

// Retail Windows server has no separate inverse helper for this table.
#if !defined _WIN32
//-----------------------------------------------------------------------------
// Purpose: Resolves registered ammo names before falling back to the retail lookup.
//-----------------------------------------------------------------------------
DETOUR_DECL_STATIC1( ServerAmmoNameToAmmoID, int, const char *, pszName )
{
	int iAmmoID = pszName ? g_PickupsSchema.AmmoId( pszName ) : -1;
	return iAmmoID >= 17 ? iAmmoID : DETOUR_STATIC_CALL( ServerAmmoNameToAmmoID )( pszName );
}
#endif

//-----------------------------------------------------------------------------
// Purpose: Resolves custom item IDs while retaining the retail server lookup.
//-----------------------------------------------------------------------------
DETOUR_DECL_STATIC1( ServerItemIDToClassname, const char *, int, iItemID )
{
	if ( iItemID < 30 )
	{
		return DETOUR_STATIC_CALL( ServerItemIDToClassname )( iItemID );
	}

	const Item *pItemEntry = g_PickupsSchema.GetItem( iItemID );
	return pItemEntry ? pItemEntry->classname.c_str() : nullptr;
}

// Retail Windows server has no separate inverse helper for this table.
#if !defined _WIN32
//-----------------------------------------------------------------------------
// Purpose: Resolves registered item names before falling back to the retail lookup.
//-----------------------------------------------------------------------------
DETOUR_DECL_STATIC1( ServerClassnameToItemID, int, const char *, pszName )
{
	int iItemID = pszName ? g_PickupsSchema.ItemId( pszName ) : -1;
	return iItemID >= 30 ? iItemID : DETOUR_STATIC_CALL( ServerClassnameToItemID )( pszName );
}
#endif

//-----------------------------------------------------------------------------
// Purpose: Resolves custom weapon IDs while retaining the retail client lookup.
//-----------------------------------------------------------------------------
DETOUR_DECL_STATIC1( ClientWeaponIDToClassname, const char *, int, iWeaponID )
{
	if ( iWeaponID < 16 )
	{
		return DETOUR_STATIC_CALL( ClientWeaponIDToClassname )( iWeaponID );
	}

	const Weapon *pWeaponEntry = g_PickupsSchema.GetWeapon( iWeaponID );
	return pWeaponEntry ? pWeaponEntry->classname.c_str() : nullptr;
}

//-----------------------------------------------------------------------------
// Purpose: Resolves registered weapon names before falling back to the retail lookup.
//-----------------------------------------------------------------------------
DETOUR_DECL_STATIC1( ClientClassnameToWeaponID, int, const char *, pszName )
{
	int iWeaponID = pszName ? g_PickupsSchema.WeaponId( pszName ) : -1;
	return iWeaponID >= 16 ? iWeaponID : DETOUR_STATIC_CALL( ClientClassnameToWeaponID )( pszName );
}

//-----------------------------------------------------------------------------
// Purpose: Resolves custom ammo IDs while retaining the retail client lookup.
//-----------------------------------------------------------------------------
DETOUR_DECL_STATIC1( ClientAmmoIDToAmmoName, const char *, int, iAmmoID )
{
	if ( iAmmoID < 17 )
	{
		return DETOUR_STATIC_CALL( ClientAmmoIDToAmmoName )( iAmmoID );
	}

	const Ammo *pAmmoEntry = g_PickupsSchema.GetAmmo( iAmmoID );
	return pAmmoEntry ? pAmmoEntry->name.c_str() : nullptr;
}

//-----------------------------------------------------------------------------
// Purpose: Resolves registered ammo names before falling back to the retail lookup.
//-----------------------------------------------------------------------------
DETOUR_DECL_STATIC1( ClientAmmoNameToAmmoID, int, const char *, pszName )
{
	int iAmmoID = pszName ? g_PickupsSchema.AmmoId( pszName ) : -1;
	return iAmmoID >= 17 ? iAmmoID : DETOUR_STATIC_CALL( ClientAmmoNameToAmmoID )( pszName );
}

//-----------------------------------------------------------------------------
// Purpose: Resolves custom item IDs while retaining the retail client lookup.
//-----------------------------------------------------------------------------
DETOUR_DECL_STATIC1( ClientItemIDToClassname, const char *, int, iItemID )
{
	if ( iItemID < 30 )
	{
		return DETOUR_STATIC_CALL( ClientItemIDToClassname )( iItemID );
	}

	const Item *pItemEntry = g_PickupsSchema.GetItem( iItemID );
	return pItemEntry ? pItemEntry->classname.c_str() : nullptr;
}

//-----------------------------------------------------------------------------
// Purpose: Installs only the mapping helpers present on the requested side and platform.
//-----------------------------------------------------------------------------
bool InitMappings( bool bClient )
{
	if ( !bClient )
	{
		AddDetour( DETOUR_CREATE_STATIC( ServerWeaponIDToClassname, "WeaponIDToClassname" ), "WeaponIDToClassname" );
		AddDetour( DETOUR_CREATE_STATIC( ServerClassnameToWeaponID, "ClassnameToWeaponID" ), "ClassnameToWeaponID" );
		AddDetour( DETOUR_CREATE_STATIC( ServerAmmoIDToAmmoName, "AmmoIDToAmmoName" ), "AmmoIDToAmmoName" );
#if !defined _WIN32
		AddDetour( DETOUR_CREATE_STATIC( ServerAmmoNameToAmmoID, "AmmoNameToAmmoID" ), "AmmoNameToAmmoID" );
#endif
		AddDetour( DETOUR_CREATE_STATIC( ServerItemIDToClassname, "ItemIDToClassname" ), "ItemIDToClassname" );
#if !defined _WIN32
		AddDetour( DETOUR_CREATE_STATIC( ServerClassnameToItemID, "ClassnameToItemID" ), "ClassnameToItemID" );
#endif
	}
	if ( bClient )
	{
		AddDetour( DETOUR_CREATE_STATIC( ClientWeaponIDToClassname, "WeaponIDToClassname_Client" ), "WeaponIDToClassname_Client" );
		AddDetour( DETOUR_CREATE_STATIC( ClientClassnameToWeaponID, "ClassnameToWeaponID_Client" ), "ClassnameToWeaponID_Client" );
		AddDetour( DETOUR_CREATE_STATIC( ClientAmmoIDToAmmoName, "AmmoIDToAmmoName_Client" ), "AmmoIDToAmmoName_Client" );
		AddDetour( DETOUR_CREATE_STATIC( ClientAmmoNameToAmmoID, "AmmoNameToAmmoID_Client" ), "AmmoNameToAmmoID_Client" );
		AddDetour( DETOUR_CREATE_STATIC( ClientItemIDToClassname, "ItemIDToClassname_Client" ), "ItemIDToClassname_Client" );
	}
	return true;
}
}
