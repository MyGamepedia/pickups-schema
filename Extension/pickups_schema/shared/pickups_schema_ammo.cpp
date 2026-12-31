#include "extension.h"
#include <stdexcept>
namespace ps
{
struct AmmoState
{
	void *object = nullptr;
	void *add = nullptr;
	bool initializing = false;
	bool initialized = false;
};
static AmmoState s_AmmoStates[2];

//-----------------------------------------------------------------------------
// Purpose: Appends custom ammo once per definition object while checking the retail ID sequence.
//-----------------------------------------------------------------------------
static void ExtendAmmo( bool bClient, void *pAmmoDef )
{
	AmmoState &ammoState = s_AmmoStates[bClient ? 1 : 0];
	if ( !pAmmoDef || ammoState.initializing || ( ammoState.initialized && ammoState.object == pAmmoDef ) )
	{
		return;
	}
	ammoState.initializing = true;
	ammoState.object = pAmmoDef;
	// The retail CAmmoDef has a virtual destructor then m_nAmmoIndex.
	int &iNextAmmoID = *reinterpret_cast<int *>( static_cast<char *>( pAmmoDef ) + sizeof( void * ) );
	if ( iNextAmmoID != kFirstAmmo )
	{
		Fail( "Unexpected AmmoDef starting ID " + std::to_string( iNextAmmoID ) );
		ammoState.initializing = false;
		return;
	}
	for ( size_t nAmmoIndex = kFirstAmmo; nAmmoIndex < g_PickupsSchema.Ammunition().size(); ++nAmmoIndex )
	{
		const Ammo &ammoEntry = g_PickupsSchema.Ammunition()[nAmmoIndex];
		if ( iNextAmmoID != static_cast<int>( nAmmoIndex ) )
		{
			Fail( "AmmoDef/schema ID mismatch" );
			break;
		}
		// Actual AddAmmoType return type is void, despite the old DHooks description.
		Method<void, const char *, int, int, const char *, const char *, const char *, float, int, int, int>(
		    pAmmoDef, ammoState.add, ammoEntry.name.c_str(), ammoEntry.damageType, ammoEntry.tracerType,
		    ammoEntry.playerDamageConvarName.c_str(), ammoEntry.npcDamageConvarName.c_str(),
		    ammoEntry.maxCarryConvarName.c_str(), ammoEntry.physicsForceImpulse, ammoEntry.flags,
		    ammoEntry.minSplashSize, ammoEntry.maxSplashSize );
		if ( iNextAmmoID != static_cast<int>( nAmmoIndex ) + 1 )
		{
			Fail( "AmmoDef refused custom ammo " + ammoEntry.name );
			break;
		}
	}
	ammoState.initialized = g_Extension.failure.empty();
	ammoState.initializing = false;
}

//-----------------------------------------------------------------------------
// Purpose: Extends the server ammo definition after the original accessor returns.
//-----------------------------------------------------------------------------
DETOUR_DECL_STATIC0( ServerAmmo, void * )
{
	void *pAmmoDef = DETOUR_STATIC_CALL( ServerAmmo )();
	ExtendAmmo( false, pAmmoDef );
	return pAmmoDef;
}

//-----------------------------------------------------------------------------
// Purpose: Extends the client ammo definition after the original accessor returns.
//-----------------------------------------------------------------------------
DETOUR_DECL_STATIC0( ClientAmmo, void * )
{
	void *pAmmoDef = DETOUR_STATIC_CALL( ClientAmmo )();
	ExtendAmmo( true, pAmmoDef );
	return pAmmoDef;
}

//-----------------------------------------------------------------------------
// Purpose: Installs the selected ammo accessor wrapper and initializes an already-created definition.
//-----------------------------------------------------------------------------
bool InitAmmo( bool bClient )
{
	AmmoState &ammoState = s_AmmoStates[bClient ? 1 : 0];
	ammoState.add = Signature( bClient ? "CAmmoDef::AddAmmoType_Client" : "CAmmoDef::AddAmmoType" );
	void *pGetAmmoDef = Signature( bClient ? "GetAmmoDef_Client" : "GetAmmoDef" );
	if ( bClient )
	{
		AddDetour( DETOUR_CREATE_STATIC( ClientAmmo, "GetAmmoDef_Client" ), "client AmmoDef" );
	}
	else
	{
		AddDetour( DETOUR_CREATE_STATIC( ServerAmmo, "GetAmmoDef" ), "server AmmoDef" );
	}
	reinterpret_cast<void *(*)()>(
	    pGetAmmoDef )(); // Engine may have initialized vanilla ammo before extension loading.
	if ( !g_Extension.failure.empty() )
	{
		throw std::runtime_error( g_Extension.failure );
	}
	return true;
}
} // namespace ps
