//========== Copyright © 2008, Valve Corporation, All rights reserved. ========
//
// Purpose:
//
//=============================================================================

#include "cbase.h"
#include "vscript_server.h"
#include "vscript_server_nut.h"
#include "vscript/vscript_templates.h"
#include "util.h"
#include "icommandline.h"
#include "tier1/utlbuffer.h"
#include "tier1/fmtstr.h"
#include "filesystem.h"
#include "eventqueue.h"
#include "characterset.h"
#include "sceneentity.h"		// for exposing scene precache function
#include "isaverestore.h"
#include "portal2/portal_gamerules.h"
#include "steam/isteamremotestorage.h"
#ifdef _WIN32
//#include "vscript_server_nut.h"
#endif

// Объявляем интерфейс и глобальную машину скриптов, если они не подтянулись
class IScriptVM;
extern IScriptVM *g_pScriptVM;

// Заглушка/объявление класса-обертки KeyValues для скриптов
class CScriptKeyValues;

// --- Хелперы конвертации VScript <-> CBaseEntity ---
inline CBaseEntity *ToEnt( HSCRIPT hScript )
{
	if ( !hScript || !g_pScriptVM )
		return NULL;
	return (CBaseEntity *)g_pScriptVM->GetInstanceValue( hScript, NULL );
}

inline HSCRIPT ToHScript( CBaseEntity *pEnt )
{
	if ( !pEnt || !g_pScriptVM )
		return NULL;
	return pEnt->GetScriptInstance();
}

// --- Объявление внешнего менеджера скриптов ---
extern IScriptManager *scriptmanager;


extern ScriptClassDesc_t * GetScriptDesc( CBaseEntity * );

// #define VMPROFILE 1

#ifdef VMPROFILE

#define VMPROF_START float debugStartTime = Plat_FloatTime();
#define VMPROF_SHOW( funcname, funcdesc  ) DevMsg("***VSCRIPT PROFILE***: %s %s: %6.4f milliseconds\n", (##funcname), (##funcdesc), (Plat_FloatTime() - debugStartTime)*1000.0 );

#else // !VMPROFILE

#define VMPROF_START
#define VMPROF_SHOW

#endif // VMPROFILE


//-----------------------------------------------------------------------------
//
//-----------------------------------------------------------------------------
// Match the original Portal 2 server VScript debugger switch.
ConVar script_connect_debugger_on_mapspawn( "script_connect_debugger_on_mapspawn", "0" );

class CScriptEntityIterator
{
public:
	HSCRIPT First() { return Next(NULL); }

	HSCRIPT Next( HSCRIPT hStartEntity )
	{
		return ToHScript( gEntList.NextEnt( ToEnt( hStartEntity ) ) );
	}

	HSCRIPT CreateByClassname( const char *className )
	{
	if ( !className || !*className )
		return NULL;

		return ToHScript( CreateEntityByName( className ) );
	}

	HSCRIPT FindByClassname( HSCRIPT hStartEntity, const char *szName )
	{
	if ( !szName || !*szName )
		return NULL;

		return ToHScript( gEntList.FindEntityByClassname( ToEnt( hStartEntity ), szName ) );
	}

	HSCRIPT FindByName( HSCRIPT hStartEntity, const char *szName )
	{
	if ( !szName || !*szName )
		return NULL;

		return ToHScript( gEntList.FindEntityByName( ToEnt( hStartEntity ), szName ) );
	}

	HSCRIPT FindInSphere( HSCRIPT hStartEntity, const Vector &vecCenter, float flRadius )
	{
		return ToHScript( gEntList.FindEntityInSphere( ToEnt( hStartEntity ), vecCenter, flRadius ) );
	}

	HSCRIPT FindByTarget( HSCRIPT hStartEntity, const char *szName )
	{
	if ( !szName || !*szName )
		return NULL;

		return ToHScript( gEntList.FindEntityByTarget( ToEnt( hStartEntity ), szName ) );
	}

	HSCRIPT FindByModel( HSCRIPT hStartEntity, const char *szModelName )
	{
	if ( !szModelName || !*szModelName )
		return NULL;

		return ToHScript( gEntList.FindEntityByModel( ToEnt( hStartEntity ), szModelName ) );
	}

	HSCRIPT FindByNameNearest( const char *szName, const Vector &vecSrc, float flRadius )
	{
	if ( !szName || !*szName )
		return NULL;

		return ToHScript( gEntList.FindEntityByNameNearest( szName, vecSrc, flRadius ) );
	}

	HSCRIPT FindByNameWithin( HSCRIPT hStartEntity, const char *szName, const Vector &vecSrc, float flRadius )
	{
	if ( !szName || !*szName )
		return NULL;

		return ToHScript( gEntList.FindEntityByNameWithin( ToEnt( hStartEntity ), szName, vecSrc, flRadius ) );
	}

	HSCRIPT FindByClassnameNearest( const char *szName, const Vector &vecSrc, float flRadius )
	{
	if ( !szName || !*szName )
		return NULL;

		return ToHScript( gEntList.FindEntityByClassnameNearest( szName, vecSrc, flRadius ) );
	}

	HSCRIPT FindByClassnameWithin( HSCRIPT hStartEntity , const char *szName, const Vector &vecSrc, float flRadius )
	{
	if ( !szName || !*szName )
		return NULL;

		return ToHScript( gEntList.FindEntityByClassnameWithin( ToEnt( hStartEntity ), szName, vecSrc, flRadius ) );
	}

private:
} g_ScriptEntityIterator;

