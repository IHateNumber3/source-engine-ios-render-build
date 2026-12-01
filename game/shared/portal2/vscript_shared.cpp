//========== Copyright © 2008, Valve Corporation, All rights reserved. ========
//
// Purpose:
//
//=============================================================================

#include "cbase.h"
#include "vscript_shared.h"
#include "icommandline.h"
#include "tier1/utlbuffer.h"
#include "tier1/fmtstr.h"
#include "filesystem.h"
#include "characterset.h"
#include "isaverestore.h"
#include "gamerules.h"

// CON_COMMAND_SHARED isn't a stock macro in this SDK -- client and server
// build into separate dylibs on this engine, so there's no symbol clash
// to guard against; it can just alias the normal CON_COMMAND.
#ifndef CON_COMMAND_SHARED
#define CON_COMMAND_SHARED( name, description ) CON_COMMAND( name, description )
#endif

IScriptVM * g_pScriptVM;
extern ScriptClassDesc_t * GetScriptDesc( CBaseEntity * );

DEFINE_LOGGING_CHANNEL_NO_TAGS( LOG_VScript, "VScript", LCF_CONSOLE_ONLY, LS_WARNING );

// #define VMPROFILE 1

#ifdef VMPROFILE

#define VMPROF_START float debugStartTime = Plat_FloatTime();
#define VMPROF_SHOW( funcname, funcdesc  ) DevMsg("***VSCRIPT PROFILE***: %s %s: %6.4f milliseconds\n", (##funcname), (##funcdesc), (Plat_FloatTime() - debugStartTime)*1000.0 );

#else // !VMPROFILE

#define VMPROF_START
#define VMPROF_SHOW

#endif // VMPROFILE



HSCRIPT VScriptCompileScript( const char *pszScriptName, bool bWarnMissing )
{
	if ( !g_pScriptVM )
		return NULL;

	if ( !pszScriptName || !*pszScriptName )
	{
		if ( bWarnMissing )
			Log_Warning( LOG_VScript, "Cannot compile script: invalid script name\n" );
		return NULL;
	}

	static const char *pszExtensions[] =
	{
		"",		// SL_NONE
		".gm",	// SL_GAMEMONKEY
		".nut",	// SL_SQUIRREL
		".lua", // SL_LUA
		".py",  // SL_PYTHON
	};

	const int nLanguage = (int)g_pScriptVM->GetLanguage();
	if ( nLanguage <= 0 || nLanguage >= ARRAYSIZE( pszExtensions ) )
	{
		Log_Warning( LOG_VScript, "Cannot compile script: unsupported VM language (%d)\n", nLanguage );
		return NULL;
	}

	const char *pszVMExtension = pszExtensions[nLanguage];
	const char *pszIncomingExtension = V_strrchr( pszScriptName , '.' );
	if ( pszIncomingExtension && V_strcmp( pszIncomingExtension, pszVMExtension ) != 0 )
	{
		Log_Warning( LOG_VScript, "Script file type does not match VM type\n" );
		return NULL;
	}

	CFmtStr scriptPath;
	if ( pszIncomingExtension )
	{
		scriptPath.sprintf( "scripts/vscripts/%s", pszScriptName );
	}
	else
	{	
		scriptPath.sprintf( "scripts/vscripts/%s%s", pszScriptName,  pszVMExtension );
	}

	if ( !filesystem )
	{
		Log_Warning( LOG_VScript, "Cannot compile script: filesystem interface is unavailable\n" );
		return NULL;
	}

	const char *pBase;
	CUtlBuffer bufferScript;

	if ( g_pScriptVM->GetLanguage() == SL_PYTHON )
	{
		// python auto-loads raw or precompiled modules - don't load data here
		pBase = NULL;
	}
	else
	{
		bool bResult = filesystem->ReadFile( scriptPath, "GAME", bufferScript );

		if( !bResult )
		{
			if ( bWarnMissing )
				Log_Warning( LOG_VScript, "Script not found (%s)\n", scriptPath.operator const char *() );
			return NULL;
		}

		pBase = (const char *) bufferScript.Base();

		if ( !pBase || !*pBase )
		{
			if ( bWarnMissing )
				Log_Warning( LOG_VScript, "Script file is empty (%s)\n", scriptPath.operator const char *() );
			return NULL;
		}
	}


	const char *pszFilename = V_strrchr( scriptPath, '/' );
	pszFilename++;
	HSCRIPT hScript = g_pScriptVM->CompileScript( pBase, pszFilename );
	if ( !hScript && bWarnMissing )
	{
		Log_Warning( LOG_VScript, "FAILED to compile script file named %s\n", scriptPath.operator const char *() );
	}
	return hScript;
}

static int g_ScriptServerRunScriptDepth;

