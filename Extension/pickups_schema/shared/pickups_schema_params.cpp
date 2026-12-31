#include "extension.h"
#include <stdexcept>
#include <cstdint>
namespace ps
{
struct ParamsState
{
	void *( *manager )() = nullptr;
	int handleSlot = -1;
	int instanceSlot = -1;
	std::vector<uint16_t> handles;
};
static ParamsState s_ParamsStates[2];

//-----------------------------------------------------------------------------
// Purpose: Caches parameter handles while reacquiring potentially relocated instances on every call.
//-----------------------------------------------------------------------------
void *WeaponInfo( bool bClient, int iWeaponID )
{
	const Weapon *pWeaponEntry = g_PickupsSchema.GetWeapon( iWeaponID );
	if ( !pWeaponEntry )
	{
		return nullptr;
	}
	ParamsState &paramsState = s_ParamsStates[bClient ? 1 : 0];
	void *pParamsManager = paramsState.manager();
	if ( !pParamsManager )
	{
		return nullptr;
	}
	uint16_t &nParamsHandle = paramsState.handles[iWeaponID];
	if ( nParamsHandle == 0xffff )
	{
		nParamsHandle =
		    Virtual<uint16_t, const char *>( pParamsManager, paramsState.handleSlot, pWeaponEntry->classname.c_str() );
	}
	if ( nParamsHandle == 0xffff )
	{
		LogOnce( "params:" + std::to_string( bClient ) + pWeaponEntry->classname,
		         "Invalid ParamsManager handle for " + pWeaponEntry->classname );
		return nullptr;
	}
	// Reacquire the instance on every use; pointers may move when the manager reloads.
	void *pParamsInstance = Virtual<void *, uint16_t>( pParamsManager, paramsState.instanceSlot, nParamsHandle );
	if ( !pParamsInstance )
	{
		LogOnce( "params-null:" + pWeaponEntry->classname,
		         "ParamsManager returned null for " + pWeaponEntry->classname );
	}
	return pParamsInstance;
}

//-----------------------------------------------------------------------------
// Purpose: Uses the server schema for custom parameter IDs and the original lookup for retail IDs.
//-----------------------------------------------------------------------------
DETOUR_DECL_STATIC1( ServerWeaponInfo, void *, int, iWeaponID )
{
	return iWeaponID < kFirstWeapon ? DETOUR_STATIC_CALL( ServerWeaponInfo )( iWeaponID )
	                                : WeaponInfo( false, iWeaponID );
}

//-----------------------------------------------------------------------------
// Purpose: Uses the client schema for custom parameter IDs and the original lookup for retail IDs.
//-----------------------------------------------------------------------------
DETOUR_DECL_STATIC1( ClientWeaponInfo, void *, int, iWeaponID )
{
	return iWeaponID < kFirstWeapon ? DETOUR_STATIC_CALL( ClientWeaponInfo )( iWeaponID )
	                                : WeaponInfo( true, iWeaponID );
}

//-----------------------------------------------------------------------------
// Purpose: Configures the correct secondary manager interface for the selected module.
//-----------------------------------------------------------------------------
bool InitParams( bool bClient )
{
	ParamsState &paramsState = s_ParamsStates[bClient ? 1 : 0];
	std::string sideSuffix = bClient ? "_Client" : "";
	paramsState.manager = reinterpret_cast<void *(*)()>( Signature( ( "GetParamsManager" + sideSuffix ).c_str() ) );
	// GetParamsManager returns the secondary IParamsManager subobject. Calling
	// primary implementation signatures with that pointer would corrupt this.
	paramsState.handleSlot = Offset( ( "CParamsManager::GetParamsInstanceHandle" + sideSuffix ).c_str() );
	paramsState.instanceSlot = Offset( ( "CParamsManager::GetParamsInstance" + sideSuffix ).c_str() );
	paramsState.handles.assign( g_PickupsSchema.Weapons().size(), 0xffff );
	if ( bClient )
	{
		AddDetour( DETOUR_CREATE_STATIC( ClientWeaponInfo, "weaponParams_t::GetWeaponInfo_Client" ),
		           "client weapon params" );
	}
	else
	{
		AddDetour( DETOUR_CREATE_STATIC( ServerWeaponInfo, "weaponParams_t::GetWeaponInfo" ), "server weapon params" );
	}
	return true;
}
} // namespace ps
