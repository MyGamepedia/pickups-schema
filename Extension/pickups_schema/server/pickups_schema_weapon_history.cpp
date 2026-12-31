#include "pickups_schema_server.h"
#include "pickups_schema_bump_logic.h"
#include <stdexcept>
#include <cstdint>
#include <cstring>
#include <basehandle.h>
namespace ps
{
typedef bool ( *ItemTouchableFn )( CBaseEntity *, CBaseEntity * );
static ItemTouchableFn s_pfnItemTouchable = nullptr;
static int s_nCanHaveItemSlot = -1;

//-----------------------------------------------------------------------------
// Purpose: Reads the custom history slot only for a validated player and custom weapon ID.
//-----------------------------------------------------------------------------
bool History( CBaseEntity *pPlayerEntity, int iWeaponID )
{
	ServerEntityMap::iterator entityIterator = g_ServerEntities.find( pPlayerEntity );
	if ( entityIterator == g_ServerEntities.end() || iWeaponID < kFirstWeapon ||
	     iWeaponID - kFirstWeapon >= entityIterator->second.historySize || entityIterator->second.history < 0 )
	{
		return false;
	}
	return *( reinterpret_cast<unsigned char *>( pPlayerEntity ) + entityIterator->second.history + iWeaponID -
	          kFirstWeapon ) != 0;
}

//-----------------------------------------------------------------------------
// Purpose: Marks a custom history slot without touching the retail weapon history array.
//-----------------------------------------------------------------------------
void SetHistory( CBaseEntity *pPlayerEntity, int iWeaponID )
{
	ServerEntityMap::iterator entityIterator = g_ServerEntities.find( pPlayerEntity );
	if ( entityIterator != g_ServerEntities.end() && entityIterator->second.history >= 0 && iWeaponID >= kFirstWeapon &&
	     iWeaponID - kFirstWeapon < entityIterator->second.historySize )
	{
		*( reinterpret_cast<unsigned char *>( pPlayerEntity ) + entityIterator->second.history + iWeaponID -
		   kFirstWeapon ) = 1;
	}
}

//-----------------------------------------------------------------------------
// Purpose: Resolves the original pickup gates used by the custom history side effect.
//-----------------------------------------------------------------------------
bool InitBumpSupport()
{
	s_nCanHaveItemSlot = Offset( "CGameRules::CanHavePlayerItem" );
	void *pTouchFunction = nullptr;
#if defined _WIN32
	if ( !g_GameData->GetAddress( "UTIL_ItemCanBeTouchedByPlayer_WindowsRel32", &pTouchFunction ) || !pTouchFunction )
	{
		throw std::runtime_error( "Missing BumpWeapon relative call operand" );
	}
	unsigned char *pRelativeOperand = static_cast<unsigned char *>( pTouchFunction );
	if ( pRelativeOperand[-1] != 0xe8 )
	{
		throw std::runtime_error( "BumpWeapon touch helper call opcode is not E8" );
	}
	int32_t nDisplacement;
	std::memcpy( &nDisplacement, pRelativeOperand, sizeof( nDisplacement ) );
	pTouchFunction = pRelativeOperand + 4 + nDisplacement;
#else
	if ( !g_GameData->GetAddress( "UTIL_ItemCanBeTouchedByPlayer_LinuxAddress", &pTouchFunction ) || !pTouchFunction )
	{
		throw std::runtime_error( "Missing Linux UTIL_ItemCanBeTouchedByPlayer signature" );
	}
#endif
	s_pfnItemTouchable = reinterpret_cast<ItemTouchableFn>( pTouchFunction );
	return true;
}
struct BumpAccess
{
	CBaseEntity *pPlayerEntity, *pWeaponEntity;
	int iWeaponID = -1;

	//-----------------------------------------------------------------------------
	// Purpose: Requires a bound player history buffer before evaluating pickup gates.
	//-----------------------------------------------------------------------------
	bool Valid() const
	{
		if ( !pPlayerEntity || !pWeaponEntity )
		{
			return false;
		}
		ServerEntityMap::iterator playerIterator = g_ServerEntities.find( pPlayerEntity );
		return playerIterator != g_ServerEntities.end() && playerIterator->second.history >= 0;
	}