BEGIN_SCRIPTDESC_ROOT_NAMED( CScriptEntityIterator, "CEntities", SCRIPT_SINGLETON "The global list of entities" )
	DEFINE_SCRIPTFUNC( First, "Begin an iteration over the list of entities" )
	DEFINE_SCRIPTFUNC( Next, "Continue an iteration over the list of entities, providing reference to a previously found entity" )
	DEFINE_SCRIPTFUNC( CreateByClassname, "Creates an entity by classname" )
	DEFINE_SCRIPTFUNC( FindByClassname, "Find entities by class name. Pass 'null' to start an iteration, or reference to a previously found entity to continue a search"  )
	DEFINE_SCRIPTFUNC( FindByName, "Find entities by name. Pass 'null' to start an iteration, or reference to a previously found entity to continue a search"  )
	DEFINE_SCRIPTFUNC( FindInSphere, "Find entities within a radius. Pass 'null' to start an iteration, or reference to a previously found entity to continue a search"  )
	DEFINE_SCRIPTFUNC( FindByTarget, "Find entities by targetname. Pass 'null' to start an iteration, or reference to a previously found entity to continue a search"  )
	DEFINE_SCRIPTFUNC( FindByModel, "Find entities by model name. Pass 'null' to start an iteration, or reference to a previously found entity to continue a search"  )
	DEFINE_SCRIPTFUNC( FindByNameNearest, "Find entities by name nearest to a point."  )
	DEFINE_SCRIPTFUNC( FindByNameWithin, "Find entities by name within a radius. Pass 'null' to start an iteration, or reference to a previously found entity to continue a search"  )
	DEFINE_SCRIPTFUNC( FindByClassnameNearest, "Find entities by class name nearest to a point."  )
	DEFINE_SCRIPTFUNC( FindByClassnameWithin, "Find entities by class name within a radius. Pass 'null' to start an iteration, or reference to a previously found entity to continue a search"  )
END_SCRIPTDESC();

// ----------------------------------------------------------------------------
// KeyValues access - CBaseEntity::ScriptGetKeyFromModel returns root KeyValues
// ----------------------------------------------------------------------------

BEGIN_SCRIPTDESC_ROOT( CScriptKeyValues, "Wrapper class over KeyValues instance" )
	DEFINE_SCRIPT_CONSTRUCTOR()	
	DEFINE_SCRIPTFUNC_NAMED( ScriptFindKey, "FindKey", "Given a KeyValues object and a key name, find a KeyValues object associated with the key name" );
	DEFINE_SCRIPTFUNC_NAMED( ScriptGetFirstSubKey, "GetFirstSubKey", "Given a KeyValues object, return the first sub key object" );
	DEFINE_SCRIPTFUNC_NAMED( ScriptGetNextKey, "GetNextKey", "Given a KeyValues object, return the next key object in a sub key group" );
	DEFINE_SCRIPTFUNC_NAMED( ScriptGetKeyValueInt, "GetKeyInt", "Given a KeyValues object and a key name, return associated integer value" );
	DEFINE_SCRIPTFUNC_NAMED( ScriptGetKeyValueFloat, "GetKeyFloat", "Given a KeyValues object and a key name, return associated float value" );
	DEFINE_SCRIPTFUNC_NAMED( ScriptGetKeyValueBool, "GetKeyBool", "Given a KeyValues object and a key name, return associated bool value" );
	DEFINE_SCRIPTFUNC_NAMED( ScriptGetKeyValueString, "GetKeyString", "Given a KeyValues object and a key name, return associated string value" );
	DEFINE_SCRIPTFUNC_NAMED( ScriptIsKeyValueEmpty, "IsKeyEmpty", "Given a KeyValues object and a key name, return true if key name has no value" );
	DEFINE_SCRIPTFUNC_NAMED( ScriptReleaseKeyValues, "ReleaseKeyValues", "Given a root KeyValues object, release its contents" );
END_SCRIPTDESC();

HSCRIPT CScriptKeyValues::ScriptFindKey( const char *pszName )
{
	if ( !pszName || !*pszName )
		return NULL;

	if ( !m_pKeyValues || !g_pScriptVM )
		return NULL;

	KeyValues *pKeyValues = m_pKeyValues->FindKey(pszName);
	if ( pKeyValues == NULL )
		return NULL;

	CScriptKeyValues *pScriptKey = new CScriptKeyValues( pKeyValues );

	// UNDONE: who calls ReleaseInstance on this??
	HSCRIPT hScriptInstance = g_pScriptVM->RegisterInstance( pScriptKey );
	if ( !hScriptInstance )
	{
		delete pScriptKey;
		return NULL;
	}
	return hScriptInstance;
}

HSCRIPT CScriptKeyValues::ScriptGetFirstSubKey( void )
{
	if ( !m_pKeyValues || !g_pScriptVM )
		return NULL;

	KeyValues *pKeyValues = m_pKeyValues->GetFirstSubKey();
	if ( pKeyValues == NULL )
		return NULL;

	CScriptKeyValues *pScriptKey = new CScriptKeyValues( pKeyValues );

	// UNDONE: who calls ReleaseInstance on this??
	HSCRIPT hScriptInstance = g_pScriptVM->RegisterInstance( pScriptKey );
	if ( !hScriptInstance )
	{
		delete pScriptKey;
		return NULL;
	}
	return hScriptInstance;
}

