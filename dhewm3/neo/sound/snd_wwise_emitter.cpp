/*
===========================================================================

dhewm3 Wwise backend: idSoundEmitterWwise, the Wwise provider of idSoundEmitter.

One emitter is one Wwise game object. Its ID is unique across sound worlds:
worldNumber * 0x100000 + index. IDs 1 and 2 are reserved (debug object, listener).

StartSound posts the event Play_<shader> (D-052). Code keeps only the channel
contract of sound.h and what the game changes at run time (section 8.5 of
PROJECT_NOTES.md); the shader's own values are Wwise event setup. See snd_wwise.h.

===========================================================================
*/

#include "sys/platform.h"
#include "sys/sys_public.h"
#include "framework/Common.h"
#include "renderer/RenderWorld.h"

#include "sound/snd_wwise.h"
#include "sound/snd_wwise_sdk.h"

static const unsigned long long WWISE_WORLD_ID_STRIDE = 0x100000ULL;

idSoundEmitterWwise::idSoundEmitterWwise( idSoundWorldWwise *world, int index ) {
	this->world = world;
	this->index = index;
	gameObjectID = (unsigned long long)world->WorldNumber() * WWISE_WORLD_ID_STRIDE + (unsigned long long)index;
	alive = false;
	origin.Zero();
	listenerId = 0;
	memset( &parms, 0, sizeof( parms ) );
	ampMsec = -1;
	ampValue = 0.0f;
	WwiseSDK::RegisterObject( gameObjectID );
}

idSoundEmitterWwise::~idSoundEmitterWwise( void ) {
	WwiseSDK::StopObject( gameObjectID );
	WwiseSDK::UnregisterObject( gameObjectID );
}

// Names of the game parameters the game sets (built by tools/wwise_doom_sounds.js).
static const char *RTPC_VOLUME = "RTPC_Volume";
static const char *RTPC_FADE = "RTPC_Fade";
static const char *RTPC_SPATIALIZATION = "RTPC_Spatialization";
static const char *RTPC_SLOWMO = "RTPC_Slowmo";
// Restored loops seek to ( elapsed ms mod LOOP_PHASE_MS ) / LOOP_PHASE_MS of their source (S-121).
static const int LOOP_PHASE_MS = 1000;
// SND_CHANNEL_RADIO of game/Game_local.h (gameSoundChannel_t): only func_radiochatter plays on it (D-079).
static const int RADIO_CHANNEL = 11;

// Marks the emitter as in use again (by AllocSoundEmitter or a savegame).
void idSoundEmitterWwise::Revive( void ) {
	alive = true;
	listenerId = 0;
	memset( &parms, 0, sizeof( parms ) );
	playing.Clear();
	freedPlaying.Clear();
	levelSounds.Clear();
	ampMsec = -1;
	WwiseSDK::SetScalingFactor( gameObjectID, 1.0f );
}

void idSoundEmitterWwise::RestoreState( const idVec3 &origin, int listenerId, const soundShaderParms_t &parms ) {
	UpdateEmitter( origin, listenerId, &parms );
}

/*
================
idSoundEmitterWwise::Free

A non-immediate free lets playing sounds finish (Wwise keeps playing them);
an immediate free stops them. Either way the emitter can be reused at once.
================
*/
void idSoundEmitterWwise::Free( bool immediate ) {
	freedPlaying.Clear();
	if ( immediate ) {
		StopSound( SCHANNEL_ANY );
	} else {
		// the sounds on this game object would move with it, and a new owner's StopSound would
		// end them: the emitter waits until they end (StillSounding, D-079)
		for ( int i = 0; i < playing.Num(); i++ ) {
			if ( playing[i].objectID == gameObjectID ) {
				freedPlaying.Append( playing[i] );
			}
		}
		// The sounds play on; the world keeps their IDs so a world pause still reaches them.
		for ( int i = 0; i < playing.Num(); i++ ) {
			world->AdoptPlaying( playing[i].playingID );
		}
		// OpenAL keeps the freed emitter until its sounds end, so their shakes still count (D-077).
		// The level sounds without shakes only served this emitter's light.
		idList<wwiseLevelSound_t> shakes;
		for ( int i = 0; i < levelSounds.Num(); i++ ) {
			if ( levelSounds[i].parms.shakes > 0.0f ) {
				shakes.Append( levelSounds[i] );
			}
		}
		if ( shakes.Num() > 0 ) {
			world->AdoptShakes( origin, shakes );
		}
	}
	playing.Clear();
	levelSounds.Clear();
	ampMsec = -1;
	alive = false;
}

bool idSoundEmitterWwise::StillSounding( void ) {
	if ( freedPlaying.Num() == 0 ) {
		return false;
	}
	// PrunePlaying works on playing, which is empty while the emitter is freed
	playing.Swap( freedPlaying );
	PrunePlaying();
	playing.Swap( freedPlaying );
	return freedPlaying.Num() > 0;
}