	//-----------------------------------------------------------------------------
	// Purpose: Caches the candidate's schema ID for the eventual history update.
	//-----------------------------------------------------------------------------
	int WeaponId()
	{
		return iWeaponID = ServerWeaponId( pWeaponEntity );
	}

	//-----------------------------------------------------------------------------
	// Purpose: Reads the stock player pickup prohibition, declining the side effect if unavailable.
	//-----------------------------------------------------------------------------
	bool PreventPickup() const
	{
		return ReadInt( pPlayerEntity, "m_bPreventWeaponPickup", 1 ) != 0;
	}

	//-----------------------------------------------------------------------------
	// Purpose: Rejects a candidate already owned by a live entity.
	//-----------------------------------------------------------------------------
	bool HasOwner() const
	{
		return ReadHandle( pWeaponEntity, "m_hOwner" ) != nullptr;
	}

	//-----------------------------------------------------------------------------
	// Purpose: Preserves the original GameRules permission check for the candidate weapon.
	//-----------------------------------------------------------------------------
	bool CanHaveItem() const
	{
		void *pGameRules = g_SDKTools->GetGameRules();
		return pGameRules && Virtual<bool, CBaseEntity *, CBaseEntity *>( pGameRules, s_nCanHaveItemSlot, pPlayerEntity,
		                                                                  pWeaponEntity );
	}

	//-----------------------------------------------------------------------------
	// Purpose: Calls the inspected original touch-permission helper.
	//-----------------------------------------------------------------------------
	bool CanTouch() const
	{
		return s_pfnItemTouchable( pWeaponEntity, pPlayerEntity );
	}

	//-----------------------------------------------------------------------------
	// Purpose: Matches inventory weapons by classname and datamap subtype, as Weapon_OwnsThisType does.
	//-----------------------------------------------------------------------------
	bool OwnsWeaponType() const
	{
		const std::string className = Classname( pWeaponEntity );
		const int iSubType = ReadInt( pWeaponEntity, "m_iSubType" );
		int nWeaponCount = 0;
		int nHandleStride = 0;
		int nWeaponsOffset = FieldOffset( pPlayerEntity, "m_hMyWeapons", &nWeaponCount, &nHandleStride );
		if ( nWeaponsOffset < 0 || nHandleStride != sizeof( CBaseHandle ) )
		{
			return true; // Missing stock metadata: decline the side effect.
		}
		CBaseHandle *pWeaponHandles =
		    reinterpret_cast<CBaseHandle *>( reinterpret_cast<char *>( pPlayerEntity ) + nWeaponsOffset );
		// Resolve each handle's serial before comparing type; stale inventory slots are ignored.
		for ( int nWeaponIndex = 0; nWeaponIndex < nWeaponCount; ++nWeaponIndex )
		{
			CBaseEntity *pOwnedWeapon = ResolveHandle( pWeaponHandles[nWeaponIndex] );
			if ( pOwnedWeapon && Classname( pOwnedWeapon ) == className &&
			     ReadInt( pOwnedWeapon, "m_iSubType" ) == iSubType )
			{
				return true;
			}
		}
		return false;
	}

	//-----------------------------------------------------------------------------
	// Purpose: Reads the candidate flags controlling pickup-history recording.
	//-----------------------------------------------------------------------------
	int SpawnFlags() const
	{
		return ReadInt( pWeaponEntity, "m_spawnflags" );
	}

	//-----------------------------------------------------------------------------
	// Purpose: Commits the custom history side effect after all pickup gates succeed.
	//-----------------------------------------------------------------------------
	void Mark() const
	{
		SetHistory( pPlayerEntity, iWeaponID );
	}
};

//-----------------------------------------------------------------------------
// Purpose: Runs the history-only pickup gates without replacing the original BumpWeapon result.
//-----------------------------------------------------------------------------
bool BumpHistory( CBaseEntity *pPlayerEntity, CBaseEntity *pWeaponEntity )
{
	BumpAccess bumpAccess{ pPlayerEntity, pWeaponEntity };
	return MarkBumpHistory( bumpAccess );
}
} // namespace ps
