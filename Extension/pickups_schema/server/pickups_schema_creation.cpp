#include "extension.h"
#include <itoolentity.h>
#include <iservernetworkable.h>

// IEntityFactoryDictionary::Create is slot 1 in the public server util.h ABI
// on both supported x86 platforms. A manual hook avoids game/server headers.
SH_DECL_MANUALHOOK1( PSFactoryCreate, 1, 0, 0, IServerNetworkable *, const char * );

namespace ps
{
static int s_iFactoryHook = 0;
static std::unordered_map<CBaseEntity *, int> s_PendingEntities;

//-----------------------------------------------------------------------------
// Purpose: Remembers an entity identity without accessing unfinished CBaseNPC fields.
//-----------------------------------------------------------------------------
void QueueServerEntity( CBaseEntity *pBaseEntity )
{
	// SDKHooks fires inside the base factory. CBaseNPC has not installed its
	// datamap or initialized the appended fields yet: retain identity only.
	if ( pBaseEntity )
	{
		s_PendingEntities[pBaseEntity] = g_Server->EntityToRef( pBaseEntity );
	}
}

//-----------------------------------------------------------------------------
// Purpose: Cancels deferred work for a completed or destroyed entity.
//-----------------------------------------------------------------------------
void ForgetPendingServerEntity( CBaseEntity *pBaseEntity )
{
	s_PendingEntities.erase( pBaseEntity );
}

//-----------------------------------------------------------------------------
// Purpose: Contains binding exceptions at the boundary with the engine callback.
//-----------------------------------------------------------------------------
static void BindCompletedEntity( CBaseEntity *pBaseEntity )
{
	try
	{
		BindServerEntity( pBaseEntity );
	}
	catch ( const std::exception &error )
	{
		Fail( error.what() );
	}
}

//-----------------------------------------------------------------------------
// Purpose: Binds the effective factory result after CBaseNPC completes all construction stages.
//-----------------------------------------------------------------------------
static IServerNetworkable *FactoryCreated( const char * )
{
	// CBaseNPC implements Create in a SUPERCEDE pre-hook. The effective return
	// is its override, not the skipped retail factory's original return.
	IServerNetworkable *pNetworkable = META_RESULT_STATUS >= MRES_OVERRIDE
	                                       ? META_RESULT_OVERRIDE_RET( IServerNetworkable * )
	                                       : META_RESULT_ORIG_RET( IServerNetworkable * );
	if ( pNetworkable && g_Extension.Ready() && g_Extension.failure.empty() )
	{
		BindCompletedEntity( pNetworkable->GetBaseEntity() );
	}
	RETURN_META_VALUE( MRES_IGNORED, nullptr );
}

//-----------------------------------------------------------------------------
// Purpose: Subscribes to completed dictionary creation before observing new server entities.
//-----------------------------------------------------------------------------
void InitServerCreationHook()
{
	IEntityFactoryDictionary *pFactoryDictionary = g_ServerTools->GetEntityFactoryDictionary();
	if ( !pFactoryDictionary )
	{
		throw std::runtime_error( "Entity factory dictionary unavailable" );
	}
	s_iFactoryHook = SH_ADD_MANUALHOOK( PSFactoryCreate, pFactoryDictionary, SH_STATIC( FactoryCreated ), true );
	if ( !s_iFactoryHook )
	{
		throw std::runtime_error( "Cannot hook completed entity creation" );
	}
}

//-----------------------------------------------------------------------------
// Purpose: Removes the dictionary hook and forgets pending entity identities.
//-----------------------------------------------------------------------------
void ClearServerCreationHook()
{
	if ( s_iFactoryHook )
	{
		SH_REMOVE_HOOK_ID( s_iFactoryHook );
	}
	s_iFactoryHook = 0;
	s_PendingEntities.clear();
}

//-----------------------------------------------------------------------------
// Purpose: Binds creations outside the dictionary after validating their saved serial references.
//-----------------------------------------------------------------------------
void ProcessPendingServerEntities()
{
	// Player entities can be created outside the dictionary. Resolve their
	// serial-bearing references on the next frame; never dereference a stale
	// queued pointer after destruction or entity-index reuse.
	std::unordered_map<CBaseEntity *, int> pendingSnapshot = std::move( s_PendingEntities );
	s_PendingEntities.clear();
	for ( const std::pair<CBaseEntity *const, int> &pendingEntry : pendingSnapshot )
	{
		if ( !g_Extension.failure.empty() )
		{
			break;
		}
		CBaseEntity *pBaseEntity = g_Server->ResolveEntityRef( pendingEntry.second );
		if ( pBaseEntity && pBaseEntity == pendingEntry.first )
		{
			BindCompletedEntity( pBaseEntity );
		}
	}
}
} // namespace ps