void idSoundEmitterWwise::PauseAll( bool pause ) {
	const int now = Sys_Milliseconds();
	for ( int i = 0; i < playing.Num(); i++ ) {
		playingSound_t &sound = playing[i];
		if ( pause ) {
			WwiseSDK::PausePlayingID( sound.playingID );
			continue;
		}
		if ( sound.pendingFadeMs > 0 ) {
			// a fade restored from a savegame runs on from here (RestartSound)
			WwiseSDK::SetRTPCOnPlayingID( RTPC_FADE, sound.fadeTo, sound.playingID, sound.pendingFadeMs );
			sound.fadeStartMs = now;
			sound.fadeEndMs = now + sound.pendingFadeMs;
			sound.pendingFadeMs = 0;
		}
		WwiseSDK::ResumePlayingID( sound.playingID );
	}
}

void idSoundEmitterWwise::UpdateEmitter( const idVec3 &origin, int listenerId, const soundShaderParms_t *parms ) {
	this->origin = origin;
	this->listenerId = listenerId;
	if ( parms != NULL ) {
		this->parms = *parms;
	}
	static const float front[3] = { 0.0f, 0.0f, 1.0f };
	static const float top[3] = { 0.0f, 1.0f, 0.0f };
	float pos[3];
	idSoundWorldWwise::ToWwisePosition( origin, pos );
	WwiseSDK::SetObjectPosition( gameObjectID, pos, front, top );
}

void idSoundEmitterWwise::EventNameForShader( const char *shaderName, idStr &eventName ) {
	eventName = "Play_";
	for ( const char *c = shaderName; *c != '\0'; c++ ) {
		const bool keep = ( *c >= 'a' && *c <= 'z' ) || ( *c >= 'A' && *c <= 'Z' ) || ( *c >= '0' && *c <= '9' ) || *c == '_';
		eventName.Append( keep ? *c : '_' );
	}
}

/*
================
OverrideParms

Same rule as idSoundEmitterLocal::OverrideParms (snd_emitter.cpp): every non-zero value of
the emitter (speaker spawnargs, game code) replaces the shader's; the flags are combined.
================
*/
static void OverrideParms( const soundShaderParms_t &base, const soundShaderParms_t &over, soundShaderParms_t &out ) {
	out.minDistance = over.minDistance ? over.minDistance : base.minDistance;
	out.maxDistance = over.maxDistance ? over.maxDistance : base.maxDistance;
	out.shakes = over.shakes ? over.shakes : base.shakes;
	out.volume = over.volume ? over.volume : base.volume;
	out.soundClass = over.soundClass ? over.soundClass : base.soundClass;
	out.soundShaderFlags = base.soundShaderFlags | over.soundShaderFlags;
}

void idSoundEmitterWwise::ApplyVolume( const playingSound_t &sound, const soundShaderParms_t &over ) const {
	// The event carries the shader volume; RTPC_Volume is the emitter's change on top of it (dB).
	if ( over.volume != 0.0f ) {
		WwiseSDK::SetRTPCOnPlayingID( RTPC_VOLUME, over.volume - sound.shaderVolume, sound.playingID, 0 );
	}
}

/*
================
idSoundEmitterWwise::StartSound

Posts Play_<shader> (D-052). A missing event gives Wwise's own warning and is listed by
wwise_missing. The shader's own values (samples, random choice, looping, volume, distances,
2D or 3D) are in the Wwise event. Code sends what the game changes at run time (section 8.5):
- global sounds, and the sounds of the listener's own emitter, play on the at-listener
  game object, as OpenAL plays them without position (D-054)
- private and anti-private sounds play only for (or not for) the listener's own emitter
- the emitter volume (RTPC_Volume), distances (scaling factor), omnidirectional at run
  time (RTPC_Spatialization), and no slow motion for !allowSlow (RTPC_Slowmo = 1)

Returns the estimated length of the event in msec from the bank metadata (D-053),
0 for looping or unknown events.
================
*/
int idSoundEmitterWwise::StartSound( const idSoundShader *shader, const s_channelType channel, float diversity, int shaderFlags, bool allowSlow ) {
	int playingIndex;
	return PostShader( shader, channel, diversity, shaderFlags, allowSlow, parms, &playingIndex );
}

