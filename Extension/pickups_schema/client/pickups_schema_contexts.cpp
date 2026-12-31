#include "extension.h"
#include <cstdint>
#include <cstring>
#include <stdexcept>
namespace ps
{
typedef void *( *GetLocalPlayerFn )();
static GetLocalPlayerFn s_pfnGetLocalPlayer = nullptr;

//-----------------------------------------------------------------------------
// Purpose: Selects crossbow compatibility only for the local player's active custom weapon.
//-----------------------------------------------------------------------------
static int ActiveForcedId()
{
	void *pLocalPlayer = s_pfnGetLocalPlayer();
	if ( !pLocalPlayer )
	{
		return -1;
	}
	int iPlayerRef = g_Client->EntityToClientRef( pLocalPlayer );
	int iWeaponRef = ClientEntity( iPlayerRef, "m_hActiveWeapon" );
	if ( iWeaponRef == -1 )
	{
		return -1;
	}
	return g_PickupsSchema.HasWeaponFlag( ClientWeaponId( iWeaponRef ), Crossbow ) ? 1 : -1;
}
#if defined _WIN32
static SafetyHookInline s_MouseHook;
// The inspected helper is __stdcall(float*, float*), RET 8.

//-----------------------------------------------------------------------------
// Purpose: Scopes compatibility around the inspected stdcall mouse-sensitivity helper.
//-----------------------------------------------------------------------------
static void __stdcall Mouse( float *pHorizontalSensitivity, float *pVerticalSensitivity )
{
	ForcedScope forcedScope( ActiveForcedId() );
	s_MouseHook.stdcall<void>( pHorizontalSensitivity, pVerticalSensitivity );
}
#else

//-----------------------------------------------------------------------------
// Purpose: Scopes compatibility around the Linux mouse-sensitivity helper.
//-----------------------------------------------------------------------------
// GCC kept the helper as a member function, so it is not stdcall as on Windows.
DETOUR_DECL_MEMBER2( MouseSensitivity, void, float *, pHorizontalSensitivity, float *, pVerticalSensitivity )
{
	ForcedScope forcedScope( ActiveForcedId() );
	DETOUR_MEMBER_CALL( MouseSensitivity )( pHorizontalSensitivity, pVerticalSensitivity );
}
#endif

//-----------------------------------------------------------------------------
// Purpose: Scopes compatibility while forwarding the original opaque Steam Input arguments unchanged.
//-----------------------------------------------------------------------------
DETOUR_DECL_MEMBER3( SteamLook, void, void *, pFirstArgument, void *, pSecondArgument, int, iThirdArgument )
{
	ForcedScope forcedScope( ActiveForcedId() );
	DETOUR_MEMBER_CALL( SteamLook )( pFirstArgument, pSecondArgument, iThirdArgument );
}

//-----------------------------------------------------------------------------
// Purpose: Resolves the local-player helper and installs the inspected input hooks.
//-----------------------------------------------------------------------------
bool InitClientContexts()
{
#if defined _WIN32
	const char *pszLocalPlayerAddress = "Crossbow_GetLocalPlayer_WindowsRel32";
#else
	const char *pszLocalPlayerAddress = "Crossbow_GetLocalPlayer_LinuxRel32";
#endif
	void *pRelativeOperand = nullptr;
	if ( !g_GameData->GetAddress( pszLocalPlayerAddress, &pRelativeOperand ) || !pRelativeOperand )
	{
		throw std::runtime_error( "Missing client local-player call operand" );
	}
	unsigned char *pOperandBytes = static_cast<unsigned char *>( pRelativeOperand );
	int32_t nDisplacement;
	if ( pOperandBytes[-1] != 0xe8 )
	{
		throw std::runtime_error( "Client local-player call is not E8" );
	}
	std::memcpy( &nDisplacement, pOperandBytes, 4 );
	s_pfnGetLocalPlayer = reinterpret_cast<GetLocalPlayerFn>( pOperandBytes + 4 + nDisplacement );
#if defined _WIN32
	s_MouseHook =
	    safetyhook::create_inline( Signature( "Crossbow_MouseSensitivity" ), reinterpret_cast<void *>( Mouse ) );
	if ( !s_MouseHook )
	{
		throw std::runtime_error( "Cannot hook Crossbow_MouseSensitivity" );
	}
#else
	AddDetour( DETOUR_CREATE_MEMBER( MouseSensitivity, "Crossbow_MouseSensitivity" ), "mouse crossbow" );
#endif
	AddDetour( DETOUR_CREATE_MEMBER( SteamLook, "Crossbow_SteamInputLook" ), "Steam Input crossbow" );
	return true;
}
// Called before module unload even when initialization fails halfway through.

//-----------------------------------------------------------------------------
// Purpose: Releases the input hook even after partially failed client initialization.
//-----------------------------------------------------------------------------
void ClearClientContexts()
{
#if defined _WIN32
	s_MouseHook.reset();
#endif
}
} // namespace ps
