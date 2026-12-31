#include "extension.h"
#include <iserverunknown.h>
#include <dt_send.h>
#include <server_class.h>
#include <basehandle.h>
#include <ihandleentity.h>
#include <itoolentity.h>
#include <cstring>
#include <stdexcept>
#include <cstdio>

PickupsSchemaExtension g_Extension;
SMEXT_LINK( &g_Extension );
IGameConfig *g_GameData = nullptr;
ICBaseNPCServer *g_Server = nullptr;
ICBaseNPCClient *g_Client = nullptr;
ICBaseNPCConsumer *g_ServerConsumer = nullptr, *g_ClientConsumer = nullptr;
ISDKTools *g_SDKTools = nullptr;
IVEngineServer *g_Engine = nullptr;
IServerGameEnts *g_GameEnts = nullptr;
IServerTools *g_ServerTools = nullptr;
ICvar *g_Cvars = nullptr;
namespace ps
{
int g_iForcedWeaponID = -1;
int g_iForcedItemID = -1;
int g_iForcedAmmoID = -1;
static std::vector<CDetour *> s_Detours;
static std::unordered_set<std::string> s_Warnings;

//-----------------------------------------------------------------------------
// Purpose: Records the first runtime failure without replacing its diagnostic.
//-----------------------------------------------------------------------------
void Fail( const std::string &error )
{
	if ( g_Extension.failure.empty() )
	{
		g_Extension.failure = error;
		smutils->LogError( myself, "%s", error.c_str() );
	}
}

//-----------------------------------------------------------------------------
// Purpose: Reports each compatibility diagnostic once per process.
//-----------------------------------------------------------------------------
void LogOnce( const std::string &key, const std::string &message )
{
	if ( s_Warnings.insert( key ).second )
	{
		smutils->LogError( myself, "%s", message.c_str() );
	}
}

//-----------------------------------------------------------------------------
// Purpose: Requires a resolved gamedata signature before installing a detour.
//-----------------------------------------------------------------------------
void *Signature( const char *pszSignatureName )
{
	void *pAddress = nullptr;
	if ( !g_GameData->GetMemSig( pszSignatureName, &pAddress ) || !pAddress )
	{
		throw std::runtime_error( std::string( "Missing signature: " ) + pszSignatureName );
	}
	return pAddress;
}

//-----------------------------------------------------------------------------
// Purpose: Requires a nonnegative virtual slot or field offset from gamedata.
//-----------------------------------------------------------------------------
int Offset( const char *pszOffsetName )
{
	int nOffset = -1;
	if ( !g_GameData->GetOffset( pszOffsetName, &nOffset ) || nOffset < 0 )
	{
		throw std::runtime_error( std::string( "Missing offset: " ) + pszOffsetName );
	}
	return nOffset;
}

//-----------------------------------------------------------------------------
// Purpose: Owns and enables a mandatory detour, failing initialization if it cannot run.
//-----------------------------------------------------------------------------
void AddDetour( CDetour *pDetour, const char *pszDetourName )
{
	if ( !pDetour )
	{
		throw std::runtime_error( std::string( "Cannot create detour: " ) + pszDetourName );
	}
	s_Detours.push_back( pDetour );
	pDetour->EnableDetour();
	if ( !pDetour->IsEnabled() )
	{
		throw std::runtime_error( std::string( "Cannot enable detour: " ) + pszDetourName );
	}
}

//-----------------------------------------------------------------------------
// Purpose: Destroys owned detours in reverse installation order.
//-----------------------------------------------------------------------------
void ClearDetours()
{
	for ( std::vector<CDetour *>::reverse_iterator detourIterator = s_Detours.rbegin();
	      detourIterator != s_Detours.rend(); ++detourIterator )
	{
		( *detourIterator )->Destroy();
	}
	s_Detours.clear();
}

//-----------------------------------------------------------------------------
// Purpose: Consumes a one-shot compatibility ID, otherwise returning the stored ID.
//-----------------------------------------------------------------------------
int Consume( int &iForcedID, int iStoredID )
{
	if ( iForcedID == -1 )
	{
		return iStoredID;
	}
	int iOverrideID = iForcedID;
	iForcedID = -1;
	return iOverrideID;
}

//-----------------------------------------------------------------------------
// Purpose: Invokes a public CBaseNPC adapter and reports failures without leaking exceptions.
//-----------------------------------------------------------------------------
bool ConsumerCall( bool bClient, const char *pszNativeName, const sp::CallArgs &callArgs, cell_t *pResult )
{
	char szError[512] = {};
	ICBaseNPCConsumer *pConsumer = bClient ? g_ClientConsumer : g_ServerConsumer;
	if ( pConsumer && pConsumer->InvokeNative( pszNativeName, callArgs, pResult, szError, sizeof( szError ) ) )
	{
		return true;
	}
	LogOnce( std::string( "native:" ) + pszNativeName, std::string( pszNativeName ) + ": " + szError );
	return false;
}

//-----------------------------------------------------------------------------
// Purpose: Reads an integer client property through the sidecar-aware CBaseNPC adapter.
//-----------------------------------------------------------------------------
int ClientGet( int iEntityRef, const char *pszFieldName, int nFieldSize, int nElement )
{
	sp::CallArgs callArgs;
	callArgs.PushCell( iEntityRef );
	callArgs.PushCell( 0 );
	callArgs.PushString( pszFieldName );
	callArgs.PushCell( nFieldSize );
	callArgs.PushCell( nElement );
	cell_t iValue = 0;
	ConsumerCall( true, "CClientEntity.GetProp", callArgs, &iValue );
	return iValue;
}

//-----------------------------------------------------------------------------
// Purpose: Resolves a client entity property through the public adapter.
//-----------------------------------------------------------------------------
int ClientEntity( int iEntityRef, const char *pszFieldName )
{
	sp::CallArgs callArgs;
	callArgs.PushCell( iEntityRef );
	callArgs.PushCell( 0 );
	callArgs.PushString( pszFieldName );
	callArgs.PushCell( 0 );
	cell_t iValue = -1;
	ConsumerCall( true, "CClientEntity.GetPropEntity", callArgs, &iValue );
	return iValue;
}

//-----------------------------------------------------------------------------
// Purpose: Checks named client property availability before binding an entity.
//-----------------------------------------------------------------------------
bool ClientHas( int iEntityRef, const char *pszFieldName )
{
	sp::CallArgs callArgs;
	callArgs.PushCell( iEntityRef );
	callArgs.PushCell( 0 );
	callArgs.PushString( pszFieldName );
	cell_t nHasProperty = 0;
	return ConsumerCall( true, "CClientEntity.HasProp", callArgs, &nHasProperty ) && nHasProperty != 0;
}

//-----------------------------------------------------------------------------
// Purpose: Writes a validated client ID property through the sidecar-aware adapter.
//-----------------------------------------------------------------------------
void ClientSet( int iEntityRef, const char *pszFieldName, int iValue )
{
	sp::CallArgs callArgs;
	callArgs.PushCell( iEntityRef );
	callArgs.PushCell( 0 );
	callArgs.PushString( pszFieldName );
	callArgs.PushCell( iValue );
	callArgs.PushCell( 4 );
	callArgs.PushCell( 0 );
	ConsumerCall( true, "CClientEntity.SetProp", callArgs );
}

//-----------------------------------------------------------------------------
// Purpose: Obtains a classname using the identity service appropriate to the entity side.
//-----------------------------------------------------------------------------
std::string Classname( void *pEntity, bool bClient )
{
	if ( !pEntity )
	{
		return {};
	}
	if ( bClient )
	{
		const char *pszClassname = g_Client->GetEntityClassnameClient( g_Client->EntityToClientRef( pEntity ) );
		return pszClassname ? pszClassname : "";
	}
	// Resolve through the public CBaseNPC identity service before accessing SDK metadata.
	CBaseEntity *pBaseEntity =
	    g_Server->ResolveEntityRef( g_Server->EntityToRef( static_cast<CBaseEntity *>( pEntity ) ) );
	const char *pszClassname = pBaseEntity ? gamehelpers->GetEntityClassname( pBaseEntity ) : nullptr;
	return pszClassname ? pszClassname : "";
}

//-----------------------------------------------------------------------------
// Purpose: Resolves field metadata from the completed entity's datamap, then its SendTable.
//-----------------------------------------------------------------------------
int FieldOffset( CBaseEntity *pBaseEntity, const char *pszFieldName, int *pElementCount, int *pElementSize )
{
	if ( !pBaseEntity )
	{
		return -1;
	}
	sm_datatable_info_t dataMapInfo;
	if ( gamehelpers->FindDataMapInfo( g_Server->GetDataMap( pBaseEntity ), pszFieldName, &dataMapInfo ) )
	{
		if ( pElementCount )
		{
			*pElementCount = dataMapInfo.prop->fieldSize;
		}
		if ( pElementSize )
		{
			*pElementSize =
			    dataMapInfo.prop->fieldSize ? dataMapInfo.prop->fieldSizeInBytes / dataMapInfo.prop->fieldSize : 0;
		}
		return dataMapInfo.actual_offset;
	}
	IServerNetworkable *pNetworkable = reinterpret_cast<IServerUnknown *>( pBaseEntity )->GetNetworkable();
	if ( !pNetworkable )
	{
		return -1;
	}
	ServerClass *pServerClass = pNetworkable->GetServerClass();
	if ( !pServerClass )
	{
		return -1;
	}
	sm_sendprop_info_t sendPropInfo;
	if ( !gamehelpers->FindSendPropInfo( pServerClass->GetName(), pszFieldName, &sendPropInfo ) )
	{
		return -1;
	}
	if ( pElementCount )
	{
		*pElementCount = sendPropInfo.prop->GetType() == DPT_Array ? sendPropInfo.prop->GetNumElements() : 1;
	}
	if ( pElementSize )
	{
		*pElementSize = sendPropInfo.prop->GetType() == DPT_Array ? sendPropInfo.prop->GetElementStride() : 4;
	}
	return sendPropInfo.actual_offset;
}

//-----------------------------------------------------------------------------
// Purpose: Reads an integer field at its declared width, retaining the caller's fallback.
//-----------------------------------------------------------------------------
int ReadInt( CBaseEntity *pBaseEntity, const char *pszFieldName, int iFallback )
{
	int nFieldSize = 0;
	int nFieldOffset = FieldOffset( pBaseEntity, pszFieldName, nullptr, &nFieldSize );
	if ( nFieldOffset < 0 )
	{
		return iFallback;
	}
	unsigned char *pFieldBytes = reinterpret_cast<unsigned char *>( pBaseEntity ) + nFieldOffset;
	if ( nFieldSize == 1 )
	{
		return *pFieldBytes;
	}
	if ( nFieldSize == 2 )
	{
		return *reinterpret_cast<short *>( pFieldBytes );
	}
	return *reinterpret_cast<int *>( pFieldBytes );
}

//-----------------------------------------------------------------------------
// Purpose: Reads and validates an entity handle stored in a named field.
//-----------------------------------------------------------------------------
CBaseEntity *ReadHandle( CBaseEntity *pBaseEntity, const char *pszFieldName )
{
	int nFieldOffset = FieldOffset( pBaseEntity, pszFieldName );
	if ( nFieldOffset < 0 )
	{
		return nullptr;
	}
	CBaseHandle *pHandle = reinterpret_cast<CBaseHandle *>( reinterpret_cast<char *>( pBaseEntity ) + nFieldOffset );
	return ResolveHandle( *pHandle );
}

//-----------------------------------------------------------------------------
// Purpose: Rejects stale handles by checking both the entry index and serial number.
//-----------------------------------------------------------------------------
CBaseEntity *ResolveHandle( const CBaseHandle &entityHandle )
{
	if ( !entityHandle.IsValid() )
	{
		return nullptr;
	}
	CBaseEntity *pBaseEntity = gamehelpers->ReferenceToEntity( entityHandle.GetEntryIndex() );
	if ( !pBaseEntity || reinterpret_cast<IHandleEntity *>( pBaseEntity )->GetRefEHandle() != entityHandle )
	{
		return nullptr;
	}
	return pBaseEntity;
}
} // namespace ps