int idSoundEmitterWwise::PostShader( const idSoundShader *shader, const s_channelType channel, float diversity, int shaderFlags,
									bool allowSlow, const soundShaderParms_t &over, int *playingIndex ) {
	*playingIndex = -1;
	if ( shader == NULL ) {
		return 0;
	}

	const soundShaderParms_t &shaderParms = *shader->GetParms();
	soundShaderParms_t merged;
	OverrideParms( shaderParms, over, merged );
	merged.soundShaderFlags |= shaderFlags;

	idStr eventName;
	EventNameForShader( shader->GetName(), eventName );
	// Looped by the game (s_looping) while the shader does not loop: the content's looping variant
	// Play_<shader>_Loop when it has one (D-068); otherwise Play_<shader>, which loops when only loops use it.
	const bool gameLoops = ( merged.soundShaderFlags & SSF_LOOPING ) && !( shaderParms.soundShaderFlags & SSF_LOOPING );
	if ( gameLoops ) {
		soundSystemWwise.UseLoopVariant( eventName );
	}
	// Loads the event's bank if the level did not (first use, D-064); false: no bank holds it.
	const bool haveEvent = soundSystemWwise.EnsureEventLoaded( eventName.c_str() );
	// The length the game gets back (D-079): OpenAL's, the original first sample, so chains and
	// script waits keep the original timing whatever the Wwise project holds. Radio messages
	// (func_radiochatter) take the event's own length, so students can make them longer or
	// shorter; without one (looping, missing, no .json) the original keeps a chain from firing at once.
	const int eventLength = soundSystemWwise.EventLengthMs( eventName.c_str() );
	const int originalLength = soundSystemWwise.OriginalLengthMs( shader, diversity );
	int length;
	if ( (int)channel == RADIO_CHANNEL ) {
		length = eventLength > 0 ? eventLength : Max( originalLength, 0 );
	} else {
		length = originalLength >= 0 ? originalLength : eventLength;
	}

	// The listener's own emitter (the player): OpenAL plays these without spatialization.
	const bool listenersOwn = ( listenerId == world->ListenerId() );
	if ( ( merged.soundShaderFlags & SSF_PRIVATE_SOUND ) && !listenersOwn ) {
		return length;
	}
	if ( ( merged.soundShaderFlags & SSF_ANTI_PRIVATE_SOUND ) && listenersOwn ) {
		return length;
	}

	// Channel contract of sound.h: a new sound on a channel replaces the one playing there.
	if ( channel != SCHANNEL_ANY ) {
		StopSound( channel );
	}

	// The level OpenAL would measure (section 8.12), whether or not the Wwise project has the event.
	// OpenAL has 8 channels per emitter: one-shots no light asks about are dropped oldest first.
	if ( levelSounds.Num() >= MAX_SAVED_SOUNDS ) {
		int drop = 0;
		for ( int i = 0; i < levelSounds.Num(); i++ ) {
			if ( !( levelSounds[i].parms.soundShaderFlags & SSF_LOOPING ) ) {
				drop = i;
				break;
			}
		}
		levelSounds.RemoveIndex( drop );
	}
	levelSound_t level;
	level.channel = channel;
	level.shader = shader;
	level.parms = merged;
	level.diversity = diversity;
	level.startMsec = world->GameMsec();
	level.posted = false;
	level.resolved = false;
	level.first = NULL;
	level.loop = NULL;
	const int levelIndex = levelSounds.Append( level );
	ampMsec = -1;

	const bool atListener = listenersOwn || ( merged.soundShaderFlags & SSF_GLOBAL ) != 0;
	const unsigned long long objectID = atListener ? WwiseSDK::AtListenerObjectID() : gameObjectID;
	// An event in no bank is not posted (one warning per shader, listed by wwise_missing).
	unsigned int playingID = haveEvent ? WwiseSDK::PostEventOnObject( eventName.c_str(), objectID ) : 0;
	levelSounds[levelIndex].posted = ( playingID != 0 );

	if ( idSoundSystemWwise::s_wwiseShowStartSound.GetBool() ) {
		common->Printf( "Wwise StartSound: emitter %d channel %d %s -> %s%s, %d ms\n",
			index, (int)channel, eventName.c_str(), playingID != 0 ? "posted" : ( haveEvent ? "no event" : "in no bank" ),
			atListener ? " at the listener" : "", length );
	}
	if ( playingID == 0 ) {
		// A shader the game never defines (map data error, D-066): one console line, not a missing event.
		if ( !haveEvent && soundSystemWwise.IsUndefinedShader( shader->GetName(), shader->IsImplicit() ) ) {
			return length;
		}
		if ( !haveEvent ) {
			soundSystemWwise.WarnOnce( eventName.c_str(), "Wwise: %s is in no bank (no Event/ bank, not in a banks.txt bank)", eventName.c_str() );
		}
		soundSystemWwise.ReportMissing( shader->GetName() );
		return length;
	}

	PrunePlaying();
	playingSound_t sound;
	sound.channel = channel;
	sound.playingID = playingID;
	sound.event = eventName;
	sound.postTime = Sys_Milliseconds();
	sound.objectID = objectID;
	sound.shaderVolume = shaderParms.volume;
	sound.shader = shader;
	sound.parms = merged;
	sound.diversity = diversity;
	sound.hasFade = false;
	sound.fadeStartMs = sound.fadeEndMs = sound.postTime;
	sound.fadeFrom = sound.fadeTo = 0.0f;
	sound.pendingFadeMs = 0;
	*playingIndex = playing.Append( sound );
	if ( world->IsSilenced() ) {
		// Started in a paused world, or one that is not playing: OpenAL would not mix it yet.
		WwiseSDK::PausePlayingID( playingID );
	}

	ApplyVolume( sound, over );
	if ( !atListener && over.maxDistance != 0.0f && shaderParms.maxDistance > 0.0f ) {
		// Wwise scales the attenuation of the whole game object; speakers play one sound each.
		WwiseSDK::SetScalingFactor( gameObjectID, over.maxDistance / shaderParms.maxDistance );
	}
	if ( !atListener && ( merged.soundShaderFlags & SSF_OMNIDIRECTIONAL ) && !( shaderParms.soundShaderFlags & SSF_OMNIDIRECTIONAL ) ) {
		WwiseSDK::SetRTPCOnPlayingID( RTPC_SPATIALIZATION, 0.0f, playingID, 0 );
	}
	if ( !allowSlow ) {
		WwiseSDK::SetRTPCOnPlayingID( RTPC_SLOWMO, 1.0f, playingID, 0 );
	}
	if ( gameLoops && !soundSystemWwise.EventLoops( eventName.c_str() ) ) {
		// Wwise cannot make an event loop per post: the content must build it looping (D-068).
		soundSystemWwise.WarnOnce( va( "loop:%s", shader->GetName() ),
			"Wwise: %s is looped by the game but its event does not loop", shader->GetName() );
	}
	return length;
}

