/*
===========================================================================

dhewm3 Wwise backend: scene event capture for student exercises
(PROJECT_NOTES.md section 8.11, D-070).

wwise_scene [name] starts a capture, and stops it the next time. While it runs, the game
world reports the playing sounds that are heard, once per frame (idSoundWorldWwise::
PlaceListener): a sound that plays at the listener, or whose emitter is within the sound's
max distance (the attenuation curves of tools/wwise_doom_sounds.js reach silence there).
Stop writes <savepath>/base/scenes/<name>.csv: one row per event, in the order first heard,
then the global game syncs the game set during the capture.

===========================================================================
*/

#include "sys/platform.h"
#include "sys/sys_public.h"
#include "framework/Common.h"
#include "framework/FileSystem.h"
#include "framework/DeclManager.h"

#include <time.h>

#include "sound/snd_wwise.h"

idWwiseSceneCapture::idWwiseSceneCapture( void ) {
	active = false;
	startMs = 0;
	startPos.Zero();
	masterVolumeLogged = 0.0f;
	masterVolumeSeen = false;
}

void idWwiseSceneCapture::Start( const char *name, const char *mapName, const idVec3 &listenerPos ) {
	events.Clear();
	eventIndex.Clear();
	countedPosts.Clear();
	syncs.Clear();
	this->name = name;
	this->mapName = mapName;
	startMs = Sys_Milliseconds();
	startPos = listenerPos;
	masterVolumeLogged = 0.0f;
	masterVolumeSeen = false;
	char buf[64];
	time_t now = time( NULL );
	strftime( buf, sizeof( buf ), "%Y-%m-%d %H:%M:%S", localtime( &now ) );
	startTime = buf;
	active = true;
}

void idWwiseSceneCapture::SetEventPath( const char *eventName, const char *path ) {
	idStr key = eventName;
	key.ToLower();
	idStr value = path;
	eventPaths.Set( key.c_str(), value );
}

// The sample files a shader names (its decl text: tokens ending in .wav or .ogg).
static void ShaderSamples( const idSoundShader *shader, idStr &out ) {
	out.Clear();
	if ( shader == NULL ) {
		return;
	}
	const int len = shader->GetTextLength();
	char *text = (char *)Mem_Alloc( len + 1 );
	shader->GetText( text );
	text[len] = '\0';
	idStr all = text;
	Mem_Free( text );
	int i = 0;
	while ( i < all.Length() ) {
		while ( i < all.Length() && ( all[i] == ' ' || all[i] == '\t' || all[i] == '\n' || all[i] == '\r' || all[i] == '{' || all[i] == '}' || all[i] == '"' ) ) {
			i++;
		}
		int j = i;
		while ( j < all.Length() && !( all[j] == ' ' || all[j] == '\t' || all[j] == '\n' || all[j] == '\r' || all[j] == '{' || all[j] == '}' || all[j] == '"' ) ) {
			j++;
		}
		if ( j > i ) {
			idStr token = all.Mid( i, j - i );
			idStr ext;
			token.ExtractFileExtension( ext );
			if ( ( ext.Icmp( "wav" ) == 0 || ext.Icmp( "ogg" ) == 0 ) && out.Find( token.c_str(), false ) < 0 ) {
				if ( out.Length() ) {
					out += " ";
				}
				out += token;
			}
		}
		i = j + 1;
	}
}

void idWwiseSceneCapture::Heard( const heard_t &h ) {
	if ( !active || h.event == NULL || h.event[0] == '\0' ) {
		return;
	}
	const int now = Sys_Milliseconds() - startMs;
	idStr key = h.event;
	key.ToLower();
	int *found = NULL;
	int index;
	if ( eventIndex.Get( key.c_str(), &found ) && found != NULL ) {
		index = *found;
	} else {
		sceneEvent_t e;
		e.event = h.event;
		idStr *path = NULL;
		if ( eventPaths.Get( key.c_str(), &path ) && path != NULL ) {
			e.path = *path;
		}
		e.shader = h.shader != NULL ? h.shader->GetName() : "";
		ShaderSamples( h.shader, e.samples );
		e.posts = 0;
		e.firstMs = now;
		e.lastMs = now;
		e.closest = h.distance;
		e.minDistance = h.minDistance;
		e.maxDistance = h.maxDistance;
		e.atListener = h.atListener;
		if ( h.shaderLoops ) {
			e.looping = "shader loops";
		} else if ( h.gameLoops ) {
			e.looping = h.eventLoops ? "looped by the game (event loops)" : "looped by the game (event does not loop)";
		}
		e.rtpcVolume = e.rtpcFade = e.rtpcSpatialization = false;
		index = events.Append( e );
		eventIndex.Set( key.c_str(), index );
	}
	sceneEvent_t &e = events[index];
	idStr post = va( "%u", h.playingID );
	if ( !countedPosts.Get( post.c_str() ) ) {
		int one = 1;
		countedPosts.Set( post.c_str(), one );
		e.posts++;
	}
	e.lastMs = now;
	if ( h.distance < e.closest ) {
		e.closest = h.distance;
	}
	e.minDistance = Min( e.minDistance, h.minDistance );
	e.maxDistance = Max( e.maxDistance, h.maxDistance );
	if ( h.atListener ) {
		e.atListener = true;
	}
	if ( e.emitters.FindIndex( h.emitterIndex ) < 0 ) {
		e.emitters.Append( h.emitterIndex );
	}
	e.rtpcVolume |= h.rtpcVolume;
	e.rtpcFade |= h.rtpcFade;
	e.rtpcSpatialization |= h.rtpcSpatialization;
}