HSCRIPT CScriptKeyValues::ScriptGetNextKey( void )
{
	if ( !m_pKeyValues || !g_pScriptVM )
		return NULL;

	KeyValues *pKeyValues = m_pKeyValues->GetNextKey();
	if ( pKeyValues == NULL )
		return NULL;

	CScriptKeyValues *pScriptKey = new CScriptKeyValues( pKeyValues );

	// UNDONE: who calls ReleaseInstance on this??
	HSCRIPT hScriptInstance = g_pScriptVM->RegisterInstance( pScriptKey );
	if ( !hScriptInstance )
	{
		delete pScriptKey;
		return NULL;
	}
	return hScriptInstance;
}

int CScriptKeyValues::ScriptGetKeyValueInt( const char *pszName )
{
	if ( !pszName || !*pszName )
		return 0;

	if ( !m_pKeyValues )
		return 0;

	int i = m_pKeyValues->GetInt( pszName );
	return i;
}

float CScriptKeyValues::ScriptGetKeyValueFloat( const char *pszName )
{
	if ( !pszName || !*pszName )
		return 0.0f;

	if ( !m_pKeyValues )
		return 0.0f;

	float f = m_pKeyValues->GetFloat( pszName );
	return f;
}

const char *CScriptKeyValues::ScriptGetKeyValueString( const char *pszName )
{
	if ( !pszName || !*pszName )
		return "";

	if ( !m_pKeyValues )
		return "";

	const char *psz = m_pKeyValues->GetString( pszName );
	return psz;
}

bool CScriptKeyValues::ScriptIsKeyValueEmpty( const char *pszName )
{
	if ( !m_pKeyValues )
		return true;

	if ( !pszName || !*pszName )
		return true;

	bool b = m_pKeyValues->IsEmpty( pszName );
	return b;
}

bool CScriptKeyValues::ScriptGetKeyValueBool( const char *pszName )
{
	if ( !m_pKeyValues )
		return false;

	if ( !pszName || !*pszName )
		return false;

	bool b = m_pKeyValues->GetBool( pszName );
	return b;
}

void CScriptKeyValues::ScriptReleaseKeyValues( )
{
	if ( m_pKeyValues )
	{
		m_pKeyValues->deleteThis();
		m_pKeyValues = NULL;
	}
}


// constructors
CScriptKeyValues::CScriptKeyValues( KeyValues *pKeyValues )
{
	m_pKeyValues = pKeyValues;
}

// destructor
CScriptKeyValues::~CScriptKeyValues( )
{
	if (m_pKeyValues)
	{
		m_pKeyValues->deleteThis();
	}
	m_pKeyValues = NULL;
}




//-----------------------------------------------------------------------------
//
//-----------------------------------------------------------------------------
static float Time()
{
	return gpGlobals ? gpGlobals->curtime : 0.0f;
}

static float FrameTime()
{
	return gpGlobals ? gpGlobals->frametime : 0.0f;
}

static void SendToConsole( const char *pszCommand )
{
	if ( !pszCommand || !*pszCommand )
		return;

	if ( !engine )
	{
		DevWarning( "Cannot execute VScript console command: engine interface is unavailable.\n" );
		return;
	}

	CBasePlayer *pPlayer = UTIL_GetLocalPlayerOrListenServerHost();
	if ( !pPlayer )
	{
		DevMsg ("Cannot execute \"%s\", no player\n", pszCommand );
		return;
	}

	engine->ClientCommand( pPlayer->edict(), pszCommand );
}

static const char *GetMapName()
{
	return gpGlobals ? STRING( gpGlobals->mapname ) : "";
}

ConVar loopsingleplayermaps( "loopsingleplayermaps", "0", FCVAR_ARCHIVE, "Loop through single-player maps continuously." );

static bool LoopSinglePlayerMaps()
{
	return loopsingleplayermaps.GetBool();
}

static void DoRecordAchievementEvent( const char *pszAchievementname, int iPlayerIndex )
{
	if ( !pszAchievementname || !*pszAchievementname )
	{
		DevWarning( "DoRecordAchievementEvent called without an achievement or stat name!\n" );
		return;
	}

	if ( iPlayerIndex < 0 )
	{
		DevWarning( "DoRecordAchievementEvent called with invalid player index (%s, %d)!\n", pszAchievementname, iPlayerIndex );
		return;
	}

	CBasePlayer *pPlayer = NULL;
	if ( iPlayerIndex > 0 )
	{
		pPlayer = UTIL_PlayerByIndex( iPlayerIndex );
		if ( !pPlayer )
		{
			DevWarning( "DoRecordAchievementEvent called with a player index that does not resolve to a player (%s, %d)!\n", pszAchievementname, iPlayerIndex );
			return;
		}
	}

	UTIL_RecordAchievementEvent( pszAchievementname, pPlayer );
}


static const char *DoUniqueString( const char *pszBase )
{
	pszBase = pszBase ? pszBase : "";

	static char szBuf[512];
	szBuf[0] = 0;
	if ( !g_pScriptVM )
		return szBuf;

	g_pScriptVM->GenerateUniqueKey( pszBase, szBuf, ARRAYSIZE(szBuf) );
	return szBuf;
}