/*
================
idSoundEmitterWwise::PrunePlaying

Drops playing IDs that Wwise no longer plays. An event posted in the last 500 ms is
kept even if Wwise does not list it yet: posts are only processed at the next RenderAudio.
================
*/
void idSoundEmitterWwise::PrunePlaying( void ) const {
	if ( playing.Num() == 0 ) {
		return;
	}
	// Sounds can be on this emitter's object or on the at-listener object (global sounds).
	unsigned int active[ 128 ];
	int numActive = WwiseSDK::PlayingIDsOnObject( gameObjectID, active, 64 );
	bool atListener = false;
	for ( int i = 0; i < playing.Num() && !atListener; i++ ) {
		atListener = ( playing[i].objectID != gameObjectID );
	}
	if ( atListener ) {
		numActive += WwiseSDK::PlayingIDsOnObject( WwiseSDK::AtListenerObjectID(), active + numActive, 64 );
	}
	int now = Sys_Milliseconds();
	for ( int i = playing.Num() - 1; i >= 0; i-- ) {
		if ( now - playing[i].postTime < 500 ) {
			continue;
		}
		bool found = false;
		for ( int j = 0; j < numActive && !found; j++ ) {
			found = ( active[j] == playing[i].playingID );
		}
		if ( !found ) {
			playing.RemoveIndex( i );
		}
	}
}

// Changes the volume of what plays on a channel (the heartbeat). Distances are per game object
// in Wwise (scaling factor), so a per-channel distance change is not applied.
void idSoundEmitterWwise::ModifySound( const s_channelType channel, const soundShaderParms_t *parms ) {
	if ( parms == NULL ) {
		return;
	}
	for ( int i = 0; i < playing.Num(); i++ ) {
		if ( channel == SCHANNEL_ANY || playing[i].channel == channel ) {
			ApplyVolume( playing[i], *parms );
			OverrideParms( playing[i].parms, *parms, playing[i].parms );	// as OpenAL keeps it for the savegame
		}
	}
	for ( int i = 0; i < levelSounds.Num(); i++ ) {
		if ( channel == SCHANNEL_ANY || levelSounds[i].channel == channel ) {
			OverrideParms( levelSounds[i].parms, *parms, levelSounds[i].parms );
		}
	}
}

void idSoundEmitterWwise::StopSound( const s_channelType channel ) {
	for ( int i = levelSounds.Num() - 1; i >= 0; i-- ) {
		if ( channel == SCHANNEL_ANY || levelSounds[i].channel == channel ) {
			levelSounds.RemoveIndex( i );
		}
	}
	ampMsec = -1;
	if ( channel == SCHANNEL_ANY ) {
		WwiseSDK::StopObject( gameObjectID );
		for ( int i = 0; i < playing.Num(); i++ ) {
			if ( playing[i].objectID != gameObjectID ) {
				WwiseSDK::StopPlayingID( playing[i].playingID );	// global sounds of this emitter
			}
		}
		playing.Clear();
		return;
	}
	for ( int i = playing.Num() - 1; i >= 0; i-- ) {
		if ( playing[i].channel == channel ) {
			WwiseSDK::StopPlayingID( playing[i].playingID );
			playing.RemoveIndex( i );
		}
	}
}

// Fades what plays on a channel to "to" dB over "over" seconds: RTPC_Fade with Wwise's interpolation.
void idSoundEmitterWwise::FadeSound( const s_channelType channel, float to, float over ) {
	const float value = idMath::ClampFloat( -96.0f, 0.0f, to );
	const int ms = over > 0.0f ? (int)( over * 1000.0f ) : 0;
	const int now = Sys_Milliseconds();
	for ( int i = 0; i < playing.Num(); i++ ) {
		playingSound_t &sound = playing[i];
		if ( channel == SCHANNEL_ANY || sound.channel == channel ) {
			WwiseSDK::SetRTPCOnPlayingID( RTPC_FADE, value, sound.playingID, ms );
			// kept for the savegame (D-057); Wwise interpolates the RTPC linearly, as OpenAL fades in dB
			sound.fadeFrom = FadeLevel( sound, now );
			sound.fadeTo = value;
			sound.fadeStartMs = now;
			sound.fadeEndMs = now + ms;
			sound.hasFade = true;
			sound.pendingFadeMs = 0;
		}
	}
}

float idSoundEmitterWwise::FadeLevel( const playingSound_t &sound, int nowMs ) {
	if ( !sound.hasFade ) {
		return 0.0f;
	}
	if ( sound.pendingFadeMs > 0 ) {
		return sound.fadeFrom;		// restored fade waiting for the world to play
	}
	if ( nowMs >= sound.fadeEndMs || sound.fadeEndMs <= sound.fadeStartMs ) {
		return sound.fadeTo;
	}
	if ( nowMs <= sound.fadeStartMs ) {
		return sound.fadeFrom;
	}
	const float f = (float)( nowMs - sound.fadeStartMs ) / (float)( sound.fadeEndMs - sound.fadeStartMs );
	return sound.fadeFrom + ( sound.fadeTo - sound.fadeFrom ) * f;
}

