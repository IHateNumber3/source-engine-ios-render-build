//========== Copyright © 2008, Valve Corporation, All rights reserved. ========
//
// Purpose:
//
//=============================================================================

#include "cbase.h"
#include "vscript_client.h"
#include "vscript_client_nut.h"
#include "icommandline.h"
#include "tier1/utlbuffer.h"
#include "tier1/fmtstr.h"
#include "filesystem.h"
#include "characterset.h"
#include "isaverestore.h"
#include "gamerules.h"
#include "portal_gamerules.h"

#ifdef _WIN32
//#include "vscript_client_nut.h"
#endif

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
static float Time()
{
	return gpGlobals ? gpGlobals->curtime : 0.0f;
}

static const char *GetMapName()
{
	if ( !engine )
		return "";

	const char *pszLevelName = engine->GetLevelName();
	return pszLevelName ? pszLevelName : "";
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

int GetDeveloperLevel()
{
	return developer.GetInt();
}

bool VScriptClientInit()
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
				ScriptRegisterFunction( g_pScriptVM, GetMapName, "Get the name of the map.");
				ScriptRegisterFunction( g_pScriptVM, Time, "Get the current server time" );
				ScriptRegisterFunction( g_pScriptVM, DoIncludeScript, "Execute a script (internal)" );
				ScriptRegisterFunction( g_pScriptVM, GetDeveloperLevel, "Gets the current developer level." );
				

				// Register entity and game-specific script descriptors before mapspawn.
				g_pScriptVM->RegisterAllClasses();

				if ( PortalGameRules() )
				{
					PortalGameRules()->RegisterScriptFunctions();
				}

				//g_pScriptVM->RegisterInstance( &g_ScriptEntityIterator, "Entities" );

				bool bBootstrapSucceeded = true;
				if ( scriptLanguage == SL_SQUIRREL )
				{
					if ( g_pScriptVM->Run( (const char *)g_Script_vscript_client, "vscript_client.nut" ) == SCRIPT_ERROR )
					{
						Warning( "VScript: failed to initialize vscript_client.nut; skipping mapspawn.\n" );
						bBootstrapSucceeded = false;
					}
				}

				if ( bBootstrapSucceeded && !VScriptRunScript( "mapspawn", false ) )
				{
					Warning( "VScript: failed to execute client mapspawn.nut.\n" );
				}

				VMPROF_SHOW( pszScriptLanguage, "virtual machine startup" );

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

void VScriptClientTerm()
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


class CVScriptGameSystem : public CAutoGameSystemPerFrame
{
public:
	CVScriptGameSystem() : m_bAllowEntityCreationInScripts( false ) {}
	// Inherited from IAutoServerSystem
	virtual void LevelInitPreEntity( void )
	{
		m_bAllowEntityCreationInScripts = true;
		VScriptClientInit();
	}

	virtual void LevelInitPostEntity( void )
	{
		m_bAllowEntityCreationInScripts = false;
	}

	virtual void LevelShutdownPostEntity( void )
	{
		VScriptClientTerm();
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