//-----------------------------------------------------------------------------
// Purpose: Starts the runtime after schema publication and processes deferred creations.
//-----------------------------------------------------------------------------
static void Frame( bool )
{
	if ( !g_Extension.Ready() && g_Extension.failure.empty() )
	{
		g_Extension.StartRuntime();
	}
	if ( g_Extension.Ready() && g_Extension.failure.empty() )
	{
		ps::ProcessPendingServerEntities();
	}
}

//-----------------------------------------------------------------------------
// Purpose: Acquires the engine and server services required by the schema runtime.
//-----------------------------------------------------------------------------
bool PickupsSchemaExtension::SDK_OnMetamodLoad( ISmmAPI *ismm, char *error, size_t maxlen, bool )
{
	GET_V_IFACE_CURRENT( GetEngineFactory, g_Engine, IVEngineServer, INTERFACEVERSION_VENGINESERVER );
	GET_V_IFACE_CURRENT( GetServerFactory, g_GameEnts, IServerGameEnts, INTERFACEVERSION_SERVERGAMEENTS );
	GET_V_IFACE_ANY( GetServerFactory, g_ServerTools, IServerTools, VSERVERTOOLS_INTERFACE_VERSION );
	GET_V_IFACE_CURRENT( GetEngineFactory, g_Cvars, ICvar, CVAR_INTERFACE_VERSION );
	return true;
}