static void DoEntFire( const char *pszTarget, const char *pszAction, const char *pszValue, float delay, HSCRIPT hActivator, HSCRIPT hCaller )
{
	pszTarget = pszTarget ? pszTarget : "";
	pszAction = pszAction ? pszAction : "";
	pszValue = pszValue ? pszValue : "";

	const char *target = "", *action = "Use";
	variant_t value;

	target = STRING( AllocPooledString( pszTarget ) );

	// Don't allow them to run anything on a point_servercommand unless they're the host player. Otherwise they can ent_fire
	// and run any command on the server. Admittedly, they can only do the ent_fire if sv_cheats is on, but 
	// people complained about users resetting the rcon password if the server briefly turned on cheats like this:
	//    give point_servercommand
	//    ent_fire point_servercommand command "rcon_password mynewpassword"
	if ( gpGlobals && gpGlobals->maxClients > 1 && V_stricmp( target, "point_servercommand" ) == 0 )
	{
		return;
	}

	if ( *pszAction )
	{
		action = STRING( AllocPooledString( pszAction ) );
	}
	if ( *pszValue )
	{
		value.SetString( AllocPooledString( pszValue ) );
	}
	if ( delay < 0 )
	{
		delay = 0;
	}

	g_EventQueue.AddEvent( target, action, value, delay, ToEnt(hActivator), ToEnt(hCaller) );
}


bool DoIncludeScript( const char *pszScript, HSCRIPT hScope )
{
	if ( !pszScript || !*pszScript )
	{
		if ( g_pScriptVM )
			g_pScriptVM->RaiseException( "DoIncludeScript requires a script name" );
		return false;
	}

	if ( !g_pScriptVM )
		return false;

	if ( !VScriptRunScript( pszScript, hScope, true ) )
	{
		g_pScriptVM->RaiseException( CFmtStr( "Failed to include script \"%s\"", ( pszScript ) ? pszScript : "unknown" ) );
		return false;
	}
	return true;
}

HSCRIPT CreateProp( const char *pszEntityName, const Vector &vOrigin, const char *pszModelName, int iAnim )
{
	if ( !pszEntityName || !*pszEntityName || !pszModelName || !*pszModelName )
	{
		Warning( "VScript: CreateProp requires a valid entity classname and model name.\n" );
		return NULL;
	}

	CBaseEntity *pEntity = CreateEntityByName( pszEntityName );
	if ( !pEntity )
	{
		Warning( "VScript: CreateProp could not create entity '%s'.\n", pszEntityName ? pszEntityName : "(null)" );
		return NULL;
	}

	CBaseAnimating *pBaseEntity = dynamic_cast<CBaseAnimating *>( pEntity );
	if ( !pBaseEntity )
	{
		Warning( "VScript: entity '%s' is not animating and cannot be used by CreateProp.\n", pszEntityName );
		UTIL_Remove( pEntity );
		return NULL;
	}

	pBaseEntity->SetAbsOrigin( vOrigin );
	pBaseEntity->SetModel( pszModelName );
	pBaseEntity->SetPlaybackRate( 1.0f );

	int iSequence = pBaseEntity->SelectWeightedSequence( (Activity)iAnim );

	if ( iSequence != -1 )
	{
		pBaseEntity->SetSequence( iSequence );
	}

	return ToHScript( pBaseEntity );
}

//--------------------------------------------------------------------------------------------------
// Use an entity's script instance to add an entity IO event (used for firing events on unnamed entities from vscript)
//--------------------------------------------------------------------------------------------------
static void DoEntFireByInstanceHandle( HSCRIPT hTarget, const char *pszAction, const char *pszValue, float delay, HSCRIPT hActivator, HSCRIPT hCaller )
{
	pszAction = pszAction ? pszAction : "";
	pszValue = pszValue ? pszValue : "";

	const char *action = "Use";
	variant_t value;

	if ( *pszAction )
	{
		action = STRING( AllocPooledString( pszAction ) );
	}
	if ( *pszValue )
	{
		value.SetString( AllocPooledString( pszValue ) );
	}
	if ( delay < 0 )
	{
		delay = 0;
	}

	CBaseEntity* pTarget = ToEnt(hTarget);

	if ( !pTarget )
	{
		Warning( "VScript error: DoEntFire was passed an invalid entity instance.\n" );
		return;
	}

	// Match DoEntFire's multiplayer restriction: entity handles must not bypass
	// the point_servercommand protection.
	if ( gpGlobals && gpGlobals->maxClients > 1 &&
		V_stricmp( pTarget->GetClassname(), "point_servercommand" ) == 0 )
	{
		return;
	}

	g_EventQueue.AddEvent( pTarget, action, value, delay, ToEnt(hActivator), ToEnt(hCaller) );
}

static float ScriptTraceLine( const Vector &vecStart, const Vector &vecEnd, HSCRIPT entIgnore )
{
	// UTIL_TraceLine( vecAbsStart, vecAbsEnd, MASK_BLOCKLOS, pLooker, COLLISION_GROUP_NONE, ptr );
	trace_t tr;
	CBaseEntity *pLooker = ToEnt(entIgnore);
	UTIL_TraceLine( vecStart, vecEnd, MASK_NPCWORLDSTATIC, pLooker, COLLISION_GROUP_NONE, &tr);
	if (tr.fractionleftsolid && tr.startsolid)
	{
		return 1.0 - tr.fractionleftsolid;
	}
	else
	{
		return tr.fraction;
	}
}

#if defined( PORTAL2 )

#define LOCAL_MAP_PLAY_ORDER_FILENAME "scripts/vo_progress.txt"

