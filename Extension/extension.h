#pragma once
#include "smsdk_ext.h"
#include "pickups_schema/shared/pickups_schema_registry.h"
#include <extensions/ISDKHooks.h>
#include <extensions/ISDKTools.h>
#include <ICBaseNPCServer.h>
#include <ICBaseNPCClient.h>
#include <CDetour/detours.h>
#include <convar.h>
#include <datamap.h>
#include <eiface.h>
#include <unordered_set>
#include <memory>
#include <optional>
#include <stdexcept>
// SourceMod's helper macros include a statement terminator; expose expression
// variants so creation and validation stay in one checked call.
#undef DETOUR_CREATE_MEMBER
#undef DETOUR_CREATE_STATIC
#define DETOUR_CREATE_MEMBER( name, key )                                                                              \
	CDetourManager::CreateDetour( GET_MEMBER_CALLBACK( name ), GET_MEMBER_TRAMPOLINE( name ), key )
#define DETOUR_CREATE_STATIC( name, key )                                                                              \
	CDetourManager::CreateDetour( GET_STATIC_CALLBACK( name ), GET_STATIC_TRAMPOLINE( name ), key )

extern SourceMod::IGameConfig *g_GameData;
extern SourceMod::ICBaseNPCServer *g_Server;
extern SourceMod::ICBaseNPCClient *g_Client;
extern SourceMod::ICBaseNPCConsumer *g_ServerConsumer, *g_ClientConsumer;
extern SourceMod::ISDKTools *g_SDKTools;
extern IVEngineServer *g_Engine;
extern IServerGameEnts *g_GameEnts;
class IServerTools;
extern IServerTools *g_ServerTools;
extern ICvar *g_Cvars;
namespace ps
{
void Fail( const std::string &error );
void LogOnce( const std::string &key, const std::string &message );
void *Signature( const char *pszSignatureName );
int Offset( const char *pszOffsetName );
void AddDetour( CDetour *pDetour, const char *pszDetourName );
void ClearDetours();
bool ConsumerCall( bool bClient, const char *pszNativeName, const sp::CallArgs &callArgs, cell_t *pResult = nullptr );
int ClientGet( int iEntityRef, const char *pszFieldName, int nFieldSize = 4, int nElement = 0 );
int ClientEntity( int iEntityRef, const char *pszFieldName );
bool ClientHas( int iEntityRef, const char *pszFieldName );
void ClientSet( int iEntityRef, const char *pszFieldName, int iValue );
std::string Classname( void *pEntity, bool bClient = false );
int FieldOffset( CBaseEntity *pBaseEntity, const char *pszFieldName, int *pElementCount = nullptr,
                 int *pElementSize = nullptr );
int ReadInt( CBaseEntity *pBaseEntity, const char *pszFieldName, int iFallback = 0 );
CBaseEntity *ReadHandle( CBaseEntity *pBaseEntity, const char *pszFieldName );
CBaseEntity *ResolveHandle( const CBaseHandle &entityHandle );
bool PrepareServerHooks();
void InitServerCreationHook();
void ClearServerCreationHook();
void QueueServerEntity( CBaseEntity *pBaseEntity );
void ForgetPendingServerEntity( CBaseEntity *pBaseEntity );
void ProcessPendingServerEntities();
void BindServerEntity( CBaseEntity *pBaseEntity );
void UnbindServerEntity( CBaseEntity *pBaseEntity );
void ClearServerEntities();
bool PrepareClientHooks();
void BindClientEntity( void *pClientEntity, int iEntityRef, const char *pszClassname );
void UnbindClientEntity( void *pClientEntity );
void ClearClientEntities();
int ClientWeaponId( int iEntityRef );
bool InitMappings( bool bClient );
bool InitAmmo( bool bClient );
bool InitParams( bool bClient );
void *WeaponInfo( bool bClient, int iWeaponID );
bool InitHud();
void ClearHud();
void ReloadHud();
bool InitEvents();
bool InitClientContexts();
void ClearClientContexts();
bool InitGiveAll();
extern const sp_nativeinfo_t Natives[];
// All compatibility contexts clear unused one-shot IDs on exit.
extern int g_iForcedWeaponID, g_iForcedItemID, g_iForcedAmmoID;
struct ForcedScope
{
	int oldWeapon;
	int oldItem;
	int oldAmmo;

	//-----------------------------------------------------------------------------
	// Purpose: Saves outer one-shot IDs and starts an isolated compatibility context.
	//-----------------------------------------------------------------------------
	explicit ForcedScope( int weapon = -1 )
	    : oldWeapon( g_iForcedWeaponID ), oldItem( g_iForcedItemID ), oldAmmo( g_iForcedAmmoID )
	{
		g_iForcedWeaponID = weapon;
		g_iForcedItemID = g_iForcedAmmoID = -1;
	}

	//-----------------------------------------------------------------------------
	// Purpose: Restores the outer compatibility context, including unused overrides.
	//-----------------------------------------------------------------------------
	~ForcedScope()
	{
		g_iForcedWeaponID = oldWeapon;
		g_iForcedItemID = oldItem;
		g_iForcedAmmoID = oldAmmo;
	}
};
int Consume( int &iForcedID, int iStoredID );
#if defined _WIN32

//-----------------------------------------------------------------------------
// Purpose: Calls the inspected member ABI for this platform without changing argument representation.
//-----------------------------------------------------------------------------
template <class R, class... A> R Method( void *pObject, void *pFunction, A... args )
{
	return reinterpret_cast<R( __thiscall * )( void *, A... )>( pFunction )( pObject, args... );
}
#else

//-----------------------------------------------------------------------------
// Purpose: Calls the inspected member ABI for this platform without changing argument representation.
//-----------------------------------------------------------------------------
template <class R, class... A> R Method( void *pObject, void *pFunction, A... args )
{
	return reinterpret_cast<R ( * )( void *, A... )>( pFunction )( pObject, args... );
}
#endif

//-----------------------------------------------------------------------------
// Purpose: Dispatches a validated virtual slot through the platform member-call ABI.
//-----------------------------------------------------------------------------
template <class R, class... A> R Virtual( void *pObject, int nVirtualSlot, A... args )
{
	return Method<R, A...>( pObject, ( *reinterpret_cast<void ***>( pObject ) )[nVirtualSlot], args... );
}
} // namespace ps
class PickupsSchemaExtension final : public SDKExtension,
                                     public SourceMod::ISMEntityListener,
                                     public SourceMod::ICBaseNPCClientEntityListener
{
public:
	bool SDK_OnMetamodLoad( ISmmAPI *, char *, size_t, bool ) override;
	bool SDK_OnLoad( char *, size_t, bool ) override;
	void SDK_OnAllLoaded() override;
	void SDK_OnAllPluginsLoaded() override;
	void SDK_OnUnload() override;
	bool QueryRunning( char *, size_t ) override;
	bool QueryInterfaceDrop( SourceMod::SMInterface * ) override;
	void NotifyInterfaceDrop( SourceMod::SMInterface * ) override;
	void OnEntityCreated( CBaseEntity *, const char * ) override;
	void OnEntityDestroyed( CBaseEntity * ) override;
	void OnClientEntityCreated( void *, int, const char * ) override;
	void OnClientEntityDestroyed( void *, int ) override;
	void StartRuntime();
	bool Ready() const
	{
		return ready_;
	}
	std::string failure;

private:
	bool ready_ = false;
	bool finalized_ = false;
	bool listening_ = false;
	SourceMod::ISDKHooks *sdkHooks_ = nullptr;
};
extern PickupsSchemaExtension g_Extension;