//-----------------------------------------------------------------------------
// Purpose: Registers the startup-only extension, natives and frame callback.
//-----------------------------------------------------------------------------
bool PickupsSchemaExtension::SDK_OnLoad( char *pszError, size_t nErrorLength, bool bLate )
{
	if ( bLate || sizeof( void * ) != 4 )
	{
		snprintf( pszError, nErrorLength, "PickupsSchema requires startup loading and Black Mesa x86" );
		return false;
	}
	sharesys->AddDependency( myself, "cbasenpc.ext", true, true );
	sharesys->AddDependency( myself, "sdkhooks.ext", true, true );
	sharesys->AddDependency( myself, "sdktools.ext", true, true );
	if ( !gameconfs->LoadGameConfigFile( "pickups_schema", &g_GameData, pszError, nErrorLength ) )
	{
		return false;
	}
	sharesys->AddNatives( myself, ps::Natives );
	sharesys->RegisterLibrary( myself, "pickups_schema" );
	CDetourManager::Init( g_pSM->GetScriptingEngine(), g_GameData );
	g_pSM->AddGameFrameHook( Frame );
	return true;
}

//-----------------------------------------------------------------------------
// Purpose: Requires a dependency interface and preserves its concrete ABI version.
//-----------------------------------------------------------------------------
static void RequestRequiredInterface( const char *pszInterfaceName, unsigned nInterfaceVersion,
                                      SMInterface *&pInterface )
{
	if ( !sharesys->RequestInterface( pszInterfaceName, nInterfaceVersion, myself, &pInterface ) )
	{
		throw std::runtime_error( std::string( "Missing mandatory interface " ) + pszInterfaceName );
	}
}