// Persist the order in which community maps have been played. Cave VO scripts
// use this list to avoid repeating map-completion dialogue.
static CUtlVector< PublishedFileId_t > g_vecLocalMapPlayOrder;

static bool LoadLocalMapPlayOrder( void )
{
	if ( !g_pFullFileSystem )
	{
		Warning( "VScript: filesystem is unavailable; cannot load map play order.\\n" );
		return false;
	}

	KeyValues *pKV = new KeyValues( "MapPlayOrder" );
	if ( !pKV->LoadFromFile( g_pFullFileSystem, LOCAL_MAP_PLAY_ORDER_FILENAME, "MOD" ) )
	{
		pKV->deleteThis();
		return false;
	}

	g_vecLocalMapPlayOrder.Purge();
	for ( KeyValues *sub = pKV->GetFirstSubKey(); sub != NULL; sub = sub->GetNextKey() )
	{
		if ( !Q_stricmp( sub->GetName(), "map" ) )
		{
			const PublishedFileId_t mapID = sub->GetUint64();
			if ( mapID != 0 && g_vecLocalMapPlayOrder.Find( mapID ) == g_vecLocalMapPlayOrder.InvalidIndex() )
			{
				g_vecLocalMapPlayOrder.AddToTail( mapID );
			}
		}
		else
		{
			Warning( "VScript: ignoring an invalid entry in the map play-order file.\\n" );
		}
	}

	pKV->deleteThis();
	return true;
}

static bool SaveLocalMapPlayOrder( void )
{
	if ( !g_pFullFileSystem )
	{
		Warning( "VScript: filesystem is unavailable; cannot save map play order.\\n" );
		return false;
	}

	KeyValues *pKV = new KeyValues( "MapPlayOrder" );
	KeyValues *pSubKeyTemplate = new KeyValues( "Map" );
	pSubKeyTemplate->SetUint64( "map", 0 );

	for ( int i = 0; i < g_vecLocalMapPlayOrder.Count(); ++i )
	{
		KeyValues *pNewKey = pSubKeyTemplate->MakeCopy();
		pNewKey->SetUint64( "map", g_vecLocalMapPlayOrder[i] );
		pKV->AddSubKey( pNewKey );
		pKV->ElideSubKey( pNewKey );
	}

	const bool bSaved = pKV->SaveToFile( g_pFullFileSystem, LOCAL_MAP_PLAY_ORDER_FILENAME, "MOD" );
	pSubKeyTemplate->deleteThis();
	pKV->deleteThis();

	if ( !bSaved )
	{
		Warning( "VScript: failed to save the map play-order file.\\n" );
	}
	return bSaved;
}

static int GetLocalMapIndexByPublishedFileID( PublishedFileId_t unFileID )
{
	const int nIndex = g_vecLocalMapPlayOrder.Find( unFileID );
	return nIndex == g_vecLocalMapPlayOrder.InvalidIndex() ? -1 : nIndex;
}

static bool SetLocalMapPlayed( PublishedFileId_t unFileID )
{
	if ( unFileID == 0 || GetLocalMapIndexByPublishedFileID( unFileID ) != -1 )
	{
		return false;
	}

	g_vecLocalMapPlayOrder.AddToTail( unFileID );
	if ( !SaveLocalMapPlayOrder() )
	{
		g_vecLocalMapPlayOrder.Remove( g_vecLocalMapPlayOrder.Count() - 1 );
		return false;
	}
	return true;
}

static void SetDucking( const char *pszLayerName, const char *pszMixGroupName, float factor )
{
	if ( !pszLayerName || !*pszLayerName || !pszMixGroupName || !*pszMixGroupName )
	{
		Warning( "VScript: SetDucking requires a mix layer and mix group name.\n" );
		return;
	}

	CReliableBroadcastRecipientFilter filter;
	UserMessageBegin( filter, "SetMixLayerTriggerFactor" );
		WRITE_STRING( pszLayerName );
		WRITE_STRING( pszMixGroupName );
		WRITE_FLOAT( factor );
	MessageEnd();
}
#endif

int GetDeveloperLevel()
{
	return developer.GetInt();
}

