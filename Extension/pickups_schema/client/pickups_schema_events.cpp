#include "extension.h"
#include <igameevents.h>
#include <cstring>
namespace ps
{
static void *s_pInterpolatorInit = nullptr;
typedef void *( *GetEventPlayerFn )( int );
static GetEventPlayerFn s_pfnGetEventPlayer = nullptr;
typedef void *( *GetViewPlayerFn )();
static GetViewPlayerFn s_pfnGetViewPlayer = nullptr;

//-----------------------------------------------------------------------------
// Purpose: Selects a custom item entry only from a matching pickup event.
//-----------------------------------------------------------------------------
static const Item *Pickup( IGameEvent *pEvent )
{
	if ( !pEvent || strcmp( pEvent->GetName(), "item_pickup" ) )
	{
		return nullptr;
	}
	int iItemID = pEvent->GetInt( "itemid", -1 );
	return iItemID >= kFirstItem ? g_PickupsSchema.GetItem( iItemID ) : nullptr;
}

//-----------------------------------------------------------------------------
// Purpose: Adds custom pickup color effects after the original event and recipient filter.
//-----------------------------------------------------------------------------
DETOUR_DECL_MEMBER1( ClientModeEvent, void, IGameEvent *, pEvent )
{
	const Item *pPickupEntry = Pickup( pEvent );
	DETOUR_MEMBER_CALL( ClientModeEvent )( pEvent );
	if ( !pPickupEntry || !s_pfnGetEventPlayer || !s_pfnGetViewPlayer )
	{
		return;
	}
	// Match the original local/spectated-player filter, including observer mode.
	void *pRecipientPlayer = s_pfnGetEventPlayer( pEvent->GetInt( "userid", -1 ) );
	if ( !pRecipientPlayer || pRecipientPlayer != s_pfnGetViewPlayer() )
	{
		return;
	}
	if ( pPickupEntry->flags & Healthkit )
	{
		Method<void, float, float, float, int>(
		    reinterpret_cast<char *>( this ) + Offset( "ClientModeBlackMesaNormal::MedkitColorCorrectionInterpolator" ),
		    s_pInterpolatorInit, 1.f, 0.f, .5f, 1 );
	}
	if ( pPickupEntry->flags & Battery )
	{
		Method<void, float, float, float, int>(
		    reinterpret_cast<char *>( this ) +
		        Offset( "ClientModeBlackMesaNormal::BatteryColorCorrectionInterpolator" ),
		    s_pInterpolatorInit, 1.f, 0.f, .5f, 1 );
	}
}
struct EventRestore
{
	IGameEvent *pEvent;
	int iItemID;

	//-----------------------------------------------------------------------------
	// Purpose: Restores the event's custom ID after the original boot-up handler returns.
	//-----------------------------------------------------------------------------
	~EventRestore()
	{
		if ( pEvent )
		{
			pEvent->SetInt( "itemid", iItemID );
		}
	}
};

//-----------------------------------------------------------------------------
// Purpose: Temporarily presents a custom suit pickup as the retail suit event.
//-----------------------------------------------------------------------------
DETOUR_DECL_MEMBER1( SuitEvent, void, IGameEvent *, pEvent )
{
	const Item *pPickupEntry = Pickup( pEvent );
	EventRestore eventRestore{ nullptr, -1 };
	if ( pPickupEntry && ( pPickupEntry->flags & Suit ) )
	{
		eventRestore.pEvent = pEvent;
		eventRestore.iItemID = pEvent->GetInt( "itemid", -1 );
		pEvent->SetInt( "itemid", 25 );
	}
	DETOUR_MEMBER_CALL( SuitEvent )( pEvent );
}

//-----------------------------------------------------------------------------
// Purpose: Temporarily presents a custom long-jump pickup as the retail boot-up event.
//-----------------------------------------------------------------------------
DETOUR_DECL_MEMBER1( LongJumpEvent, void, IGameEvent *, pEvent )
{
	const Item *pPickupEntry = Pickup( pEvent );
	EventRestore eventRestore{ nullptr, -1 };
	if ( pPickupEntry && ( pPickupEntry->flags & LongJump ) )
	{
		eventRestore.pEvent = pEvent;
		eventRestore.iItemID = pEvent->GetInt( "itemid", -1 );
		pEvent->SetInt( "itemid", 24 );
	}
	DETOUR_MEMBER_CALL( LongJumpEvent )( pEvent );
}

//-----------------------------------------------------------------------------
// Purpose: Validates and decodes an inspected E8 relative-call operand.
//-----------------------------------------------------------------------------
static unsigned char *ResolveEventCall( const char *pszAddressName )
{
	void *pRelativeOperand = nullptr;
	if ( !g_GameData->GetAddress( pszAddressName, &pRelativeOperand ) || !pRelativeOperand )
	{
		throw std::runtime_error( std::string( "Missing event address " ) + pszAddressName );
	}
	unsigned char *pOperandBytes = static_cast<unsigned char *>( pRelativeOperand );
	int32_t nDisplacement;
	if ( pOperandBytes[-1] != 0xe8 )
	{
		throw std::runtime_error( "Invalid event relative call" );
	}
	std::memcpy( &nDisplacement, pOperandBytes, 4 );
	return pOperandBytes + 4 + nDisplacement;
}

//-----------------------------------------------------------------------------
// Purpose: Resolves event helpers and installs custom color and boot-up event wrappers.
//-----------------------------------------------------------------------------
bool InitEvents()
{
	s_pInterpolatorInit = Signature( "CInterpolatedValue::Init" );
	s_pfnGetEventPlayer = reinterpret_cast<GetEventPlayerFn>( ResolveEventCall( "ClientMode_EventPlayer_Rel32" ) );
	s_pfnGetViewPlayer = reinterpret_cast<GetViewPlayerFn>( ResolveEventCall( "ClientMode_ViewPlayer_Rel32" ) );
	Offset( "ClientModeBlackMesaNormal::MedkitColorCorrectionInterpolator" );
	Offset( "ClientModeBlackMesaNormal::BatteryColorCorrectionInterpolator" );
	AddDetour( DETOUR_CREATE_MEMBER( ClientModeEvent, "ClientModeBlackMesaNormal::FireGameEvent" ),
	           "pickup color effects" );
	AddDetour( DETOUR_CREATE_MEMBER( SuitEvent, "CHudBootUpSequence::FireGameEvent" ), "suit event" );
	AddDetour( DETOUR_CREATE_MEMBER( LongJumpEvent, "CLJHudBootUpSequence::FireGameEvent" ), "longjump event" );
	return true;
}
} // namespace ps
