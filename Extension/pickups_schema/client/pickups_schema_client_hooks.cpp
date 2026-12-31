#include "extension.h"
#include <stdexcept>
SH_DECL_MANUALHOOK0( PSClientWeaponID, 0, 0, 0, int );
SH_DECL_MANUALHOOK0_void( PSClientPostFrame, 0, 0, 0 );
namespace ps
{
struct ClientRecord
{
	int ref = -1;
	int weapon = -1;
	int item = -1;
	int ammo = -1;
	std::vector<int> hooks;
};
typedef std::unordered_map<void *, ClientRecord> ClientEntityMap;
static ClientEntityMap s_ClientEntities;
static std::unordered_set<void *> s_ExcludedEntities;
static std::vector<std::unique_ptr<ForcedScope>> s_PostFrameScopes;

//-----------------------------------------------------------------------------
// Purpose: Gets client binding state validated before installing the current hook.
//-----------------------------------------------------------------------------
static ClientRecord &Record()
{
	return s_ClientEntities.at( META_IFACEPTR( void ) );
}

//-----------------------------------------------------------------------------
// Purpose: Returns the sidecar-aware client weapon ID with any one-shot override.
//-----------------------------------------------------------------------------
static int WeaponID()
{
	ClientRecord &entityRecord = Record();
	RETURN_META_VALUE( MRES_SUPERCEDE, Consume( g_iForcedWeaponID, ClientGet( entityRecord.ref, "m_iWeaponID" ) ) );
}

//-----------------------------------------------------------------------------
// Purpose: Scopes crossbow compatibility around the original client ItemPostFrame.
//-----------------------------------------------------------------------------
static void PreFrame()
{
	s_PostFrameScopes.emplace_back( new ForcedScope(
	    g_PickupsSchema.HasWeaponFlag( ClientGet( Record().ref, "m_iWeaponID" ), Crossbow ) ? 1 : -1 ) );
	RETURN_META( MRES_IGNORED );
}

//-----------------------------------------------------------------------------
// Purpose: Restores the compatibility scope paired with the client pre-hook.
//-----------------------------------------------------------------------------
static void PostFrame()
{
	s_PostFrameScopes.pop_back();
	RETURN_META( MRES_IGNORED );
}

//-----------------------------------------------------------------------------
// Purpose: Configures only the virtual slots present in the retail client.
//-----------------------------------------------------------------------------
bool PrepareClientHooks()
{
	SH_MANUALHOOK_RECONFIGURE( PSClientWeaponID, Offset( "CBaseCombatWeapon::GetWeaponID_Client" ), 0, 0 );
	SH_MANUALHOOK_RECONFIGURE( PSClientPostFrame, Offset( "CBlackMesaBaseWeaponIronSights::ItemPostFrame_Client" ), 0,
	                           0 );
	return true;
}

//-----------------------------------------------------------------------------
// Purpose: Validates named client fields and installs hooks appropriate to the custom weapon.
//-----------------------------------------------------------------------------
void BindClientEntity( void *pClientEntity, int iEntityRef, const char *pszClassname )
{
	if ( !pClientEntity || !pszClassname || s_ClientEntities.count( pClientEntity ) ||
	     s_ExcludedEntities.count( pClientEntity ) )
	{
		return;
	}
	std::string className = pszClassname;
	ClientRecord pendingRecord;
	pendingRecord.ref = iEntityRef;
	int iWeaponID = g_PickupsSchema.WeaponId( className );
	int iItemID = g_PickupsSchema.ItemId( className );
	if ( iWeaponID < kFirstWeapon && iItemID < kFirstItem )
	{
		return;
	}
	std::vector<const char *> required;
	bool bHasAmmoField = false;
	if ( iWeaponID >= kFirstWeapon )
	{
		pendingRecord.weapon = iWeaponID;
		required.push_back( "m_iWeaponID" );
	}
	if ( iItemID >= kFirstItem )
	{
		const Item *pItemEntry = g_PickupsSchema.GetItem( iItemID );
		pendingRecord.item = iItemID;
		pendingRecord.weapon = pItemEntry->weaponId;
		pendingRecord.ammo = pItemEntry->ammoId;
		required.push_back( "m_iItemID" );
		if ( pItemEntry->kind == ItemKind::WeaponPickup )
		{
			required.push_back( "m_iWeaponID" );
		}
		if ( pItemEntry->kind != ItemKind::Item )
		{
			required.push_back( "m_iAmmoID" );
			bHasAmmoField = true;
		}
	}
	for ( const char *pszFieldName : required )
	{
		if ( !ClientHas( iEntityRef, pszFieldName ) )
		{
			s_ExcludedEntities.insert( pClientEntity );
			LogOnce( "client:" + className + pszFieldName,
			         "Can't add bind this classname " + className + " to client table, missing field " + pszFieldName );
			return;
		}
	}
	// CBaseNPC RecvProps may live in sidecars. Named access is mandatory; a raw
	// offset from an ordinary RecvTable cannot address those properties.
	if ( pendingRecord.weapon >= 0 )
	{
		ClientSet( iEntityRef, "m_iWeaponID", pendingRecord.weapon );
	}
	if ( pendingRecord.item >= 0 )
	{
		ClientSet( iEntityRef, "m_iItemID", pendingRecord.item );
	}
	if ( bHasAmmoField )
	{
		ClientSet( iEntityRef, "m_iAmmoID", pendingRecord.ammo );
	}
	ClientRecord &entityRecord = s_ClientEntities.emplace( pClientEntity, std::move( pendingRecord ) ).first->second;
	if ( iWeaponID >= kFirstWeapon )
	{
		entityRecord.hooks.push_back(
		    SH_ADD_MANUALHOOK( PSClientWeaponID, pClientEntity, SH_STATIC( WeaponID ), false ) );
		if ( g_PickupsSchema.HasWeaponFlag( iWeaponID, Crossbow ) )
		{
			entityRecord.hooks.push_back(
			    SH_ADD_MANUALHOOK( PSClientPostFrame, pClientEntity, SH_STATIC( PreFrame ), false ) );
			entityRecord.hooks.push_back(
			    SH_ADD_MANUALHOOK( PSClientPostFrame, pClientEntity, SH_STATIC( PostFrame ), true ) );
		}
	}
	// Retail client has C_BasePickup (no CWeaponPickup/CAmmoPickup virtual ID
	// getters). Pickup events already carry server IDs, so server slots must
	// never be applied to its unrelated client vtable.
	for ( int iHookID : entityRecord.hooks )
	{
		if ( !iHookID )
		{
			UnbindClientEntity( pClientEntity );
			Fail( "Mandatory client instance hook failed for " + className );
			break;
		}
	}
}

//-----------------------------------------------------------------------------
// Purpose: Removes client hooks before releasing the associated binding state.
//-----------------------------------------------------------------------------
void UnbindClientEntity( void *pClientEntity )
{
	s_ExcludedEntities.erase( pClientEntity );
	ClientEntityMap::iterator entityIterator = s_ClientEntities.find( pClientEntity );
	if ( entityIterator == s_ClientEntities.end() )
	{
		return;
	}
	for ( int iHookID : entityIterator->second.hooks )
	{
		if ( iHookID )
		{
			SH_REMOVE_HOOK_ID( iHookID );
		}
	}
	s_ClientEntities.erase( entityIterator );
}

//-----------------------------------------------------------------------------
// Purpose: Removes all client bindings and resets unsupported-entity tracking.
//-----------------------------------------------------------------------------
void ClearClientEntities()
{
	while ( !s_ClientEntities.empty() )
	{
		UnbindClientEntity( s_ClientEntities.begin()->first );
	}
	s_ExcludedEntities.clear();
}

//-----------------------------------------------------------------------------
// Purpose: Reads the weapon ID of a live bound client weapon, excluding pickup items.
//-----------------------------------------------------------------------------
int ClientWeaponId( int iEntityRef )
{
	void *pClientEntity = g_Client->ResolveClientEntityRef( iEntityRef );
	ClientEntityMap::iterator entityIterator = s_ClientEntities.find( pClientEntity );
	if ( entityIterator == s_ClientEntities.end() || entityIterator->second.item >= 0 )
	{
		return -1;
	}
	return ClientGet( iEntityRef, "m_iWeaponID" ); // Field was validated once on creation.
}
} // namespace ps