bool VScriptServerInit()
{
	VMPROF_START

	if( scriptmanager != NULL )
	{
		ScriptLanguage_t scriptLanguage = SL_DEFAULT;

		char const *pszScriptLanguage = "default";
		if ( CommandLine()->CheckParm( "-scriptlang", &pszScriptLanguage ) )
		{
			if( !Q_stricmp(pszScriptLanguage, "squirrel") )
			{
				scriptLanguage = SL_SQUIRREL;
			}
			else
			{
				DevWarning("-scriptlang '%s' is not available in this iOS VScript build; use 'squirrel'. virtual machine did NOT start.\n", pszScriptLanguage );
				scriptLanguage = SL_NONE;
			}

		}
		if( scriptLanguage != SL_NONE )
		{
			if ( g_pScriptVM == NULL )
				g_pScriptVM = scriptmanager->CreateVM( scriptLanguage );

			if( g_pScriptVM )
			{
				Log_Msg( LOG_VScript, "VSCRIPT: Started VScript virtual machine using script language '%s'\n", g_pScriptVM->GetLanguageName() );
				ScriptRegisterFunctionNamed( g_pScriptVM, UTIL_ShowMessageAll, "ShowMessage", "Print a hud message on all clients" );

				ScriptRegisterFunction( g_pScriptVM, SendToConsole, "Send a string to the console as a command" );
				ScriptRegisterFunction( g_pScriptVM, GetMapName, "Get the name of the map.");
				ScriptRegisterFunction( g_pScriptVM, LoopSinglePlayerMaps, "Run the single player maps in a continuous loop." );
				ScriptRegisterFunctionNamed( g_pScriptVM, DoRecordAchievementEvent, "RecordAchievementEvent", "Records achievement event or progress." );
				ScriptRegisterFunctionNamed( g_pScriptVM, ScriptTraceLine, "TraceLine", "given 2 points & ent to ignore, return fraction along line that hits world or models" );

				ScriptRegisterFunction( g_pScriptVM, Time, "Get the current server time" );
				ScriptRegisterFunction( g_pScriptVM, FrameTime, "Get the time spent on the server in the last frame" );
				ScriptRegisterFunction( g_pScriptVM, DoEntFire, SCRIPT_ALIAS( "EntFire", "Generate and entity i/o event" ) );
				ScriptRegisterFunctionNamed( g_pScriptVM, DoEntFireByInstanceHandle, "EntFireByHandle", "Generate and entity i/o event. First parameter is an entity instance." );
				ScriptRegisterFunction( g_pScriptVM, DoUniqueString, SCRIPT_ALIAS( "UniqueString", "Generate a string guaranteed to be unique across the life of the script VM, with an optional root string. Useful for adding data to tables when not sure what keys are already in use in that table." ) );
				HSCRIPT ScriptCreateSceneEntity( const char *pszSceneName );
				ScriptRegisterFunctionNamed( g_pScriptVM, ScriptCreateSceneEntity, "CreateSceneEntity", "Create a scene entity to play the specified scene." );
				ScriptRegisterFunctionNamed( g_pScriptVM, NDebugOverlay::Box, "DebugDrawBox", "Draw a debug overlay box" );
				ScriptRegisterFunctionNamed( g_pScriptVM, NDebugOverlay::Line, "DebugDrawLine", "Draw a debug overlay box" );
				ScriptRegisterFunction( g_pScriptVM, DoIncludeScript, "Execute a script (internal)" );
				ScriptRegisterFunction( g_pScriptVM, CreateProp, "Create a physics prop" );
				ScriptRegisterFunction( g_pScriptVM, GetDeveloperLevel, "Gets the current developer level." );
#if defined( PORTAL2 )
				ScriptRegisterFunction( g_pScriptVM, SetDucking, "Sets the level of an audio ducking channel." );
#endif

				
				// Register entity script descriptors before game-specific functions and mapspawn.
				g_pScriptVM->RegisterAllClasses();

				if ( PortalGameRules() )
                {
                    static_cast<CPortalGameRules*>(PortalGameRules())->RegisterScriptFunctions();
                }


				bool bBootstrapSucceeded = true;
				if ( !g_pScriptVM->RegisterInstance( &g_ScriptEntityIterator, "Entities" ) )
				{
					Warning( "VScript: failed to register the global Entities iterator; skipping mapspawn.\n" );
					bBootstrapSucceeded = false;
				}
				if ( scriptLanguage == SL_SQUIRREL )
				{
					if ( g_pScriptVM->Run( (const char *)g_Script_vscript_server, "vscript_server.nut" ) == SCRIPT_ERROR )
					{
						Warning( "VScript: failed to initialize vscript_server.nut; skipping mapspawn.\n" );
						bBootstrapSucceeded = false;
					}
				}

				if ( bBootstrapSucceeded && !VScriptRunScript( "mapspawn", false ) )
				{
					Warning( "VScript: failed to execute server mapspawn.nut.\n" );
				}

				if ( bBootstrapSucceeded && script_connect_debugger_on_mapspawn.GetBool() )
				{
					g_pScriptVM->ConnectDebugger();
				}

				VMPROF_SHOW( pszScriptLanguage, "virtual machine startup" );

#if defined( PORTAL2 )
				// The play-order file is optional on first launch.
				if ( !LoadLocalMapPlayOrder() )
				{
					g_vecLocalMapPlayOrder.Purge();
				}
#endif

				return true;
			}
			else
			{
				DevWarning("VM Did not start!\n");
			}
		}
	}
	else
	{
		Log_Msg( LOG_VScript, "\nVSCRIPT: Scripting is disabled.\n" );
	}
	g_pScriptVM = NULL;
	return false;
}

void VScriptServerTerm()
{
	if ( g_pScriptVM )
	{
		if ( scriptmanager )
		{
			scriptmanager->DestroyVM( g_pScriptVM );
		}
		g_pScriptVM = NULL;
	}
}


