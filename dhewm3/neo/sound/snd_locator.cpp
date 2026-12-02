/*
===========================================================================

dhewm3 sound system service locator. See snd_locator.h.

===========================================================================
*/

#include "sys/platform.h"
#include "framework/Common.h"
#include "framework/CVarSystem.h"

#include "sound/snd_local.h"		// soundSystemLocal: the OpenAL provider
#ifdef WWISE_ENABLED
#include "sound/snd_wwise.h"		// soundSystemWwise: the Wwise provider
#endif
#include "sound/snd_locator.h"
#include "framework/CmdSystem.h"
#include "framework/DeclManager.h"
#include "framework/KeyInput.h"
#include "framework/Session_local.h"	// sessLocal.SaveGame: reports whether the save worked
#include "sys/sys_public.h"
#ifdef _WIN32
#include "sys/win32/win_local.h"		// CreateProcess
#endif

// the command line split at each '+' (Common.cpp); its count is reset after start-up
// (ClearCommandLine), so Init keeps the arguments the engine switch passes on
extern int			com_numConsoleLines;
extern idCmdArgs	com_consoleLines[];
static idStr		relaunchArgs;

static bool switchKeyChecked = false;

static idCVar s_backend( "s_backend", "openal", CVAR_SOUND | CVAR_ARCHIVE | CVAR_NOCHEAT,
	"sound system provider, read at start-up: openal (default) or wwise (needs a build with WWISE_ROOT)" );

static const char * providerName = "openal";

/*
================
SwitchBackend_f

Engine switch (PROJECT_NOTES.md section 8.9, D-072): saves to the slot BackendSwitch,
starts dhewm3 again with the other sound engine and that save, then quits this game.
The new process gets the original command line minus the arguments that would start
something else (s_backend, map, devmap, loadGame, exec, disconnect).
================
*/
static const char *SWITCH_SAVE = "BackendSwitch";

static bool DropStartupLine( const idCmdArgs &line ) {
	if ( line.Argc() == 0 ) {
		return true;
	}
	const char *cmd = line.Argv( 0 );
	if ( !idStr::Icmp( cmd, "map" ) || !idStr::Icmp( cmd, "devmap" ) || !idStr::Icmp( cmd, "loadGame" )
		|| !idStr::Icmp( cmd, "exec" ) || !idStr::Icmp( cmd, "disconnect" ) ) {
		return true;
	}
	if ( !idStr::Icmpn( cmd, "set", 3 ) && line.Argc() > 1 && !idStr::Icmp( line.Argv( 1 ), "s_backend" ) ) {
		return true;
	}
	return false;
}

static void SwitchBackend_f( const idCmdArgs &args ) {
	const bool toWwise = idStr::Icmp( idSoundSystemLocator::ProviderName(), "wwise" ) != 0;
	const char *other = toWwise ? "wwise" : "openal";
#ifndef WWISE_ENABLED
	if ( toWwise ) {
		common->Printf( "s_switchBackend: this build has no Wwise (configure with WWISE_ROOT)\n" );
		return;
	}
#endif
#ifndef _WIN32
	common->Printf( "s_switchBackend: only on Windows (D-018)\n" );
	return;
#else
	idStr exePath;
	if ( !Sys_GetPath( PATH_EXE, exePath ) ) {
		common->Printf( "s_switchBackend: cannot find the path of dhewm3.exe\n" );
		return;
	}
	// the save prints why it refuses (no game, net play, dead, disk space)
	if ( !sessLocal.SaveGame( SWITCH_SAVE ) ) {
		common->Printf( "s_switchBackend: the game could not be saved, the engine was not switched\n" );
		return;
	}

	idStr cmdLine = va( "\"%s\"%s +set s_backend %s +loadGame %s", exePath.c_str(), relaunchArgs.c_str(), other, SWITCH_SAVE );

	STARTUPINFOA si;
	PROCESS_INFORMATION pi;
	memset( &si, 0, sizeof( si ) );
	si.cb = sizeof( si );
	memset( &pi, 0, sizeof( pi ) );
	char *buffer = (char *)Mem_Alloc( cmdLine.Length() + 1 );
	idStr::Copynz( buffer, cmdLine.c_str(), cmdLine.Length() + 1 );
	const BOOL started = CreateProcessA( exePath.c_str(), buffer, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi );
	Mem_Free( buffer );
	if ( !started ) {
		common->Printf( "s_switchBackend: could not start dhewm3 again (error %lu); still on %s\n",
			(unsigned long)GetLastError(), idSoundSystemLocator::ProviderName() );
		return;
	}
	CloseHandle( pi.hThread );
	CloseHandle( pi.hProcess );

	common->Printf( "s_switchBackend: saved as %s, restarting with %s\n", SWITCH_SAVE, other );
	s_backend.SetString( other );		// the config written at quit keeps the new engine
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "quit\n" );
#endif
}

