#include "pickups_schema_server.h"
#include <stdexcept>
#include <cstring>

SH_DECL_MANUALHOOK0( PSWeaponID, 0, 0, 0, int );
SH_DECL_MANUALHOOK0( PSItemID, 0, 0, 0, int );
SH_DECL_MANUALHOOK0( PSPickupWeaponID, 0, 0, 0, int );
SH_DECL_MANUALHOOK0( PSWeaponAmmoID, 0, 0, 0, int );
SH_DECL_MANUALHOOK0( PSWeaponAmmoCount, 0, 0, 0, int );
SH_DECL_MANUALHOOK0( PSAmmoID, 0, 0, 0, int );
SH_DECL_MANUALHOOK0( PSAmmoCount, 0, 0, 0, int );
SH_DECL_MANUALHOOK0( PSCanPlay, 0, 0, 0, bool );
SH_DECL_MANUALHOOK0( PSDeploy, 0, 0, 0, bool );
SH_DECL_MANUALHOOK1( PSBump, 0, 0, 0, bool, CBaseEntity * );
SH_DECL_MANUALHOOK1( PSTranslate, 0, 0, 0, int, int );
SH_DECL_MANUALHOOK2_void( PSAnimEvent, 0, 0, 0, void *, CBaseEntity * );
SH_DECL_MANUALHOOK0_void( PSPostFrame, 0, 0, 0 );
namespace ps
{
ServerEntityMap g_ServerEntities;
static std::unordered_set<CBaseEntity *> s_ExcludedEntities;

//-----------------------------------------------------------------------------
// Purpose: Gets the entity for the current SourceHook invocation.
//-----------------------------------------------------------------------------
static CBaseEntity *Self()
{
	return META_IFACEPTR( CBaseEntity );
}

//-----------------------------------------------------------------------------
// Purpose: Gets binding state validated before the current instance hook was installed.
//-----------------------------------------------------------------------------
static ServerEntity &Record()
{
	return g_ServerEntities.at( Self() );
}

//-----------------------------------------------------------------------------
// Purpose: Reads a custom weapon ID only from an entity with a validated binding.
//-----------------------------------------------------------------------------
int ServerWeaponId( CBaseEntity *pWeaponEntity )
{
	ServerEntityMap::iterator weaponIterator = g_ServerEntities.find( pWeaponEntity );
	if ( weaponIterator == g_ServerEntities.end() || weaponIterator->second.weaponField < 0 )
	{
		return -1;
	}
	return *reinterpret_cast<int *>( reinterpret_cast<char *>( pWeaponEntity ) + weaponIterator->second.weaponField );
}

//-----------------------------------------------------------------------------
// Purpose: Returns the stored weapon ID or consumes the active compatibility override.
//-----------------------------------------------------------------------------
static int WeaponID()
{
	ServerEntity &entityRecord = Record();
	int iWeaponID = *reinterpret_cast<int *>( reinterpret_cast<char *>( Self() ) + entityRecord.weaponField );
	RETURN_META_VALUE( MRES_SUPERCEDE, Consume( g_iForcedWeaponID, iWeaponID ) );
}

//-----------------------------------------------------------------------------
// Purpose: Returns the stored item ID or consumes the active compatibility override.
//-----------------------------------------------------------------------------
static int ItemID()
{
	ServerEntity &entityRecord = Record();
	int iItemID = *reinterpret_cast<int *>( reinterpret_cast<char *>( Self() ) + entityRecord.itemField );
	RETURN_META_VALUE( MRES_SUPERCEDE, Consume( g_iForcedItemID, iItemID ) );
}

//-----------------------------------------------------------------------------
// Purpose: Returns the stored ammo ID or consumes the active compatibility override.
//-----------------------------------------------------------------------------
static int AmmoID()
{
	ServerEntity &entityRecord = Record();
	int iAmmoID = *reinterpret_cast<int *>( reinterpret_cast<char *>( Self() ) + entityRecord.ammoField );
	RETURN_META_VALUE( MRES_SUPERCEDE, Consume( g_iForcedAmmoID, iAmmoID ) );
}

//-----------------------------------------------------------------------------
// Purpose: Reads the cached ammo-count ConVar, returning zero for weapon-only pickups.
//-----------------------------------------------------------------------------
static int AmmoCount()
{
	ConVar *pAmmoCountConVar = Record().pickup->ammoCountConvar;
	RETURN_META_VALUE( MRES_SUPERCEDE, pAmmoCountConVar ? pAmmoCountConVar->GetInt() : 0 );
}

//-----------------------------------------------------------------------------
// Purpose: Adds only custom history; the original BumpWeapon always retains its decision.
//-----------------------------------------------------------------------------
static bool Bump( CBaseEntity *pWeaponEntity )
{
	BumpHistory( Self(), pWeaponEntity );
	// Intentionally the ONLY meta result on every path, including vanilla.
	RETURN_META_VALUE( MRES_IGNORED, false );
}

//-----------------------------------------------------------------------------
// Purpose: Suppresses repeated custom pickup animations while preserving forced-deploy priority.
//-----------------------------------------------------------------------------
static bool CanPlay()
{
	CBaseEntity *pWeaponEntity = Self();
	int iWeaponID = ServerWeaponId( pWeaponEntity );
	if ( iWeaponID < kFirstWeapon )
	{
		RETURN_META_VALUE( MRES_IGNORED, false );
	}
	CBaseEntity *pOwnerEntity = ReadHandle( pWeaponEntity, "m_hOwner" );
	ServerEntityMap::iterator ownerIterator = g_ServerEntities.find( pOwnerEntity );
	if ( ownerIterator == g_ServerEntities.end() || !ownerIterator->second.player )
	{
		RETURN_META_VALUE( MRES_IGNORED, false );
	}
	// Original handles forced-deploy, first-draw, multiplayer, cheats and hivehand.
	// Its >15 path already avoids indexing the vanilla history array.
	int iForcedDeployID = pOwnerEntity ? *reinterpret_cast<int *>( reinterpret_cast<char *>( pOwnerEntity ) +
	                                                               Offset( "CBlackMesaPlayer::ForcedWeaponDeployID" ) )
	                                   : -1;
	if ( History( pOwnerEntity, iWeaponID ) && iForcedDeployID != iWeaponID )
	{
		RETURN_META_VALUE( MRES_SUPERCEDE, false );
	}
	RETURN_META_VALUE( MRES_IGNORED, false );
}
struct DeployFrame
{
	int owner = -1;
	int id = -1;
	bool play = false;
};
// Nested deployments must restore the frame belonging to their own pre/post pair.
static std::vector<DeployFrame> s_DeploymentFrames;

//-----------------------------------------------------------------------------
// Purpose: Saves the owner identity and original animation decision for the post hook.
//-----------------------------------------------------------------------------
static bool DeployPre()
{
	CBaseEntity *pWeaponEntity = Self();
	DeployFrame deploymentFrame;
	deploymentFrame.id = ServerWeaponId( pWeaponEntity );
	CBaseEntity *pOwnerEntity = ReadHandle( pWeaponEntity, "m_hOwner" );
	if ( pOwnerEntity )
	{
		deploymentFrame.owner = g_Server->EntityToRef( pOwnerEntity );
	}
	if ( deploymentFrame.id >= kFirstWeapon && pOwnerEntity )
	{
		deploymentFrame.play = Virtual<bool>( pWeaponEntity, Offset( "CBlackMesaBaseWeapon::CanPlayPickupAnimation" ) );
	}
	s_DeploymentFrames.push_back( deploymentFrame );
	RETURN_META_VALUE( MRES_IGNORED, false );
}

//-----------------------------------------------------------------------------
// Purpose: Marks pickup history only when the matching deployment requested an animation.
//-----------------------------------------------------------------------------
static bool DeployPost()
{
	if ( !s_DeploymentFrames.empty() )
	{
		DeployFrame deploymentFrame = s_DeploymentFrames.back();
		s_DeploymentFrames.pop_back();
		if ( deploymentFrame.play )
		{
			SetHistory( g_Server->ResolveEntityRef( deploymentFrame.owner ), deploymentFrame.id );
		}
	}
	RETURN_META_VALUE( MRES_IGNORED, false );
}
static std::vector<std::unique_ptr<ForcedScope>> s_AnimationScopes, s_PostFrameScopes, s_NPCScopes;

//-----------------------------------------------------------------------------
// Purpose: Scopes the reload-point compatibility ID around the original animation event.
//-----------------------------------------------------------------------------
static void AnimPre( void *, CBaseEntity * )
{
	int iWeaponID = ServerWeaponId( Self() );
	s_AnimationScopes.emplace_back(
	    new ForcedScope( g_PickupsSchema.HasWeaponFlag( iWeaponID, ReloadPoint ) ? 4 : -1 ) );
	RETURN_META( MRES_IGNORED );
}

//-----------------------------------------------------------------------------
// Purpose: Restores the compatibility state saved by the matching animation pre-hook.
//-----------------------------------------------------------------------------
static void AnimPost( void *, CBaseEntity * )
{
	s_AnimationScopes.pop_back();
	RETURN_META( MRES_IGNORED );
}

//-----------------------------------------------------------------------------
// Purpose: Scopes the crossbow compatibility ID around the original ItemPostFrame.
//-----------------------------------------------------------------------------
static void PostPre()
{
	int iWeaponID = ServerWeaponId( Self() );
	s_PostFrameScopes.emplace_back( new ForcedScope( g_PickupsSchema.HasWeaponFlag( iWeaponID, Crossbow ) ? 1 : -1 ) );
	RETURN_META( MRES_IGNORED );
}

//-----------------------------------------------------------------------------
// Purpose: Restores the compatibility state saved by the matching ItemPostFrame pre-hook.
//-----------------------------------------------------------------------------
static void PostPost()
{
	s_PostFrameScopes.pop_back();
	RETURN_META( MRES_IGNORED );
}

//-----------------------------------------------------------------------------
// Purpose: Scopes NPC activity translation to the active weapon's Glock compatibility flag.
//-----------------------------------------------------------------------------
static int TranslatePre( int )
{
	CBaseEntity *pActiveWeaponEntity = ReadHandle( Self(), "m_hActiveWeapon" );
	int iWeaponID = ServerWeaponId( pActiveWeaponEntity );
	s_NPCScopes.emplace_back( new ForcedScope( g_PickupsSchema.HasWeaponFlag( iWeaponID, Glock ) ? 4 : -1 ) );
	RETURN_META_VALUE( MRES_IGNORED, 0 );
}

//-----------------------------------------------------------------------------
// Purpose: Restores the NPC compatibility state after activity translation.
//-----------------------------------------------------------------------------
static int TranslatePost( int )
{
	s_NPCScopes.pop_back();
	RETURN_META_VALUE( MRES_IGNORED, 0 );
}

//-----------------------------------------------------------------------------
// Purpose: Configures server virtual slots before installing any entity instance hooks.
//-----------------------------------------------------------------------------
bool PrepareServerHooks()
{
#define CONFIG( name, key ) SH_MANUALHOOK_RECONFIGURE( name, Offset( key ), 0, 0 )
	CONFIG( PSWeaponID, "CBaseCombatWeapon::GetWeaponID" );
	CONFIG( PSItemID, "CBasePickup::GetItemID" );
	CONFIG( PSPickupWeaponID, "CWeaponPickup::GetWeaponID" );
	CONFIG( PSWeaponAmmoID, "CWeaponPickup::GetAmmoID" );
	CONFIG( PSWeaponAmmoCount, "CWeaponPickup::GetAmmoCount" );
	CONFIG( PSAmmoID, "CAmmoPickup::GetAmmoID" );
	CONFIG( PSAmmoCount, "CAmmoPickup::GetAmmoCount" );
	CONFIG( PSCanPlay, "CBlackMesaBaseWeapon::CanPlayPickupAnimation" );
	CONFIG( PSDeploy, "CBlackMesaBaseWeapon::Deploy" );
	CONFIG( PSBump, "CBlackMesaPlayer::BumpWeapon" );
	CONFIG( PSTranslate, "CNPC_Human_Security::NPC_TranslateActivity" );
	CONFIG( PSAnimEvent, "CBlackMesaBaseWeapon::Operator_HandleAnimEvent" );
	CONFIG( PSPostFrame, "CBlackMesaBaseWeaponIronSights::ItemPostFrame" );
#undef CONFIG
	Offset( "CBlackMesaPlayer::ForcedWeaponDeployID" );
	return InitBumpSupport();
}

//-----------------------------------------------------------------------------
// Purpose: Validates a required integer field once and excludes unsupported entities.
//-----------------------------------------------------------------------------
static bool Required( CBaseEntity *pBaseEntity, const std::string &className, const char *pszTableName,
                      const char *pszFieldName, int &nFieldOffset )
{
	int nFieldSize = 0;
	nFieldOffset = FieldOffset( pBaseEntity, pszFieldName, nullptr, &nFieldSize );
	if ( nFieldOffset >= 0 && nFieldSize == 4 )
	{
		return true;
	}
	s_ExcludedEntities.insert( pBaseEntity );
	LogOnce( className + pszFieldName, "Can't add bind this classname " + className + " to " + pszTableName +
	                                       " table, missing field " + pszFieldName );
	return false;
}

//-----------------------------------------------------------------------------
// Purpose: Writes an ID only when binding supplied a valid field offset.
//-----------------------------------------------------------------------------
static void WriteEntityID( CBaseEntity *pBaseEntity, int nFieldOffset, int iSchemaID )
{
	if ( nFieldOffset >= 0 )
	{
		*reinterpret_cast<int *>( reinterpret_cast<char *>( pBaseEntity ) + nFieldOffset ) = iSchemaID;
	}
}

//-----------------------------------------------------------------------------
// Purpose: Validates the completed entity, publishes its IDs and installs matching instance hooks.
//-----------------------------------------------------------------------------
void BindServerEntity( CBaseEntity *pBaseEntity )
{
	ForgetPendingServerEntity( pBaseEntity );
	if ( !pBaseEntity || g_ServerEntities.count( pBaseEntity ) || s_ExcludedEntities.count( pBaseEntity ) )
	{
		return;
	}
	std::string className = Classname( pBaseEntity );
	int iWeaponID = g_PickupsSchema.WeaponId( className );
	int iItemID = g_PickupsSchema.ItemId( className );
	ServerEntity pendingRecord;
	pendingRecord.player = ( className == "player" || className == "bms_bot" );
	bool bSecurityNPC = className == "npc_human_security";
	if ( !pendingRecord.player && !bSecurityNPC && iWeaponID < kFirstWeapon && iItemID < kFirstItem )
	{
		return;
	}
	if ( iWeaponID >= kFirstWeapon )
	{
		if ( !Required( pBaseEntity, className, "weapon", "m_iWeaponID", pendingRecord.weaponField ) )
		{
			return;
		}
		pendingRecord.weapon = iWeaponID;
		// These stock fields are used by the custom-history compatibility path.
		if ( FieldOffset( pBaseEntity, "m_hOwner" ) < 0 || FieldOffset( pBaseEntity, "m_spawnflags" ) < 0 )
		{
			s_ExcludedEntities.insert( pBaseEntity );
			LogOnce( className + ":stock", "Missing stock weapon owner/spawnflags in " + className );
			return;
		}
	}
	if ( iItemID >= kFirstItem )
	{
		if ( !Required( pBaseEntity, className, "item", "m_iItemID", pendingRecord.itemField ) )
		{
			return;
		}
		pendingRecord.item = iItemID;
		pendingRecord.pickup = g_PickupsSchema.GetItem( iItemID );
		if ( pendingRecord.pickup->kind == ItemKind::WeaponPickup )
		{
			if ( !Required( pBaseEntity, className, "item", "m_iWeaponID", pendingRecord.weaponField ) )
			{
				return;
			}
			pendingRecord.weapon = pendingRecord.pickup->weaponId;
		}
		if ( pendingRecord.pickup->kind != ItemKind::Item )
		{
			if ( !Required( pBaseEntity, className, "item", "m_iAmmoID", pendingRecord.ammoField ) )
			{
				return;
			}
			pendingRecord.ammo = pendingRecord.pickup->ammoId;
		}
	}
	if ( pendingRecord.player )
	{
		int nFieldSize = 0;
		pendingRecord.history =
		    FieldOffset( pBaseEntity, "m_bPickupSchemaWeaponPickedUp", &pendingRecord.historySize, &nFieldSize );
		if ( pendingRecord.history < 0 || nFieldSize != 1 || pendingRecord.historySize < kMaxCustomWeapons ||
		     FieldOffset( pBaseEntity, "m_bPreventWeaponPickup" ) < 0 ||
		     FieldOffset( pBaseEntity, "m_hMyWeapons" ) < 0 )
		{
			s_ExcludedEntities.insert( pBaseEntity );
			LogOnce( className + ":history",
			         "Missing player history/stock fields; load pickups_schema.smx before the first map" );
			return;
		}
	}
	// Publish the completed binding before any installed getter can access its record.
	std::pair<ServerEntityMap::iterator, bool> insertionResult =
	    g_ServerEntities.emplace( pBaseEntity, std::move( pendingRecord ) );
	ServerEntity &entityRecord = insertionResult.first->second;
	WriteEntityID( pBaseEntity, entityRecord.weaponField, entityRecord.weapon );
	WriteEntityID( pBaseEntity, entityRecord.itemField, entityRecord.item );
	WriteEntityID( pBaseEntity, entityRecord.ammoField, entityRecord.ammo );
	// Creation precedes the first network baseline; no runtime ID rewrites are needed.
#define HOOK( className, fn, post )                                                                                    \
	entityRecord.hooks.push_back( SH_ADD_MANUALHOOK( className, pBaseEntity, SH_STATIC( fn ), post ) )
	if ( iWeaponID >= kFirstWeapon )
	{
		HOOK( PSWeaponID, WeaponID, false );
		HOOK( PSCanPlay, CanPlay, false );
		HOOK( PSDeploy, DeployPre, false );
		HOOK( PSDeploy, DeployPost, true );
		if ( g_PickupsSchema.HasWeaponFlag( iWeaponID, ReloadPoint ) )
		{
			HOOK( PSAnimEvent, AnimPre, false );
			HOOK( PSAnimEvent, AnimPost, true );
		}
		if ( g_PickupsSchema.HasWeaponFlag( iWeaponID, Crossbow ) )
		{
			HOOK( PSPostFrame, PostPre, false );
			HOOK( PSPostFrame, PostPost, true );
		}
	}
	if ( iItemID >= kFirstItem )
	{
		HOOK( PSItemID, ItemID, false );
		if ( entityRecord.pickup->kind == ItemKind::WeaponPickup )
		{
			HOOK( PSPickupWeaponID, WeaponID, false );
			HOOK( PSWeaponAmmoID, AmmoID, false );
			HOOK( PSWeaponAmmoCount, AmmoCount, false );
		}
		else if ( entityRecord.pickup->kind == ItemKind::AmmoPickup )
		{
			HOOK( PSAmmoID, AmmoID, false );
			HOOK( PSAmmoCount, AmmoCount, false );
		}
	}
	if ( entityRecord.player )
	{
		HOOK( PSBump, Bump, false );
	}
	if ( bSecurityNPC )
	{
		HOOK( PSTranslate, TranslatePre, false );
		HOOK( PSTranslate, TranslatePost, true );
	}
#undef HOOK
	for ( int iHookID : entityRecord.hooks )
	{
		if ( !iHookID )
		{
			UnbindServerEntity( pBaseEntity );
			Fail( "Mandatory instance hook failed for " + className );
			break;
		}
	}
}

//-----------------------------------------------------------------------------
// Purpose: Cancels deferred binding and removes hooks before discarding entity state.
//-----------------------------------------------------------------------------
void UnbindServerEntity( CBaseEntity *pBaseEntity )
{
	ForgetPendingServerEntity( pBaseEntity );
	s_ExcludedEntities.erase( pBaseEntity );
	ServerEntityMap::iterator entityIterator = g_ServerEntities.find( pBaseEntity );
	if ( entityIterator == g_ServerEntities.end() )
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
	g_ServerEntities.erase( entityIterator );
}

//-----------------------------------------------------------------------------
// Purpose: Removes every server binding and resets the excluded-entity set.
//-----------------------------------------------------------------------------
void ClearServerEntities()
{
	while ( !g_ServerEntities.empty() )
	{
		UnbindServerEntity( g_ServerEntities.begin()->first );
	}
	s_ExcludedEntities.clear();
}

//-----------------------------------------------------------------------------
// Purpose: Appends flagged custom weapons after the original GiveAllItems completes.
//-----------------------------------------------------------------------------
DETOUR_DECL_MEMBER0( GiveAll, void )
{
	DETOUR_MEMBER_CALL( GiveAll )();
	CBaseEntity *pPlayerEntity = reinterpret_cast<CBaseEntity *>( this );
	edict_t *pPlayerEdict = g_GameEnts->BaseEntityToEdict( pPlayerEntity );
	if ( !pPlayerEdict )
	{
		return;
	}
	const char *pszLastWeaponClassname = nullptr;
	for ( size_t nWeaponIndex = kFirstWeapon; nWeaponIndex < g_PickupsSchema.Weapons().size(); ++nWeaponIndex )
	{
		const Weapon &weaponEntry = g_PickupsSchema.Weapons()[nWeaponIndex];
		if ( !( weaponEntry.flags & ImpulseGive ) )
		{
			continue;
		}
		g_Engine->ClientCommand( pPlayerEdict, "give %s; use %s; givecurrentammo", weaponEntry.classname.c_str(),
		                         weaponEntry.classname.c_str() );
		pszLastWeaponClassname = weaponEntry.classname.c_str();
	}
	if ( pszLastWeaponClassname )
	{
		g_Engine->ClientCommand( pPlayerEdict, "wait 1; use %s", pszLastWeaponClassname );
	}
}

//-----------------------------------------------------------------------------
// Purpose: Installs the post-wrapper that adds custom impulse-give weapons.
//-----------------------------------------------------------------------------
bool InitGiveAll()
{
	AddDetour( DETOUR_CREATE_MEMBER( GiveAll, "CBlackMesaPlayer::GiveAllItems" ), "GiveAllItems post" );
	return true;
}
} // namespace ps