bool VScriptServerReplaceClosures( const char *pszScriptName, HSCRIPT hScope, bool bWarnMissing )
{
	if ( !g_pScriptVM )
	{
		return false;
	}

	HSCRIPT hReplaceClosuresFunc = g_pScriptVM->LookupFunction( "__ReplaceClosures" );
	if ( !hReplaceClosuresFunc )
	{
		return false;
	}

	HSCRIPT hNewScript = VScriptCompileScript( pszScriptName, bWarnMissing );
	if ( !hNewScript )
	{
		g_pScriptVM->ReleaseFunction( hReplaceClosuresFunc );
		return false;
	}

	const ScriptStatus_t status = g_pScriptVM->Call( hReplaceClosuresFunc, NULL, true, NULL, hNewScript, hScope );
	g_pScriptVM->ReleaseScript( hNewScript );
	g_pScriptVM->ReleaseFunction( hReplaceClosuresFunc );
	return status != SCRIPT_ERROR;
}
CON_COMMAND( script_reload_code, "Execute a vscript file, replacing existing functions with the functions in the run script" )
{
	if ( !*args[1] )
	{
		Log_Warning( LOG_VScript, "No script specified\n" );
		return;
	}

	if ( !g_pScriptVM )
	{
		Log_Warning( LOG_VScript, "Scripting disabled or no server running\n" );
		return;
	}

	if ( !VScriptServerReplaceClosures( args[1], NULL, true ) )
	{
		Warning( "VScript: failed to reload script '%s'.\n", args[1] );
	}
}

CON_COMMAND( script_reload_entity_code, "Execute all of this entity's VScripts, replacing existing functions with the functions in the run scripts" )
{
	extern CBaseEntity *GetNextCommandEntity( CBasePlayer *pPlayer, const char *name, CBaseEntity *ent );

	const char *pszTarget = "";
	if ( *args[1] )
	{
		pszTarget = args[1];
	}

	if ( !g_pScriptVM )
	{
		Log_Warning( LOG_VScript, "Scripting disabled or no server running\n" );
		return;
	}

	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	if ( !pPlayer )
		return;

	CBaseEntity *pEntity = NULL;
	while ( (pEntity = GetNextCommandEntity( pPlayer, pszTarget, pEntity )) != NULL )
	{
		if ( pEntity->m_ScriptScope.IsInitialized() && pEntity->m_iszVScripts != NULL_STRING )
		{
			char szScriptsList[255];
			const char *pszEntityScripts = STRING( pEntity->m_iszVScripts );
			if ( V_strlen( pszEntityScripts ) >= sizeof( szScriptsList ) )
			{
				Warning( "VScript: entity script list is too long; skipping reload.\n" );
				continue;
			}
			Q_strncpy( szScriptsList, pszEntityScripts, sizeof( szScriptsList ) );
			CUtlStringList szScripts;
			V_SplitString( szScriptsList, " ", szScripts);

			for( int i = 0 ; i < szScripts.Count() ; i++ )
			{
				if ( szScripts[i] && *szScripts[i] &&
					!VScriptServerReplaceClosures( szScripts[i], pEntity->m_ScriptScope, true ) )
				{
					Warning( "VScript: failed to reload entity script '%s'.\n", szScripts[i] );
				}
			}
		}
	}
}

CON_COMMAND( script_reload_think, "Execute an activation script, replacing existing functions with the functions in the run script" )
{
	extern CBaseEntity *GetNextCommandEntity( CBasePlayer *pPlayer, const char *name, CBaseEntity *ent );

	const char *pszTarget = "";
	if ( *args[1] )
	{
		pszTarget = args[1];
	}

	if ( !g_pScriptVM )
	{
		Log_Warning( LOG_VScript, "Scripting disabled or no server running\n" );
		return;
	}

	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	if ( !pPlayer )
		return;

	CBaseEntity *pEntity = NULL;
	while ( (pEntity = GetNextCommandEntity( pPlayer, pszTarget, pEntity )) != NULL )
	{
		if ( pEntity->m_ScriptScope.IsInitialized() && pEntity->m_iszScriptThinkFunction != NULL_STRING )
		{
			if ( !VScriptServerReplaceClosures( STRING(pEntity->m_iszScriptThinkFunction), pEntity->m_ScriptScope, true ) )
			{
				Warning( "VScript: failed to reload entity think script '%s'.\n",
					STRING(pEntity->m_iszScriptThinkFunction) );
			}
		}
	}
}

class CVScriptGameSystem : public CAutoGameSystemPerFrame
{
public:
	CVScriptGameSystem() : m_bAllowEntityCreationInScripts( false ) {}
	// Inherited from IAutoServerSystem
	virtual void LevelInitPreEntity( void )
	{
		m_bAllowEntityCreationInScripts = true;
		VScriptServerInit();
	}

	virtual void LevelInitPostEntity( void )
	{
		m_bAllowEntityCreationInScripts = false;
	}

	virtual void LevelShutdownPostEntity( void )
	{
		VScriptServerTerm();
	}

	virtual void FrameUpdatePostEntityThink() 
	{ 
		if ( g_pScriptVM && gpGlobals )
			g_pScriptVM->Frame( gpGlobals->frametime );
	}

	bool m_bAllowEntityCreationInScripts;
};

CVScriptGameSystem g_VScriptGameSystem;

bool IsEntityCreationAllowedInScripts( void )
{
	return g_VScriptGameSystem.m_bAllowEntityCreationInScripts;
}

static short VSCRIPT_SERVER_SAVE_RESTORE_VERSION = 2;


//-----------------------------------------------------------------------------

class CVScriptSaveRestoreBlockHandler : public CDefSaveRestoreBlockHandler
{
public:
	CVScriptSaveRestoreBlockHandler() :
		m_InstanceMap( DefLessFunc(const char *) )
	{
	}
	const char *GetBlockName()
	{
		return "VScriptServer";
	}

	//---------------------------------