/*
================
idSoundEmitterWwise::SaveSounds

What a savegame keeps of each sound still playing (D-057). The play position comes from
Wwise (posted with the play position enabled); the post time is the fall-back.
================
*/
int idSoundEmitterWwise::SaveSounds( savedSound_t *out ) {
	const int before = playing.Num();
	PrunePlaying();
	if ( idSoundSystemWwise::s_wwiseShowStartSound.GetBool() && before > 0 ) {
		common->Printf( "Wwise savegame: emitter %d has %d of %d sounds still playing\n", index, playing.Num(), before );
	}
	const int now = Sys_Milliseconds();
	int count = 0;
	idList<bool> saved;
	saved.SetNum( playing.Num() );
	for ( int i = 0; i < playing.Num(); i++ ) {
		saved[i] = false;
	}

	// The level sounds first (D-076): a sound with no Wwise event still lights its light after a load.
	for ( int l = 0; l < levelSounds.Num() && count < MAX_SAVED_SOUNDS; l++ ) {
		const levelSound_t &level = levelSounds[l];
		if ( level.shader == NULL ) {
			continue;
		}
		int match = -1;
		for ( int i = 0; i < playing.Num() && match < 0; i++ ) {
			if ( !saved[i] && playing[i].channel == level.channel && playing[i].shader == level.shader ) {
				match = i;
			}
		}
		if ( match >= 0 ) {
			saved[match] = true;
			SaveOneSound( playing[match], now, out[count++] );		// Wwise's play position and fade
			continue;
		}
		if ( level.posted ) {
			continue;		// Wwise played it and it has ended
		}
		savedSound_t &s = out[count++];
		s.shader = level.shader;
		s.channel = level.channel;
		s.parms = level.parms;
		s.diversity = level.diversity;
		s.elapsedMs = Max( 0, world->GameMsec() - level.startMsec );
		s.hasFade = false;
		s.fadeStartMs = s.fadeEndMs = 0;
		s.fadeFrom = s.fadeTo = 0.0f;
	}
	// Sounds Wwise still plays without a level sound (a one-shot longer in Wwise than the original).
	for ( int i = 0; i < playing.Num() && count < MAX_SAVED_SOUNDS; i++ ) {
		if ( saved[i] || playing[i].shader == NULL ) {
			continue;
		}
		SaveOneSound( playing[i], now, out[count++] );
	}
	return count;
}

void idSoundEmitterWwise::SaveOneSound( const playingSound_t &sound, int now, savedSound_t &s ) const {
	{
		s.shader = sound.shader;
		s.channel = sound.channel;
		s.parms = sound.parms;
		s.diversity = sound.diversity;
		unsigned int positionMs = 0;
		if ( WwiseSDK::PlayPosition( sound.playingID, &positionMs ) == WwiseSDK::RESULT_SUCCESS ) {
			s.elapsedMs = (int)positionMs;
		} else {
			s.elapsedMs = now - sound.postTime;
		}
		s.hasFade = sound.hasFade;
		s.fadeFrom = sound.fadeFrom;
		s.fadeTo = sound.fadeTo;
		if ( sound.pendingFadeMs > 0 ) {
			s.fadeStartMs = 0;
			s.fadeEndMs = sound.pendingFadeMs;
		} else {
			s.fadeStartMs = sound.fadeStartMs - now;
			s.fadeEndMs = sound.fadeEndMs - now;
		}
	}
}

