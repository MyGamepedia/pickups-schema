#if defined _pickups_schema_included
 #endinput
#endif
#define _pickups_schema_included
#define MAX_CUSTOM_WEAPONS 150
#define PS_WEAPON_ICON (1 << 0)
#define PS_WEAPON_QUICKSWITCH (1 << 1) // Stored; unused in v1.
#define PS_WEAPON_RELOADPOINT (1 << 2)
#define PS_WEAPON_SHOTGUN (1 << 3)
#define PS_WEAPON_IMPULSEGIVE (1 << 4)
#define PS_WEAPON_GLOCK (1 << 5)
#define PS_WEAPON_CROSSBOW (1 << 6)
#define PS_ITEM_ICON (1 << 0)
#define PS_ITEM_HEALTHKIT (1 << 1)
#define PS_ITEM_BATTERY (1 << 2)
#define PS_ITEM_LONGJUMP (1 << 3)
#define PS_ITEM_SUIT (1 << 4)

#define POUNDS_PER_KG  2.2  
#define KG_PER_POUND   (1.0 / POUNDS_PER_KG)  
  
// convert from pounds to kg  
#define lbs2kg(%1)  ((%1) * KG_PER_POUND)  
#define kg2lbs(%1)  ((%1) * POUNDS_PER_KG)

// exaggerate all of the forces, but use real numbers to keep them consistent
#define BULLET_IMPULSE_EXAGGERATION			3.5

#define BULLET_MASS_GRAINS_TO_LB(%1) (0.002285 * (%1) / 16.0)
#define BULLET_MASS_GRAINS_TO_KG(%1) lbs2kg(BULLET_MASS_GRAINS_TO_LB(%1))  

// convert a velocity in ft/sec and a mass in grains to an impulse in kg in/s
#define BULLET_IMPULSE(%1,%2)        ((%2) * 12 * BULLET_MASS_GRAINS_TO_KG(%1) * BULLET_IMPULSE_EXAGGERATION)  

// Requires cbasenpc.inc to be included first. Call from OnPluginStart.
#if defined _cbasenpc_entityfactoryclient_included
stock void InstallCBasePickupFactoryClient(CEntityFactoryClient &pFactoryClient, const char[] szClassname, const char[] szClientClass, const char[] szDataTable)
{
	pFactoryClient = new CEntityFactoryClient(szClassname);
	pFactoryClient.DefineClientClass(szClientClass, szDataTable, "CBasePickup");
	pFactoryClient.DeriveFromNetworkClass("CBasePickup");
	pFactoryClient.Install();
}
#endif

// Bind in OnPluginStart. Finalization is automatic after all plugins load.
// Override requires an existing custom entry and preserves its ID.
native bool BindWeaponToClassname(const char[] classname, int weaponFlags=PS_WEAPON_ICON, int ironSightsType=0, const char[] quickSwitchConvarName="");
native bool OverrideBindWeaponToClassname(const char[] classname, int weaponFlags=PS_WEAPON_ICON, int ironSightsType=0, const char[] quickSwitchConvarName="");
native bool BindItemToClassname(const char[] classname, int itemFlags=PS_ITEM_ICON);
native bool OverrideBindItemToClassname(const char[] classname, int itemFlags=PS_ITEM_ICON);
native bool BindPickupWeaponToClassname(const char[] classname, const char[] weapon, const char[] ammo="", const char[] ammoCountConvar="", int itemFlags=PS_ITEM_ICON);
native bool OverrideBindPickupWeaponToClassname(const char[] classname, const char[] weapon, const char[] ammo="", const char[] ammoCountConvar="", int itemFlags=PS_ITEM_ICON);
native bool BindPickupAmmoToClassname(const char[] classname, const char[] ammo, const char[] ammoCountConvar, int itemFlags=PS_ITEM_ICON);
native bool OverrideBindPickupAmmoToClassname(const char[] classname, const char[] ammo, const char[] ammoCountConvar, int itemFlags=PS_ITEM_ICON);
native bool BindAmmoType(const char[] name, int damageType, int tracerType, const char[] playerDamageConvar, const char[] npcDamageConvar, const char[] maxCarryConvar, float physicsForceImpulse, int flags, int minSplashSize=4, int maxSplashSize=8, bool showIcon=true);
native bool OverrideBindAmmoType(const char[] name, int damageType, int tracerType, const char[] playerDamageConvar, const char[] npcDamageConvar, const char[] maxCarryConvar, float physicsForceImpulse, int flags, int minSplashSize=4, int maxSplashSize=8, bool showIcon=true);
native bool IsShotgunBind(int weaponId);
native bool IsGlockBind(int weaponId);
native int GetPickupSchemaWeaponID(const char[] classname);
native int GetPickupSchemaItemID(const char[] classname);
native int GetPickupSchemaAmmoID(const char[] name);
native bool IsPickupsSchemaReady();
native bool ReloadPickupsSchemaHud();

public Extension __ext_pickups_schema =
{
    name = "PickupsSchema",
    file = "pickups_schema.ext",
    autoload = 1,
    required = 1
};
