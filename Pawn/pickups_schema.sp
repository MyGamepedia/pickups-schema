#include <sourcemod>
#define CBASENPC_BLACKMESA
#include <cbasenpc>
#include <sourcescramble>
#include <pickups_schema>
#pragma semicolon 1
#pragma newdecls required

public Plugin myinfo = { name = "Pickups Schema", author = "MyGamepedia / OpenAI",
                  description = "Player pickup history and client HUD compatibility", version = "1.0.3", url = "" };
static const char g_PatchNames[][] = {
    "CHudBaseAmmo::Paint::AmmoIDValidity", "CHudItemPickup::FireGameEvent::WeaponIDValidity",
    "CHudItemPickup::FireGameEvent::AmmoIDValidity", "CHudItemPickup::FireGameEvent::ItemIDValidity" };
MemoryPatch g_Patches[sizeof( g_PatchNames )];
CEntityFactory g_PlayerFactory;
CEntityFactory g_BotFactory;

//-----------------------------------------------------------------------------
// Purpose: Installs player history before publication and applies client-only compatibility patches.
//-----------------------------------------------------------------------------
public void OnPluginStart()
{
	// Required on both dedicated and listen servers, before network publication.
	g_PlayerFactory = CreateHistoryFactory( "player" );
	g_BotFactory = CreateHistoryFactory( "bms_bot" );
	if ( !IsDedicatedServer() )
	{
		ApplyClientPatches();
		AddCommandListener( OnReloadImages, "cl_reload_imagecache" );
	}
}
//-----------------------------------------------------------------------------
// Purpose: Overrides a stock player factory with the custom pickup-history datamap.
//-----------------------------------------------------------------------------
CEntityFactory CreateHistoryFactory( const char[] szClassname )
{
	CEntityFactory entityFactory = new CEntityFactory( szClassname );
	entityFactory.DeriveFromClass( szClassname );
	entityFactory.BeginDataMapDesc( "PickupSchemaPlayerHistory" );
	entityFactory.DefineBoolField( "m_bPickupSchemaWeaponPickedUp", MAX_CUSTOM_WEAPONS );
	entityFactory.EndDataMapDesc();
	entityFactory.Install();
	return entityFactory;
}
//-----------------------------------------------------------------------------
// Purpose: Loads the helper-only gamedata after checking that SourceScramble registered its parser.
//-----------------------------------------------------------------------------
void ApplyClientPatches()
{
	if ( GetFeatureStatus( FeatureType_Native, "MemoryPatch.CreateFromConf" ) != FeatureStatus_Available )
	{
		LogError( "[PICKUPS SCHEMA PATCH] SourceScramble is required for client HUD patches" );
		return;
	}

	// The core config is parsed before SourceScramble may have registered its
	// MemPatches reader. Use a distinct name so SourceMod cannot return that cache.
	GameData gameConfig = new GameData( "pickups_schema_hud" );
	if ( gameConfig == null )
	{
		LogError( "[PICKUPS SCHEMA PATCH] gamedata load failed" );
		return;
	}
	for ( int nPatchIndex = 0; nPatchIndex < sizeof( g_PatchNames ); nPatchIndex++ )
	{
		// CreateFromConf throws on an invalid name; checking for null alone
		// cannot contain that error. Call_Finish traps the callback's exception.
		Call_StartFunction( null, ApplyOneClientPatch );
		Call_PushCell( nPatchIndex );
		Call_PushCell( gameConfig );
		int iError = Call_Finish();
		if ( iError != SP_ERROR_NONE )
		{
			delete g_Patches[nPatchIndex];
			LogError( "[PICKUPS SCHEMA PATCH] %s: native error %d; continuing", g_PatchNames[nPatchIndex], iError );
		}
	}
	delete gameConfig;
}
//-----------------------------------------------------------------------------
// Purpose: Validates and enables one HUD patch inside an isolated native-exception boundary.
//-----------------------------------------------------------------------------
public void ApplyOneClientPatch( int nPatchIndex, GameData gameConfig )
{
	g_Patches[nPatchIndex] = MemoryPatch.CreateFromConf( gameConfig, g_PatchNames[nPatchIndex] );
	if ( g_Patches[nPatchIndex] == null )
	{
		LogError( "[PICKUPS SCHEMA PATCH] %s: not found", g_PatchNames[nPatchIndex] );
		return;
	}
	if ( !g_Patches[nPatchIndex].Validate() )
	{
		LogError( "[PICKUPS SCHEMA PATCH] %s: validation failed", g_PatchNames[nPatchIndex] );
		delete g_Patches[nPatchIndex];
		return;
	}
	if ( !g_Patches[nPatchIndex].Enable() )
	{
		LogError( "[PICKUPS SCHEMA PATCH] %s: enable failed", g_PatchNames[nPatchIndex] );
		delete g_Patches[nPatchIndex];
		return;
	}
	LogMessage( "[PICKUPS SCHEMA PATCH] %s: applied", g_PatchNames[nPatchIndex] );
}
//-----------------------------------------------------------------------------
// Purpose: Reloads the custom icon cache while letting the original command continue.
//-----------------------------------------------------------------------------
public Action OnReloadImages( int iClient, const char[] szCommand, int nArgCount )
{
	ReloadPickupsSchemaHud();
	return Plugin_Continue;
}
//-----------------------------------------------------------------------------
// Purpose: Disables owned patches before releasing the player history factories.
//-----------------------------------------------------------------------------
public void OnPluginEnd()
{
	for ( int nPatchIndex = 0; nPatchIndex < sizeof( g_PatchNames ); nPatchIndex++ )
	{
		if ( g_Patches[nPatchIndex] == null )
		{
			continue;
		}
		g_Patches[nPatchIndex].Disable();
		delete g_Patches[nPatchIndex];
	}
	delete g_BotFactory;
	delete g_PlayerFactory;
}