/*
================
idSoundEmitterWwise::RestartSound

Starts a saved sound again through the normal post (same channel and values, so the
private, global, omni, volume and distance rules apply), section 8.6:
- every sound seeks to its saved position (loops too, S-100: copies of one loop would
  otherwise restart in phase); a one-shot is not started if it would have ended
- a fade in progress continues over the time it had left: when the world plays again,
  since a restored world is held while the level loads (OpenAL shifts its fades the same way)
================
*/
bool idSoundEmitterWwise::RestartSound( const savedSound_t &saved ) {
	if ( saved.shader == NULL ) {
		return false;
	}
	idStr eventName;
	EventNameForShader( saved.shader->GetName(), eventName );
	const bool shaderLoops = ( saved.shader->GetParms()->soundShaderFlags & SSF_LOOPING ) != 0;
	const bool gameLoops = !shaderLoops && ( saved.parms.soundShaderFlags & SSF_LOOPING ) != 0;
	if ( gameLoops ) {
		soundSystemWwise.UseLoopVariant( eventName );		// the event PostShader posts (D-068)
	}
	soundSystemWwise.EnsureEventLoaded( eventName.c_str() );		// for its length
	const bool loops = shaderLoops || gameLoops;
	const int length = soundSystemWwise.EventLengthMs( eventName.c_str() );
	if ( !loops && length > 0 && saved.elapsedMs >= length ) {
		if ( idSoundSystemWwise::s_wwiseShowStartSound.GetBool() ) {
			common->Printf( "Wwise restore: emitter %d channel %d %s had ended (%d of %d ms), not started\n",
				index, saved.channel, eventName.c_str(), saved.elapsedMs, length );
		}
		return false;
	}

	// allowSlow is not in the savegame (OpenAL does not keep it either)
	int playingIndex = -1;
	const int levelsBefore = levelSounds.Num();
	PostShader( saved.shader, (s_channelType)saved.channel, saved.diversity, saved.parms.soundShaderFlags, true, saved.parms, &playingIndex );
	if ( levelSounds.Num() > levelsBefore && saved.elapsedMs > 0 ) {
		levelSounds[ levelSounds.Num() - 1 ].startMsec -= saved.elapsedMs;	// the level carries on where it was
	}
	if ( playingIndex < 0 ) {
		return false;
	}
	playingSound_t &sound = playing[playingIndex];
	if ( saved.elapsedMs > 0 ) {
		// Never seek past the end of the source (S-121): Wwise then stops the sound ("Seeking after end
		// of file"), and such seeks on loops crashed the game later in the frame.
		// - loops: the event has no length, and the time since the start is usually longer than the loop;
		//   seek to a fraction of the source from that time, so copies of one loop still start out of
		//   phase (S-100) and two sounds started together stay together
		// - one-shots: in ms while inside the shortest source of the container (DurationMin), else
		//   the same fraction of the longest (DurationMax) as the time played; unknown length: no seek
		const int minLength = soundSystemWwise.EventMinLengthMs( eventName.c_str() );
		if ( loops ) {
			const float fraction = (float)( saved.elapsedMs % LOOP_PHASE_MS ) / (float)LOOP_PHASE_MS;
			WwiseSDK::SeekPlayingIDPercent( eventName.c_str(), sound.objectID, fraction, sound.playingID );
		} else if ( minLength > 0 && saved.elapsedMs < minLength ) {
			WwiseSDK::SeekPlayingID( eventName.c_str(), sound.objectID, saved.elapsedMs, sound.playingID );
		} else if ( length > 0 ) {
			const float fraction = Min( (float)saved.elapsedMs / (float)length, 0.99f );
			WwiseSDK::SeekPlayingIDPercent( eventName.c_str(), sound.objectID, fraction, sound.playingID );
		}
	}
	if ( idSoundSystemWwise::s_wwiseShowStartSound.GetBool() ) {
		common->Printf( "Wwise restore: emitter %d channel %d %s at %d ms%s\n", index, saved.channel, eventName.c_str(),
			saved.elapsedMs, saved.hasFade ? ", with fade" : "" );
	}
	if ( !saved.hasFade ) {
		return true;
	}

	// fade level at the moment of the save
	float level = saved.fadeTo;
	if ( saved.fadeEndMs > 0 && saved.fadeEndMs > saved.fadeStartMs ) {
		if ( saved.fadeStartMs >= 0 ) {
			level = saved.fadeFrom;
		} else {
			const float f = (float)( -saved.fadeStartMs ) / (float)( saved.fadeEndMs - saved.fadeStartMs );
			level = saved.fadeFrom + ( saved.fadeTo - saved.fadeFrom ) * f;
		}
	}
	const int now = Sys_Milliseconds();
	WwiseSDK::SetRTPCOnPlayingID( RTPC_FADE, level, sound.playingID, 0 );
	sound.hasFade = true;
	sound.fadeFrom = level;
	sound.fadeTo = saved.fadeTo;
	sound.fadeStartMs = sound.fadeEndMs = now;
	sound.pendingFadeMs = 0;
	const int remaining = saved.fadeEndMs > 0 ? saved.fadeEndMs : 0;
	if ( remaining > 0 ) {
		if ( world->IsSilenced() ) {
			sound.pendingFadeMs = remaining;
		} else {
			WwiseSDK::SetRTPCOnPlayingID( RTPC_FADE, saved.fadeTo, sound.playingID, remaining );
			sound.fadeEndMs = now + remaining;
		}
	} else {
		sound.fadeFrom = saved.fadeTo;
	}
	return true;
}

bool idSoundEmitterWwise::CurrentlyPlaying( void ) const {
	PrunePlaying();
	return playing.Num() > 0;
}

/*
================
Sound-reactive lights and screen shake (section 8.12, D-075)

OpenAL's idSoundWorldLocal::FindAmplitude, from the level curves of the original samples
(idSoundSystemWwise::LevelCurve) instead of the samples OpenAL mixes:
- the sample is chosen from the diversity as OpenAL does: the lead-in of that entry if the
  shader has one, else the entry; a looping sound then loops entries[0]
- a looping sound starts at its start (OpenAL's loop start shift is never applied in practice)
- a light (no listener) takes the raw level; the shake weights each sound with shakes by
  its volume, the distance rule and shakes
- the spans of the sounds are added (OpenAL adds the samples, then takes the span)
- value: atan( span / 32767 ) / 45 degrees
================
*/

// idSoundSystemLocal::dB2Scale (the OpenAL table is 2 ^ ( dB / 6 ), 0 at -60 dB)
static float LevelDbToScale( float dB ) {
	if ( dB == 0.0f ) {
		return 1.0f;
	}
	if ( dB <= -60.0f ) {
		return 0.0f;
	}
	return idMath::Pow( 2.0f, dB * ( 1.0f / 6.0f ) );
}