//-----------------------------------------------------------------------------
// Purpose: Creates public CBaseNPC consumers after all dependencies are available.
//-----------------------------------------------------------------------------
void PickupsSchemaExtension::SDK_OnAllLoaded()
{
	SMInterface *pInterface = nullptr;
	try
	{
		RequestRequiredInterface( SMINTERFACE_CBASENPC_SERVER_NAME, SMINTERFACE_CBASENPC_SERVER_VERSION, pInterface );
		g_Server = static_cast<ICBaseNPCServer *>( pInterface );
		RequestRequiredInterface( SMINTERFACE_CBASENPC_CLIENT_NAME, SMINTERFACE_CBASENPC_CLIENT_VERSION, pInterface );
		g_Client = static_cast<ICBaseNPCClient *>( pInterface );
		RequestRequiredInterface( SMINTERFACE_SDKHOOKS_NAME, SMINTERFACE_SDKHOOKS_VERSION, pInterface );
		sdkHooks_ = static_cast<ISDKHooks *>( pInterface );
		RequestRequiredInterface( SMINTERFACE_SDKTOOLS_NAME, SMINTERFACE_SDKTOOLS_VERSION, pInterface );
		g_SDKTools = static_cast<ISDKTools *>( pInterface );
		char szError[512] = {};
		g_ServerConsumer = g_Server->CreateConsumer( myself, szError, sizeof( szError ) );
		if ( !g_ServerConsumer )
		{
			throw std::runtime_error( szError );
		}
		if ( !g_Engine->IsDedicatedServer() )
		{
			if ( !g_Client->IsAvailable() )
			{
				throw std::runtime_error( "CBaseNPC client interface unavailable on listen server" );
			}
			g_ClientConsumer = g_Client->CreateConsumer( myself, szError, sizeof( szError ) );
			if ( !g_ClientConsumer )
			{
				throw std::runtime_error( szError );
			}
		}
	}
	catch ( const std::exception &error )
	{
		ps::Fail( error.what() );
	}
}

