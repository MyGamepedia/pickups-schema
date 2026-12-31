#include "pickups_schema_registry.h"
#include <utility>
#include <cmath>

ps::PickupsSchemaRegistry g_PickupsSchema;
namespace ps
{
namespace
{

//-----------------------------------------------------------------------------
// Purpose: Validates schema identifiers without accepting command separators or empty names.
//-----------------------------------------------------------------------------
bool ValidName( const std::string &name )
{
	if ( name.empty() || name.size() > 127 )
	{
		return false;
	}
	for ( unsigned char nCharacter : name )
	{
		if ( !( ( nCharacter >= 'a' && nCharacter <= 'z' ) || ( nCharacter >= 'A' && nCharacter <= 'Z' ) ||
		        ( nCharacter >= '0' && nCharacter <= '9' ) || nCharacter == '_' || nCharacter == '-' ||
		        nCharacter == '.' ) )
		{
			return false;
		}
	}
	return true;
}

//-----------------------------------------------------------------------------
// Purpose: Returns a registered ID or the shared invalid-ID sentinel.
//-----------------------------------------------------------------------------
int Find( const std::unordered_map<std::string, int> &nameToID, const std::string &name )
{
	std::unordered_map<std::string, int>::const_iterator nameIterator = nameToID.find( name );
	return nameIterator == nameToID.end() ? -1 : nameIterator->second;
}

//-----------------------------------------------------------------------------
// Purpose: Bounds-checks a schema table before exposing an immutable entry.
//-----------------------------------------------------------------------------
template <class T> const T *At( const std::vector<T> &entries, int iEntryID )
{
	return iEntryID >= 0 && static_cast<size_t>( iEntryID ) < entries.size() ? &entries[iEntryID] : nullptr;
}
} // namespace

//-----------------------------------------------------------------------------
// Purpose: Seeds immutable retail ID ranges and reserves the unused item slot.
//-----------------------------------------------------------------------------
PickupsSchemaRegistry::PickupsSchemaRegistry()
{
	const char *weaponClassnames[] = { "weapon_357",   "weapon_crossbow", "weapon_crowbar",  "weapon_frag",
	                                   "weapon_glock", "weapon_gluon",    "weapon_hivehand", "weapon_mp5",
	                                   "weapon_rpg",   "weapon_satchel",  "weapon_shotgun",  "weapon_snark",
	                                   "weapon_tau",   "weapon_tripmine", "weapon_headcrab", "weapon_assassin_glock" };
	const char *ammoNames[] = { "default",
	                            "9mm",
	                            "357",
	                            "bolt",
	                            "buckshot",
	                            "energy",
	                            "grenade_mp5",
	                            "grenade_rpg",
	                            "grenade_frag",
	                            "grenade_satchel",
	                            "grenade_tripmine",
	                            "grenade_hornet",
	                            "snark",
	                            "50cal",
	                            "sentry",
	                            "SniperRound",
	                            "SniperPenetratedRound" };
	const char *itemClassnames[] = { "item_ammo_glock",
	                                 "item_ammo_mp5",
	                                 "item_ammo_357",
	                                 "item_ammo_crossbow",
	                                 "item_ammo_shotgun",
	                                 "item_ammo_energy",
	                                 "item_grenade_mp5",
	                                 "item_grenade_rpg",
	                                 "item_weapon_357",
	                                 "item_weapon_crossbow",
	                                 "item_weapon_crowbar",
	                                 "item_weapon_frag",
	                                 "item_weapon_glock",
	                                 "item_weapon_gluon",
	                                 "item_weapon_hivehand",
	                                 "item_weapon_mp5",
	                                 "item_weapon_rpg",
	                                 "item_weapon_satchel",
	                                 "item_weapon_shotgun",
	                                 "item_weapon_snark",
	                                 "item_weapon_tau",
	                                 "item_weapon_tripmine",
	                                 "item_healthkit",
	                                 "item_battery",
	                                 "item_longjump",
	                                 "item_suit",
	                                 "item_syringe",
	                                 "item_ammo_box",
	                                 "prop_soda" };
	for ( const char *pszName : weaponClassnames )
	{
		Weapon weaponEntry;
		weaponEntry.classname = pszName;
		weaponIds_[pszName] = static_cast<int>( weapons_.size() );
		weapons_.push_back( weaponEntry );
	}
	weapons_[1].flags |= Crossbow;
	weapons_[1].ironSightsType = 1;
	weapons_[4].flags |= Glock | ReloadPoint;
	weapons_[10].flags |= Shotgun;
	for ( const char *pszName : ammoNames )
	{
		Ammo ammoEntry;
		ammoEntry.name = pszName;
		ammoIds_[pszName] = static_cast<int>( ammo_.size() );
		ammo_.push_back( ammoEntry );
	}
	for ( const char *pszName : itemClassnames )
	{
		Item itemEntry;
		itemEntry.classname = pszName;
		itemIds_[pszName] = static_cast<int>( items_.size() );
		items_.push_back( itemEntry );
	}
	items_[22].flags |= Healthkit;
	items_[23].flags |= Battery;
	items_[24].flags |= LongJump;
	items_[25].flags |= Suit;
	// ID 29 deliberately has neither a name nor an entry in the name map.
	items_.emplace_back();
}

//-----------------------------------------------------------------------------
// Purpose: Registers or replaces a custom weapon while preserving its assigned ID.
//-----------------------------------------------------------------------------
bool PickupsSchemaRegistry::BindWeapon( Weapon weaponEntry, bool bReplace )
{
	if ( state_ != RegistryState::Open )
	{
		return Reject( "registry is closed" );
	}
	if ( !ValidName( weaponEntry.classname ) || ( weaponEntry.flags & ~127 ) || weaponEntry.ironSightsType < 0 )
	{
		return Reject( "invalid weapon declaration" );
	}
	int iWeaponID = WeaponId( weaponEntry.classname );
	if ( ItemId( weaponEntry.classname ) != -1 )
	{
		return Reject( "classname already belongs to the item table" );
	}
	if ( bReplace )
	{
		if ( iWeaponID < kFirstWeapon )
		{
			return Reject( "override requires an existing custom weapon" );
		}
		weapons_[iWeaponID] = std::move( weaponEntry );
	}
	else
	{
		if ( iWeaponID != -1 )
		{
			return Reject( "duplicate weapon classname" );
		}
		if ( weapons_.size() >= kFirstWeapon + kMaxCustomWeapons )
		{
			return Reject( "custom weapon history capacity exceeded" );
		}
		weaponIds_[weaponEntry.classname] = static_cast<int>( weapons_.size() );
		weapons_.push_back( std::move( weaponEntry ) );
	}
	error_.clear();
	return true;
}

//-----------------------------------------------------------------------------
// Purpose: Registers pickups in one item namespace and validates optional weapon-ammo declarations.
//-----------------------------------------------------------------------------
bool PickupsSchemaRegistry::BindItem( Item itemEntry, bool bReplace )
{
	if ( state_ != RegistryState::Open )
	{
		return Reject( "registry is closed" );
	}
	if ( !ValidName( itemEntry.classname ) || ( itemEntry.flags & ~31 ) )
	{
		return Reject( "invalid item declaration" );
	}
	if ( itemEntry.kind == ItemKind::AmmoPickup &&
	     ( !ValidName( itemEntry.ammoName ) || !ValidName( itemEntry.ammoCountConvarName ) ) )
	{
		return Reject( "pickup requires ammo and an ammo-count ConVar" );
	}
	if ( itemEntry.kind == ItemKind::WeaponPickup &&
	     ( ( !itemEntry.ammoName.empty() && !ValidName( itemEntry.ammoName ) ) ||
	       ( !itemEntry.ammoCountConvarName.empty() && !ValidName( itemEntry.ammoCountConvarName ) ) ) )
	{
		return Reject( "invalid optional weapon-pickup ammo declaration" );
	}
	if ( itemEntry.kind == ItemKind::WeaponPickup && !ValidName( itemEntry.weaponName ) )
	{
		return Reject( "pickup requires a weapon name" );
	}
	int iItemID = ItemId( itemEntry.classname );
	if ( WeaponId( itemEntry.classname ) != -1 )
	{
		return Reject( "classname already belongs to the weapon table" );
	}
	if ( bReplace )
	{
		if ( iItemID < kFirstItem )
		{
			return Reject( "override requires an existing custom item" );
		}
		items_[iItemID] = std::move( itemEntry );
	}
	else
	{
		if ( iItemID != -1 )
		{
			return Reject( "duplicate item classname (all item kinds share one namespace)" );
		}
		itemIds_[itemEntry.classname] = static_cast<int>( items_.size() );
		items_.push_back( std::move( itemEntry ) );
	}
	error_.clear();
	return true;
}

//-----------------------------------------------------------------------------
// Purpose: Registers custom ammo without exceeding the retail player's carry-slot capacity.
//-----------------------------------------------------------------------------
bool PickupsSchemaRegistry::BindAmmo( Ammo ammoEntry, bool bReplace )
{
	if ( state_ != RegistryState::Open )
	{
		return Reject( "registry is closed" );
	}
	if ( !ValidName( ammoEntry.name ) || !ValidName( ammoEntry.playerDamageConvarName ) ||
	     !ValidName( ammoEntry.npcDamageConvarName ) || !ValidName( ammoEntry.maxCarryConvarName ) ||
	     !std::isfinite( ammoEntry.physicsForceImpulse ) || ammoEntry.physicsForceImpulse < 0 ||
	     ammoEntry.minSplashSize < 0 || ammoEntry.maxSplashSize < ammoEntry.minSplashSize )
	{
		return Reject( "invalid ammo declaration" );
	}
	int iAmmoID = AmmoId( ammoEntry.name );
	if ( bReplace )
	{
		if ( iAmmoID < kFirstAmmo )
		{
			return Reject( "override requires an existing custom ammo type" );
		}
		ammo_[iAmmoID] = std::move( ammoEntry );
	}
	else
	{
		if ( iAmmoID != -1 )
		{
			return Reject( "duplicate ammo name" );
		}
		// Retail player ammo arrays have 32 slots. Do not create an ID that would corrupt them.
		if ( ammo_.size() >= kMaxAmmo )
		{
			return Reject( "Black Mesa has 32 ammo carry slots" );
		}
		ammoIds_[ammoEntry.name] = static_cast<int>( ammo_.size() );
		ammo_.push_back( std::move( ammoEntry ) );
	}
	error_.clear();
	return true;
}

//-----------------------------------------------------------------------------
// Purpose: Resolves references in a copy and publishes entries only after every validation succeeds.
//-----------------------------------------------------------------------------
bool PickupsSchemaRegistry::Finalize( const std::function<ConVar *( const std::string & )> &resolveConVar )
{
	if ( state_ != RegistryState::Open )
	{
		return Reject( "registry is closed" );
	}
	// Resolve in private storage so one invalid reference cannot publish partial IDs.
	std::vector<Item> resolvedItems = items_;
	for ( size_t nEntryIndex = kFirstItem; nEntryIndex < resolvedItems.size(); ++nEntryIndex )
	{
		Item &itemEntry = resolvedItems[nEntryIndex];
		if ( itemEntry.kind == ItemKind::Item )
		{
			continue;
		}
		itemEntry.weaponId = itemEntry.kind == ItemKind::WeaponPickup ? WeaponId( itemEntry.weaponName ) : -1;
		itemEntry.ammoId = -1;
		itemEntry.ammoCountConvar = nullptr;
		if ( itemEntry.kind == ItemKind::WeaponPickup )
		{
			if ( itemEntry.weaponId < 0 )
			{
				state_ = RegistryState::Failed;
				return Reject( "unresolved weapon in " + itemEntry.classname );
			}
			// An incomplete ammo pair means a weapon-only pickup. Do not resolve
			// the remaining name: melee weapons have no alternate ammo reward.
			if ( itemEntry.ammoName.empty() || itemEntry.ammoCountConvarName.empty() )
			{
				continue;
			}
		}
		itemEntry.ammoId = AmmoId( itemEntry.ammoName );
		itemEntry.ammoCountConvar = resolveConVar( itemEntry.ammoCountConvarName );
		if ( itemEntry.ammoId < 0 || !itemEntry.ammoCountConvar )
		{
			state_ = RegistryState::Failed;
			return Reject( "unresolved weapon/ammo/ConVar in " + itemEntry.classname );
		}
	}
	for ( size_t nEntryIndex = kFirstAmmo; nEntryIndex < ammo_.size(); ++nEntryIndex )
	{
		const Ammo &ammoEntry = ammo_[nEntryIndex];
		for ( const std::string *pConVarName :
		      { &ammoEntry.playerDamageConvarName, &ammoEntry.npcDamageConvarName, &ammoEntry.maxCarryConvarName } )
		{
			if ( !resolveConVar( *pConVarName ) )
			{
				state_ = RegistryState::Failed;
				return Reject( "missing ammo ConVar " + *pConVarName );
			}
		}
	}
	// Commit only after pickup references and every custom ammo ConVar were validated.
	items_ = std::move( resolvedItems );
	state_ = RegistryState::Finalized;
	error_.clear();
	return true;
}

//-----------------------------------------------------------------------------
// Purpose: Returns an immutable weapon entry when the ID is in range.
//-----------------------------------------------------------------------------
const Weapon *PickupsSchemaRegistry::GetWeapon( int iEntryID ) const
{
	return At( weapons_, iEntryID );
}

//-----------------------------------------------------------------------------
// Purpose: Returns an immutable item entry, excluding the reserved retail slot.
//-----------------------------------------------------------------------------
const Item *PickupsSchemaRegistry::GetItem( int iEntryID ) const
{
	return iEntryID == 29 ? nullptr : At( items_, iEntryID );
}

//-----------------------------------------------------------------------------
// Purpose: Returns an immutable ammo entry when the ID is in range.
//-----------------------------------------------------------------------------
const Ammo *PickupsSchemaRegistry::GetAmmo( int iEntryID ) const
{
	return At( ammo_, iEntryID );
}

//-----------------------------------------------------------------------------
// Purpose: Resolves a weapon classname without creating a new registry entry.
//-----------------------------------------------------------------------------
int PickupsSchemaRegistry::WeaponId( const std::string &name ) const
{
	return Find( weaponIds_, name );
}

//-----------------------------------------------------------------------------
// Purpose: Resolves a pickup classname in the shared item namespace.
//-----------------------------------------------------------------------------
int PickupsSchemaRegistry::ItemId( const std::string &name ) const
{
	return Find( itemIds_, name );
}

//-----------------------------------------------------------------------------
// Purpose: Resolves an ammo name without changing its registered ID.
//-----------------------------------------------------------------------------
int PickupsSchemaRegistry::AmmoId( const std::string &name ) const
{
	return Find( ammoIds_, name );
}

//-----------------------------------------------------------------------------
// Purpose: Checks a weapon capability only when its schema entry exists.
//-----------------------------------------------------------------------------
bool PickupsSchemaRegistry::HasWeaponFlag( int iWeaponID, int nFlag ) const
{
	const Weapon *pWeaponEntry = GetWeapon( iWeaponID );
	return pWeaponEntry && ( pWeaponEntry->flags & nFlag ) != 0;
}
} // namespace ps