static float LevelFromSpan( float span ) {
	return idMath::ATan( span / 32767.0f ) / DEG2RAD( 45.0f );
}

int idSoundEmitterWwise::LevelSpan( wwiseLevelSound_t &sound, int nowMsec, bool *ended ) {
	*ended = false;
	if ( sound.parms.soundShaderFlags & SSF_NO_FLICKER ) {
		return 65534;		// OpenAL fills the buffer with +-32767
	}
	if ( !sound.resolved ) {
		sound.resolved = true;
		idStrList leadins, entries;
		soundSystemWwise.ShaderSampleNames( sound.shader, leadins, entries );
		if ( entries.Num() > 0 ) {
			int choice = (int)( sound.diversity * entries.Num() );
			if ( choice < 0 || choice >= entries.Num() ) {
				choice = 0;
			}
			sound.first = soundSystemWwise.LevelCurve( choice < leadins.Num() ? leadins[choice].c_str() : entries[choice].c_str() );
			sound.loop = soundSystemWwise.LevelCurve( entries[0].c_str() );
		}
	}
	int offset = (int)( (long long)( nowMsec - sound.startMsec ) * 44100 / 1000 );
	if ( offset < 0 ) {
		return 0;			// OpenAL fills a negative offset with silence
	}
	const wwiseLevelCurve_t *curve = sound.first;
	if ( curve == NULL ) {
		*ended = true;
		return 0;
	}
	if ( offset >= curve->length44k ) {
		if ( !( sound.parms.soundShaderFlags & SSF_LOOPING ) || sound.loop == NULL || sound.loop->length44k <= 0 ) {
			*ended = true;
			return 0;
		}
		offset = ( offset - curve->length44k ) % sound.loop->length44k;
		curve = sound.loop;
	}
	const int window = Min( offset / idSoundSystemWwise::LEVEL_WINDOW, curve->spans.Num() - 1 );
	return window >= 0 ? curve->spans[window] : 0;
}

float idSoundEmitterWwise::FindLevel( idList<wwiseLevelSound_t> &levelSounds, const idVec3 &origin, const idVec3 *listenerPos, int now ) {
	float dlen = 1.0f;
	if ( listenerPos != NULL ) {
		dlen = ( origin - *listenerPos ).Length() * DOOM_TO_METERS;
	}
	float sum = 0.0f;
	bool any = false;
	for ( int i = levelSounds.Num() - 1; i >= 0; i-- ) {
		wwiseLevelSound_t &sound = levelSounds[i];
		const soundShaderParms_t &p = sound.parms;
		float volume = 1.0f;
		if ( listenerPos != NULL ) {
			if ( p.shakes <= 0.0f ) {
				continue;
			}
			volume = LevelDbToScale( p.volume ) * p.shakes;
			if ( !( p.soundShaderFlags & SSF_GLOBAL ) ) {
				if ( dlen >= p.maxDistance ) {
					volume = 0.0f;
				} else if ( dlen > p.minDistance ) {
					float frac = idMath::ClampFloat( 0.0f, 1.0f, 1.0f - ( ( dlen - p.minDistance ) / ( p.maxDistance - p.minDistance ) ) );
					if ( cvarSystem->GetCVarBool( "s_quadraticFalloff" ) ) {
						frac *= frac;
					}
					volume *= frac;
				}
			}
		}
		bool ended = false;
		const int span = LevelSpan( sound, now, &ended );
		if ( ended ) {
			levelSounds.RemoveIndex( i );	// a one-shot that OpenAL would have finished
			continue;
		}
		if ( volume <= 0.0f ) {
			continue;
		}
		sum += volume * span;
		any = true;
	}
	return any ? LevelFromSpan( sum ) : 0.0f;
}

float idSoundEmitterWwise::CurrentAmplitude( void ) {
	const float constant = cvarSystem->GetCVarFloat( "s_constantAmplitude" );
	if ( constant >= 0.0f ) {
		return constant;
	}
	if ( levelSounds.Num() == 0 ) {
		return 0.0f;
	}
	// one value per game frame, as OpenAL keeps one per sound tick
	const int now = world->GameMsec();
	if ( ampMsec == now ) {
		return ampValue;
	}
	ampMsec = now;
	ampValue = FindLevel( levelSounds, origin, NULL, now );
	return ampValue;
}

float idSoundEmitterWwise::ShakeAmplitude( const idVec3 &listenerPos ) {
	if ( levelSounds.Num() == 0 ) {
		return 0.0f;
	}
	return FindLevel( levelSounds, origin, &listenerPos, world->GameMsec() );
}

