#include "extension.h"
namespace ps
{

//-----------------------------------------------------------------------------
// Purpose: Copies a plugin string while reporting invalid SourcePawn addresses.
//-----------------------------------------------------------------------------
static std::string ReadSchemaString( IPluginContext *pContext, cell_t iLocalAddress )
{
	char *pszValue = nullptr;
	if ( pContext->LocalToString( iLocalAddress, &pszValue ) != SP_ERROR_NONE )
	{
		pContext->ThrowNativeError( "Invalid schema string address" );
		return {};
	}
	return pszValue ? pszValue : "";
}

//-----------------------------------------------------------------------------
// Purpose: Reports a rejected declaration and returns its native success value.
//-----------------------------------------------------------------------------
static cell_t RegistrationResult( bool result )
{
	if ( !result )
	{
		LogOnce( "bind:" + g_PickupsSchema.Error(), "Registration rejected: " + g_PickupsSchema.Error() );
	}
	return result;
}

//-----------------------------------------------------------------------------
// Purpose: Copies native weapon arguments into an owned schema declaration.
//-----------------------------------------------------------------------------
template <bool Replace> static cell_t BindWeapon( IPluginContext *pContext, const cell_t *pParams )
{
	Weapon weaponEntry;
	weaponEntry.classname = ReadSchemaString( pContext, pParams[1] );
	weaponEntry.flags = pParams[2];
	weaponEntry.ironSightsType = pParams[3];
	weaponEntry.quickSwitchConvarName = ReadSchemaString( pContext, pParams[4] );
	return RegistrationResult( g_PickupsSchema.BindWeapon( std::move( weaponEntry ), Replace ) );
}

//-----------------------------------------------------------------------------
// Purpose: Decodes the public item-native layouts without changing their argument order.
//-----------------------------------------------------------------------------
template <bool Replace, ItemKind Kind> static cell_t BindItem( IPluginContext *pContext, const cell_t *pParams )
{
	Item itemEntry;
	itemEntry.classname = ReadSchemaString( pContext, pParams[1] );
	itemEntry.kind = Kind;
	if ( Kind == ItemKind::Item )
	{
		itemEntry.flags = pParams[2];
	}
	else if ( Kind == ItemKind::WeaponPickup )
	{
		itemEntry.weaponName = ReadSchemaString( pContext, pParams[2] );
		itemEntry.ammoName = ReadSchemaString( pContext, pParams[3] );
		itemEntry.ammoCountConvarName = ReadSchemaString( pContext, pParams[4] );
		itemEntry.flags = pParams[5];
	}
	else
	{
		itemEntry.ammoName = ReadSchemaString( pContext, pParams[2] );
		itemEntry.ammoCountConvarName = ReadSchemaString( pContext, pParams[3] );
		itemEntry.flags = pParams[4];
	}
	return RegistrationResult( g_PickupsSchema.BindItem( std::move( itemEntry ), Replace ) );
}

//-----------------------------------------------------------------------------
// Purpose: Copies native ammo arguments, including float cells and ConVar names.
//-----------------------------------------------------------------------------
template <bool Replace> static cell_t BindAmmo( IPluginContext *pContext, const cell_t *pParams )
{
	Ammo ammoEntry;
	ammoEntry.name = ReadSchemaString( pContext, pParams[1] );
	ammoEntry.damageType = pParams[2];
	ammoEntry.tracerType = pParams[3];
	ammoEntry.playerDamageConvarName = ReadSchemaString( pContext, pParams[4] );
	ammoEntry.npcDamageConvarName = ReadSchemaString( pContext, pParams[5] );
	ammoEntry.maxCarryConvarName = ReadSchemaString( pContext, pParams[6] );
	ammoEntry.physicsForceImpulse = sp_ctof( pParams[7] );
	ammoEntry.flags = pParams[8];
	ammoEntry.minSplashSize = pParams[9];
	ammoEntry.maxSplashSize = pParams[10];
	ammoEntry.showIcon = pParams[11] != 0;
	return RegistrationResult( g_PickupsSchema.BindAmmo( std::move( ammoEntry ), Replace ) );
}

//-----------------------------------------------------------------------------
// Purpose: Exposes the registered shotgun capability to SourcePawn.
//-----------------------------------------------------------------------------
static cell_t IsShotgun( IPluginContext *, const cell_t *pParams )
{
	return g_PickupsSchema.HasWeaponFlag( pParams[1], Shotgun );
}

//-----------------------------------------------------------------------------
// Purpose: Exposes the registered Glock capability to SourcePawn.
//-----------------------------------------------------------------------------
static cell_t IsGlock( IPluginContext *, const cell_t *pParams )
{
	return g_PickupsSchema.HasWeaponFlag( pParams[1], Glock );
}

//-----------------------------------------------------------------------------
// Purpose: Reloads the custom HUD cache only when the client runtime is available.
//-----------------------------------------------------------------------------
static cell_t Reload( IPluginContext *, const cell_t * )
{
	if ( !g_Extension.Ready() || g_Engine->IsDedicatedServer() )
	{
		return 0;
	}
	ReloadHud();
	return 1;
}

//-----------------------------------------------------------------------------
// Purpose: Exposes schema runtime readiness to SourcePawn.
//-----------------------------------------------------------------------------
static cell_t IsReady( IPluginContext *, const cell_t * )
{
	return g_Extension.Ready();
}

//-----------------------------------------------------------------------------
// Purpose: Resolves the table selected by the native adapter without modifying registration.
//-----------------------------------------------------------------------------
template <int Kind> static cell_t LookupSchemaID( IPluginContext *pContext, const cell_t *pParams )
{
	std::string name = ReadSchemaString( pContext, pParams[1] );
	return Kind == 0   ? g_PickupsSchema.WeaponId( name )
	       : Kind == 1 ? g_PickupsSchema.AmmoId( name )
	                   : g_PickupsSchema.ItemId( name );
}
const sp_nativeinfo_t Natives[] = { { "BindWeaponToClassname", BindWeapon<false> },
                                    { "OverrideBindWeaponToClassname", BindWeapon<true> },
                                    { "BindItemToClassname", BindItem<false, ItemKind::Item> },
                                    { "OverrideBindItemToClassname", BindItem<true, ItemKind::Item> },
                                    { "BindPickupWeaponToClassname", BindItem<false, ItemKind::WeaponPickup> },
                                    { "OverrideBindPickupWeaponToClassname", BindItem<true, ItemKind::WeaponPickup> },
                                    { "BindPickupAmmoToClassname", BindItem<false, ItemKind::AmmoPickup> },
                                    { "OverrideBindPickupAmmoToClassname", BindItem<true, ItemKind::AmmoPickup> },
                                    { "BindAmmoType", BindAmmo<false> },
                                    { "OverrideBindAmmoType", BindAmmo<true> },
                                    { "IsShotgunBind", IsShotgun },
                                    { "IsGlockBind", IsGlock },
                                    { "ReloadPickupsSchemaHud", Reload },
                                    { "IsPickupsSchemaReady", IsReady },
                                    { "GetPickupSchemaWeaponID", LookupSchemaID<0> },
                                    { "GetPickupSchemaAmmoID", LookupSchemaID<1> },
                                    { "GetPickupSchemaItemID", LookupSchemaID<2> },
                                    { nullptr, nullptr } };
} // namespace ps