//-----------------------------------------------------------------------------
// Purpose: Finalizes registrations transactionally before enabling the runtime.
//-----------------------------------------------------------------------------
void PickupsSchemaExtension::SDK_OnAllPluginsLoaded()
{
	if ( finalized_ || !failure.empty() )
	{
		return;
	}
	finalized_ = true;
	if ( !g_PickupsSchema.Finalize( []( const std::string &conVarName ) -> ConVar *
	                                { return g_Cvars->FindVar( conVarName.c_str() ); } ) )
	{
		ps::Fail( g_PickupsSchema.Error() );
		return;
	}
	// CBaseNPC may receive its all-plugins-loaded callback later in the same pass.
	StartRuntime();
}

//-----------------------------------------------------------------------------
// Purpose: Installs side-specific hooks only after CBaseNPC publishes its network schema.
//-----------------------------------------------------------------------------
void PickupsSchemaExtension::StartRuntime()
{
	if ( !finalized_ || ready_ || !failure.empty() || !g_Server )
	{
		return;
	}
	if ( !g_Server->IsFinalized() )
	{
		if ( !g_Server->IsRegistrationOpen() )
		{
			ps::Fail( std::string( "CBaseNPC schema did not finalize: " ) + g_Server->GetRegistrationError() );
		}
		return;
	}
	// Registration is closed before hooks can expose IDs to engine callbacks.
	try
	{
		if ( !g_Server->IsPublished() )
		{
			throw std::runtime_error( std::string( "CBaseNPC schema failed: " ) + g_Server->GetRegistrationError() );
		}
		ps::PrepareServerHooks();
		ps::InitMappings( false );
		ps::InitParams( false );
		ps::InitAmmo( false );
		ps::InitGiveAll();
		if ( !g_Engine->IsDedicatedServer() )
		{
			ps::PrepareClientHooks();
			ps::InitMappings( true );
			ps::InitParams( true );
			ps::InitAmmo( true );
			ps::InitHud();
			ps::InitEvents();
			ps::InitClientContexts();
		}
		ps::InitServerCreationHook();
		ready_ = true;
		sdkHooks_->AddEntityListener( this );
		if ( !g_Engine->IsDedicatedServer() )
		{
			g_Client->AddClientEntityListener( this );
		}
		listening_ = true;
		// Entities can predate this callback (world/player on a listen server).
		for ( int nEntityIndex = 0; nEntityIndex < NUM_ENT_ENTRIES; ++nEntityIndex )
		{
			CBaseEntity *pBaseEntity = g_Server->ResolveEntityRef( nEntityIndex );
			if ( pBaseEntity )
			{
				ps::BindServerEntity( pBaseEntity );
			}
		}
		if ( g_ClientConsumer )
		{
			for ( int nEntityIndex = 0; nEntityIndex < g_Client->GetClientEntityCount(); ++nEntityIndex )
			{
				int iClientRef = g_Client->GetEntityRefByOrdinalClient( nEntityIndex );
				ps::BindClientEntity( g_Client->ResolveClientEntityRef( iClientRef ), iClientRef,
				                      g_Client->GetEntityClassnameClient( iClientRef ) );
			}
		}
		smutils->LogMessage( myself, "finalized: %u weapons, %u ammo, %u items (including reserved 29)",
		                     unsigned( g_PickupsSchema.Weapons().size() ),
		                     unsigned( g_PickupsSchema.Ammunition().size() ),
		                     unsigned( g_PickupsSchema.Items().size() ) );
	}
	catch ( const std::exception &error )
	{
		ps::Fail( error.what() );
		// Roll back installed hooks before returning to the failed runtime state.
		ps::ClearServerCreationHook();
		ps::ClearClientEntities();
		ps::ClearServerEntities();
		ps::ClearClientContexts();
		ps::ClearDetours();
		ready_ = false;
	}
}