void idSoundEmitterWwise::PrintLevel( void ) {
	const int now = world->GameMsec();
	common->Printf( "emitter %d: %d level sounds at game time %d ms\n", index, levelSounds.Num(), now );
	for ( int i = 0; i < levelSounds.Num(); i++ ) {
		levelSound_t &sound = levelSounds[i];
		bool ended = false;
		const int span = LevelSpan( sound, now, &ended );
		common->Printf( "  channel %d %s: diversity %.2f, %d ms in, span %d%s%s%s, shakes %.2f\n", sound.channel,
			sound.shader ? sound.shader->GetName() : "?", sound.diversity, now - sound.startMsec, span,
			( sound.parms.soundShaderFlags & SSF_LOOPING ) ? ", loops" : "",
			( sound.parms.soundShaderFlags & SSF_NO_FLICKER ) ? ", no_flicker" : "",
			ended ? ", ended" : "", sound.parms.shakes );
		idStrList leadins, entries;
		soundSystemWwise.ShaderSampleNames( sound.shader, leadins, entries );
		common->Printf( "    %d lead-ins, %d entries%s%s; first %d, loop %d samples (44.1 kHz)\n", leadins.Num(), entries.Num(),
			entries.Num() ? ": " : "", entries.Num() ? entries[0].c_str() : "",
			sound.first ? sound.first->length44k : -1, sound.loop ? sound.loop->length44k : -1 );
	}
	ampMsec = -1;
	common->Printf( "  CurrentAmplitude %.3f\n", CurrentAmplitude() );
}

int idSoundEmitterWwise::Index( void ) const {
	return index;
}

/*
================
idSoundEmitterWwise::DrawDebug

s_drawSounds (D-067), as OpenAL draws it: a 20-unit box, brighter when closer, the emitter index,
then one line per playing sound: channel, event, distance / min / max in meters, and 'at listener'
for sounds posted on the at-listener object (global and listener-own sounds).
================
*/
void idSoundEmitterWwise::DrawDebug( idRenderWorld *rw, const idVec3 &listenerPos, const idMat3 &viewAxis, bool all ) const {
	PrunePlaying();
	if ( playing.Num() == 0 ) {
		return;
	}
	float maxDistance = 0.0f;
	for ( int i = 0; i < playing.Num(); i++ ) {
		if ( playing[i].parms.maxDistance > maxDistance ) {
			maxDistance = playing[i].parms.maxDistance;
		}
	}
	const float distance = ( origin - listenerPos ).Length() * DOOM_TO_METERS;
	if ( !all && distance >= maxDistance ) {
		return;
	}
	const float vis = maxDistance > 0.0f ? idMath::ClampFloat( 0.0f, 1.0f, 1.0f - distance / maxDistance ) : 0.0f;
	idBounds box( idVec3( -10, -10, -10 ), idVec3( 10, 10, 10 ) );
	rw->DebugBounds( idVec4( vis, 0.25f, vis, vis ), box, origin );

	const idVec4 red( 1, 0, 0, 1 );
	idVec3 textPos = origin;
	textPos[2] -= 8;
	rw->DrawText( va( "%i", index ), textPos, 0.1f, red, viewAxis );
	textPos[2] += 8;
	idStr eventName;
	for ( int i = 0; i < playing.Num(); i++ ) {
		const playingSound_t &sound = playing[i];
		if ( sound.event.Length() ) {
			eventName = sound.event;
		} else {
			EventNameForShader( sound.shader != NULL ? sound.shader->GetName() : "?", eventName );
		}
		rw->DrawText( va( "ch %i %s (%.1f m, %.1f/%.1f)%s", sound.channel, eventName.c_str(), distance,
			sound.parms.minDistance, sound.parms.maxDistance, sound.objectID != gameObjectID ? " at listener" : "" ),
			textPos, 0.1f, red, viewAxis );
		textPos[2] += 8;
	}
}

void idSoundEmitterWwise::ReportHeard( const idVec3 &listenerPos ) const {
	PrunePlaying();
	if ( playing.Num() == 0 ) {
		return;
	}
	const float distance = ( origin - listenerPos ).Length() * DOOM_TO_METERS;
	for ( int i = 0; i < playing.Num(); i++ ) {
		const playingSound_t &sound = playing[i];
		const bool atListener = sound.objectID != gameObjectID;
		if ( !atListener && distance >= sound.parms.maxDistance ) {
			continue;
		}
		const soundShaderParms_t *shaderParms = sound.shader != NULL ? sound.shader->GetParms() : NULL;
		idWwiseSceneCapture::heard_t h;
		h.event = sound.event.c_str();
		h.shader = sound.shader;
		h.playingID = sound.playingID;
		h.emitterIndex = index;
		h.distance = atListener ? 0.0f : distance;
		h.minDistance = sound.parms.minDistance;
		h.maxDistance = sound.parms.maxDistance;
		h.atListener = atListener;
		h.shaderLoops = shaderParms != NULL && ( shaderParms->soundShaderFlags & SSF_LOOPING ) != 0;
		h.gameLoops = !h.shaderLoops && ( sound.parms.soundShaderFlags & SSF_LOOPING ) != 0;
		h.eventLoops = soundSystemWwise.EventLoops( sound.event.c_str() );
		h.rtpcVolume = idMath::Fabs( sound.parms.volume - sound.shaderVolume ) > 0.01f;
		h.rtpcFade = sound.hasFade;
		h.rtpcSpatialization = !atListener && shaderParms != NULL && ( sound.parms.soundShaderFlags & SSF_OMNIDIRECTIONAL )
			&& !( shaderParms->soundShaderFlags & SSF_OMNIDIRECTIONAL );
		soundSystemWwise.scene.Heard( h );
	}
}