void idWwiseSceneCapture::GameSync( const char *syncName, const char *value ) {
	if ( !active ) {
		return;
	}
	syncs.Append( va( "%.2f,%s,%s", ( Sys_Milliseconds() - startMs ) / 1000.0f, syncName, value ) );
}

void idWwiseSceneCapture::MasterVolume( float dB ) {
	if ( !active || ( masterVolumeSeen && dB == masterVolumeLogged ) ) {
		return;
	}
	masterVolumeLogged = dB;
	masterVolumeSeen = true;
	GameSync( "RTPC_MasterVolume", va( "%.1f dB", dB ) );
}

// CSV field: quoted, with inner quotes doubled.
static idStr CsvField( const char *s ) {
	idStr out = "\"";
	for ( const char *c = s; *c; c++ ) {
		if ( *c == '"' ) {
			out += "\"\"";
		} else {
			out += *c;
		}
	}
	out += "\"";
	return out;
}

bool idWwiseSceneCapture::Stop( const idVec3 &listenerPos ) {
	if ( !active ) {
		return false;
	}
	active = false;
	const float seconds = ( Sys_Milliseconds() - startMs ) / 1000.0f;
	idStr fileName = va( "scenes/%s.csv", name.c_str() );
	idFile *f = fileSystem->OpenFileWrite( fileName.c_str() );
	if ( f == NULL ) {
		common->Warning( "wwise_scene: could not write %s", fileName.c_str() );
		return false;
	}
	f->Printf( "# dhewm3 Wwise scene capture (PROJECT_NOTES.md section 8.11)\n" );
	f->Printf( "# scene,%s\n", CsvField( name.c_str() ).c_str() );
	f->Printf( "# map,%s\n", CsvField( mapName.c_str() ).c_str() );
	f->Printf( "# started,%s\n", startTime.c_str() );
	f->Printf( "# duration_s,%.1f\n", seconds );
	f->Printf( "# listener_start,%.0f %.0f %.0f\n", startPos.x, startPos.y, startPos.z );
	f->Printf( "# listener_end,%.0f %.0f %.0f\n", listenerPos.x, listenerPos.y, listenerPos.z );
	f->Printf( "# heard: plays at the listener, or the emitter is within the sound's max distance (no occlusion)\n" );
	f->Printf( "event,wwise_path,shader,samples,posts_heard,first_s,last_s,closest_m,min_m,max_m,emitters,at_listener,looping,rtpc_volume,rtpc_fade,rtpc_spatialization\n" );
	for ( int i = 0; i < events.Num(); i++ ) {
		const sceneEvent_t &e = events[i];
		f->Printf( "%s,%s,%s,%s,%d,%.2f,%.2f,%.1f,%.1f,%.1f,%d,%s,%s,%s,%s,%s\n",
			CsvField( e.event.c_str() ).c_str(), CsvField( e.path.c_str() ).c_str(), CsvField( e.shader.c_str() ).c_str(),
			CsvField( e.samples.c_str() ).c_str(), e.posts, e.firstMs / 1000.0f, e.lastMs / 1000.0f, e.closest,
			e.minDistance, e.maxDistance, e.emitters.Num(), e.atListener ? "yes" : "no", CsvField( e.looping.c_str() ).c_str(),
			e.rtpcVolume ? "yes" : "no", e.rtpcFade ? "yes" : "no", e.rtpcSpatialization ? "yes" : "no" );
	}
	f->Printf( "\n# game syncs set during the capture\n" );
	f->Printf( "time_s,game_sync,value\n" );
	for ( int i = 0; i < syncs.Num(); i++ ) {
		f->Printf( "%s\n", syncs[i].c_str() );
	}
	const idStr osPath = f->GetFullPath();
	fileSystem->CloseFile( f );
	common->Printf( "wwise_scene: %d event(s) heard in %.1f s, written to %s\n", events.Num(), seconds, osPath.c_str() );
	return true;
}