bool VScriptRunScript( const char *pszScriptName, HSCRIPT hScope, bool bWarnMissing )
{
	if ( !g_pScriptVM )
	{
		return false;
	}

	if ( !pszScriptName || !*pszScriptName )
	{
		Log_Warning( LOG_VScript, "Cannot run script: NULL script name\n" );
		return false;
	}

	// Prevent infinite recursion in VM
	if ( g_ScriptServerRunScriptDepth >= 16 )
	{
		Log_Warning( LOG_VScript, "IncludeScript stack overflow (maximum depth: 16)\n" );
		return false;
	}

	g_ScriptServerRunScriptDepth++;
	HSCRIPT	hScript = VScriptCompileScript( pszScriptName, bWarnMissing );
	bool bSuccess = false;
	if ( hScript )
	{
#ifdef GAME_DLL
		if ( gpGlobals && gpGlobals->maxClients == 1 )
		{
			CBaseEntity *pPlayer = UTIL_GetLocalPlayer();
			if ( pPlayer )
			{
				g_pScriptVM->SetValue( "player", pPlayer->GetScriptInstance() );
			}
		}
#endif
		bSuccess = ( g_pScriptVM->Run( hScript, hScope ) != SCRIPT_ERROR );
		if ( !bSuccess )
		{
			Log_Warning( LOG_VScript, "Error running script named %s\n", pszScriptName );
			// Runtime script errors are recoverable; keep debug builds running.
		}
		g_pScriptVM->ReleaseScript( hScript );
	}
	g_ScriptServerRunScriptDepth--;
	return bSuccess;
}

#ifdef CLIENT_DLL
CON_COMMAND( script_client, "Run the text as a script" )
#else
CON_COMMAND( script, "Run the text as a script" )
#endif
{
	if ( !*args[1] )
	{
		Log_Warning( LOG_VScript, "No function name specified\n" );
		return;
	}

	if ( !g_pScriptVM )
	{
		Log_Warning( LOG_VScript, "Scripting disabled or no server running\n" );
		return;
	}

	const char *pszScript = args.GetCommandString();

#ifdef CLIENT_DLL
	pszScript += 13;
#else
	pszScript += 6;
#endif
	
	while ( *pszScript == ' ' )
	{
		pszScript++;
	}

	if ( !*pszScript )
	{
		return;
	}

	if ( *pszScript != '\"' )
	{
		if ( g_pScriptVM->Run( pszScript ) == SCRIPT_ERROR )
			Log_Warning( LOG_VScript, "Failed to execute console script command\n" );
	}
	else
	{
		pszScript++;
		const char *pszEndQuote = pszScript;
		while ( *pszEndQuote && *pszEndQuote != '\"' )
		{
			pszEndQuote++;
		}
		if ( !*pszEndQuote )
		{
			Log_Warning( LOG_VScript, "Unterminated quoted script command\n" );
			return;
		}
		*((char *)pszEndQuote) = 0;
		if ( g_pScriptVM->Run( pszScript ) == SCRIPT_ERROR )
			Log_Warning( LOG_VScript, "Failed to execute quoted console script command\n" );
		*((char *)pszEndQuote) = '\"';
	}
}


CON_COMMAND_SHARED( script_execute, "Run a vscript file" )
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

	VScriptRunScript( args[1], true );
}

CON_COMMAND_SHARED( script_debug, "Connect the vscript VM to the script debugger" )
{
	if ( !g_pScriptVM )
	{
		Log_Warning( LOG_VScript, "Scripting disabled or no server running\n" );
		return;
	}
	g_pScriptVM->ConnectDebugger();
}

CON_COMMAND_SHARED( script_help, "Output help for script functions, optionally with a search string" )
{
	if ( !g_pScriptVM )
	{
		Log_Warning( LOG_VScript, "Scripting disabled or no server running\n" );
		return;
	}
	const char *pszArg1 = "*";
	if ( *args[1] )
	{
		pszArg1 = args[1];
	}

	HSCRIPT hPrintHelp = g_pScriptVM->LookupFunction( "PrintHelp" );
	if ( !hPrintHelp )
	{
		Log_Warning( LOG_VScript, "VScript PrintHelp function is unavailable\n" );
		return;
	}

	const ScriptStatus_t status = g_pScriptVM->Call( hPrintHelp, NULL, true, NULL, pszArg1 );
	g_pScriptVM->ReleaseFunction( hPrintHelp );
	if ( status == SCRIPT_ERROR )
	{
		Log_Warning( LOG_VScript, "Failed to execute VScript PrintHelp command\n" );
	}
}

CON_COMMAND_SHARED( script_dump_all, "Dump the state of the VM to the console" )
{
	if ( !g_pScriptVM )
	{
		Log_Warning( LOG_VScript, "Scripting disabled or no server running\n" );
		return;
	}
	g_pScriptVM->DumpState();
}