	void Save( ISave *pSave )
	{
		pSave->StartBlock();

		int temp = g_pScriptVM != NULL;
		pSave->WriteInt( &temp );
		if ( g_pScriptVM )
		{
			temp = g_pScriptVM->GetLanguage();
			pSave->WriteInt( &temp );
			CUtlBuffer buffer;
			g_pScriptVM->WriteState( &buffer );
			temp = buffer.TellPut();
			pSave->WriteInt( &temp );
			if ( temp > 0 )
			{
				pSave->WriteData( (const char *)buffer.Base(), temp );
			}
		}

		pSave->EndBlock();
	}

	//---------------------------------

	void WriteSaveHeaders( ISave *pSave )
	{
		pSave->WriteShort( &VSCRIPT_SERVER_SAVE_RESTORE_VERSION );
	}

	//---------------------------------

	void ReadRestoreHeaders( IRestore *pRestore )
	{
		// No reason why any future version shouldn't try to retain backward compatability. The default here is to not do so.
		short version;
		pRestore->ReadShort( &version );
		m_fDoLoad = ( version == VSCRIPT_SERVER_SAVE_RESTORE_VERSION );
	}

	//---------------------------------

	void Restore( IRestore *pRestore, bool createPlayers )
	{
		if ( !m_fDoLoad && g_pScriptVM )
		{
			return;
		}
		if ( g_pScriptVM )
		{
			CBaseEntity *pEnt = gEntList.FirstEnt();
			while ( pEnt )
			{
				if ( pEnt->m_iszScriptId != NULL_STRING )
				{
					g_pScriptVM->RegisterClass( pEnt->GetScriptDesc() );
					m_InstanceMap.Insert( STRING( pEnt->m_iszScriptId ), pEnt );
				}
				pEnt = gEntList.NextEnt( pEnt );
			}
		}

		pRestore->StartBlock();
		const bool bSavedVM = ( pRestore->ReadInt() != 0 );
		if ( bSavedVM )
		{
			const int nSavedLanguage = pRestore->ReadInt();
			const int nBytes = pRestore->ReadInt();
			if ( nBytes > 0 )
			{
				CUtlBuffer buffer;
				buffer.EnsureCapacity( nBytes );
				pRestore->ReadData( (char *)buffer.AccessForDirectRead( nBytes ), nBytes, 0 );
				if ( g_pScriptVM && nSavedLanguage == g_pScriptVM->GetLanguage() )
				{
					g_pScriptVM->ReadState( &buffer );
				}
			}
		}
		pRestore->EndBlock();
	}

	void PostRestore( void )
	{
		if ( !g_pScriptVM )
		{
			m_InstanceMap.Purge();
			return;
		}

		for ( int i = m_InstanceMap.FirstInorder(); i != m_InstanceMap.InvalidIndex(); i = m_InstanceMap.NextInorder( i ) )
		{
			CBaseEntity *pEnt = m_InstanceMap[i];
			if ( !pEnt )
				continue;

			if ( pEnt->m_hScriptInstance )
			{
				ScriptVariant_t variant;
				if ( g_pScriptVM->GetValue( STRING(pEnt->m_iszScriptId), &variant ) && variant.m_type == FIELD_HSCRIPT )
				{
					pEnt->m_ScriptScope.Init( variant.m_hScript, false );
					pEnt->RunPrecacheScripts();
				}
			}
			else
			{
				// Script system probably has no internal references
				pEnt->m_iszScriptId = NULL_STRING;
			}
		}
		m_InstanceMap.Purge();
	}


	CUtlMap<const char *, CBaseEntity *> m_InstanceMap;

private:
	bool m_fDoLoad;
};

//-----------------------------------------------------------------------------

CVScriptSaveRestoreBlockHandler g_VScriptSaveRestoreBlockHandler;

//-------------------------------------

ISaveRestoreBlockHandler *GetVScriptSaveRestoreBlockHandler()
{
	return &g_VScriptSaveRestoreBlockHandler;
}

//-----------------------------------------------------------------------------

bool CBaseEntityScriptInstanceHelper::ToString( void *p, char *pBuf, int bufSize )	
{
	if ( !pBuf || bufSize <= 0 )
		return false;

	CBaseEntity *pEntity = (CBaseEntity *)p;
	if ( !pEntity )
	{
		V_strncpy( pBuf, "(null entity)", bufSize );
		return true;
	}

	if ( pEntity->GetEntityName() != NULL_STRING )
	{
		V_snprintf( pBuf, bufSize, "([%d] %s: %s)", pEntity->entindex(), STRING(pEntity->m_iClassname), STRING( pEntity->GetEntityName() ) );
	}
	else
	{
		V_snprintf( pBuf, bufSize, "([%d] %s)", pEntity->entindex(), STRING(pEntity->m_iClassname) );
	}
	return true; 
}

void *CBaseEntityScriptInstanceHelper::BindOnRead( HSCRIPT hInstance, void *pOld, const char *pszId )
{
	if ( !pszId || !*pszId || !hInstance )
		return NULL;

	int iEntity = g_VScriptSaveRestoreBlockHandler.m_InstanceMap.Find( pszId );
	if ( iEntity != g_VScriptSaveRestoreBlockHandler.m_InstanceMap.InvalidIndex() )
	{
		CBaseEntity *pEnt = g_VScriptSaveRestoreBlockHandler.m_InstanceMap[iEntity];
		if ( !pEnt )
			return NULL;
		pEnt->m_hScriptInstance = hInstance;
		return pEnt;
	}
	return NULL;
}


CBaseEntityScriptInstanceHelper g_BaseEntityScriptInstanceHelper;