void idSoundSystemLocator::BindSwitchKey( void ) {
	if ( switchKeyChecked ) {
		return;
	}
	switchKeyChecked = true;
	const char *binding = idKeyInput::GetBinding( K_F8 );
	if ( binding == NULL || binding[0] == '\0' ) {
		idKeyInput::SetBinding( K_F8, "s_switchBackend" );
		common->Printf( "F8 bound to s_switchBackend (switch the sound engine at the same point, section 8.9)\n" );
	}
}

const char * idSoundSystemLocator::EngineLabel( void ) {
	return idStr::Icmp( providerName, "wwise" ) == 0 ? "Sound engine: Wwise" : "Sound engine: OpenAL";
}

/*
================
TestLength_f

s_testLength <shader> [diversity] [channel]: starts the shader on a spare emitter of the playing
world through the active sound engine, prints the length StartSound returns (what the game times
chains and script waits with, D-079) and stops it again. Same command under both engines.
================
*/
static void TestLength_f( const idCmdArgs &args ) {
	idSoundWorld *world = soundSystem->GetPlayingSoundWorld();
	if ( args.Argc() < 2 || world == NULL ) {
		common->Printf( "usage: s_testLength <shader> [diversity 0..1] [channel] (needs a playing sound world)\n" );
		return;
	}
	const idSoundShader *shader = declManager->FindSound( args.Argv( 1 ), false );
	if ( shader == NULL ) {
		common->Printf( "s_testLength: no sound shader %s\n", args.Argv( 1 ) );
		return;
	}
	const float diversity = args.Argc() > 2 ? (float)atof( args.Argv( 2 ) ) : 0.0f;
	const int channel = args.Argc() > 3 ? atoi( args.Argv( 3 ) ) : 1;
	idSoundEmitter *emitter = world->AllocSoundEmitter();
	soundShaderParms_t parms;
	memset( &parms, 0, sizeof( parms ) );	// zero: the shader's own values (OpenAL needs parms)
	emitter->UpdateEmitter( vec3_origin, 0, &parms );
	const int length = emitter->StartSound( shader, (s_channelType)channel, diversity, 0, true );
	emitter->Free( true );
	common->Printf( "s_testLength %s %s diversity %.2f channel %d: %d ms\n", providerName, shader->GetName(), diversity, channel, length );
}

void idSoundSystemLocator::Init( void ) {
	soundSystem = &soundSystemLocal;
	providerName = "openal";
	cmdSystem->AddCommand( "s_switchBackend", SwitchBackend_f, CMD_FL_SOUND,
		"saves the game, then starts it again with the other sound engine at that save (section 8.9)" );
	cmdSystem->AddCommand( "s_testLength", TestLength_f, CMD_FL_SOUND,
		"prints the length StartSound returns for a sound shader under the active sound engine (test)" );
	relaunchArgs.Clear();
	for ( int i = 0; i < com_numConsoleLines; i++ ) {
		if ( DropStartupLine( com_consoleLines[i] ) ) {
			continue;
		}
		for ( int k = 0; k < com_consoleLines[i].Argc(); k++ ) {
			relaunchArgs += k == 0 ? " +" : " ";
			relaunchArgs += va( "\"%s\"", com_consoleLines[i].Argv( k ) );
		}
	}

	if ( idStr::Icmp( s_backend.GetString(), "wwise" ) == 0 ) {
#ifdef WWISE_ENABLED
		if ( soundSystemWwise.Start() ) {
			soundSystem = &soundSystemWwise;
			providerName = "wwise";
			common->Printf( "Sound system provider: wwise\n" );
			return;
		}
		common->Warning( "s_backend wwise: Wwise did not start, falling back to OpenAL" );
#else
		common->Warning( "s_backend wwise: this build has no Wwise (configure with WWISE_ROOT), using OpenAL" );
#endif
	} else if ( idStr::Icmp( s_backend.GetString(), "openal" ) != 0 ) {
		common->Warning( "s_backend %s: unknown provider, using OpenAL", s_backend.GetString() );
	}

	common->Printf( "Sound system provider: openal\n" );
	soundSystem->Init();
}

const char * idSoundSystemLocator::ProviderName( void ) {
	return providerName;
}