//-----------------------------------------------------------------------------
// Purpose: Defers field access until CBaseNPC has finished constructing the entity.
//-----------------------------------------------------------------------------
void PickupsSchemaExtension::OnEntityCreated( CBaseEntity *pBaseEntity, const char * )
{
	if ( ready_ )
	{
		ps::QueueServerEntity( pBaseEntity );
	}
}

//-----------------------------------------------------------------------------
// Purpose: Removes pending work and instance hooks before an entity address can be reused.
//-----------------------------------------------------------------------------
void PickupsSchemaExtension::OnEntityDestroyed( CBaseEntity *pBaseEntity )
{
	ps::UnbindServerEntity( pBaseEntity );
}

//-----------------------------------------------------------------------------
// Purpose: Binds the completed client entity using its public identity and classname.
//-----------------------------------------------------------------------------
void PickupsSchemaExtension::OnClientEntityCreated( void *pClientEntity, int iEntityRef, const char *pszClassname )
{
	if ( ready_ )
	{
		ps::BindClientEntity( pClientEntity, iEntityRef, pszClassname );
	}
}

//-----------------------------------------------------------------------------
// Purpose: Removes client instance hooks and cached binding state.
//-----------------------------------------------------------------------------
void PickupsSchemaExtension::OnClientEntityDestroyed( void *pClientEntity, int )
{
	ps::UnbindClientEntity( pClientEntity );
}

//-----------------------------------------------------------------------------
// Purpose: Exposes the first runtime failure to SourceMod's extension status query.
//-----------------------------------------------------------------------------
bool PickupsSchemaExtension::QueryRunning( char *pszError, size_t nErrorLength )
{
	if ( failure.empty() )
	{
		return true;
	}
	snprintf( pszError, nErrorLength, "%s", failure.c_str() );
	return false;
}

//-----------------------------------------------------------------------------
// Purpose: Retains mandatory dependency interfaces for the lifetime of this extension.
//-----------------------------------------------------------------------------
bool PickupsSchemaExtension::QueryInterfaceDrop( SMInterface * )
{
	return false;
}

//-----------------------------------------------------------------------------
// Purpose: Records loss of a mandatory dependency as a runtime failure.
//-----------------------------------------------------------------------------
void PickupsSchemaExtension::NotifyInterfaceDrop( SMInterface * )
{
	ps::Fail( "Mandatory dependency interface was unloaded" );
}

//-----------------------------------------------------------------------------
// Purpose: Removes listeners and hooks before releasing consumers and gamedata.
//-----------------------------------------------------------------------------
void PickupsSchemaExtension::SDK_OnUnload()
{
	g_pSM->RemoveGameFrameHook( Frame );
	if ( listening_ )
	{
		sdkHooks_->RemoveEntityListener( this );
		if ( g_ClientConsumer )
		{
			g_Client->RemoveClientEntityListener( this );
		}
	}
	ready_ = false;
	ps::ClearServerCreationHook();
	ps::ClearClientEntities();
	ps::ClearServerEntities();
	ps::ClearClientContexts();
	ps::ClearDetours();
	ps::ClearHud();
	char szError[512] = {};
	if ( g_ClientConsumer )
	{
		g_Client->ReleaseConsumer( g_ClientConsumer, szError, sizeof( szError ) );
	}
	if ( g_ServerConsumer )
	{
		g_Server->ReleaseConsumer( g_ServerConsumer, szError, sizeof( szError ) );
	}
	g_ClientConsumer = g_ServerConsumer = nullptr;
	if ( g_GameData )
	{
		gameconfs->CloseGameConfigFile( g_GameData );
	}
	g_GameData = nullptr;
}
