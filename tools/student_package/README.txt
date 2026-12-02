DOOM 3 WITH WWISE: STUDENT PACKAGE
==================================

This is Doom 3 (the dhewm3 source port) with Wwise as its sound engine. You build the
sounds in Wwise, the game plays them.


WHAT YOU NEED
- Windows 10 or 11, 64-bit.
- Doom 3, the original game (for example on Steam). The BFG Edition does not work.
- Wwise 2024.1.18. Banks from another major version do not load.
- Your own Wwise license for the project. Without one, Wwise makes banks for at most
  200 media files.


1. INSTALL
1. Unzip the whole folder to a place you can write to, such as Documents.
   Not in Program Files, and do not run it from inside the zip.
2. Start "Play with original sound.bat". The game should open with its normal sounds.
   - Windows may show a warning for an unknown program: choose More info, Run anyway.
   - "Doom 3 was not found": open settings.bat in Notepad and fill in your Doom 3 folder.
3. Quit the game.


2. CONNECT YOUR WWISE PROJECT
1. Make a new Wwise project with the Windows platform.
2. In Project Settings, SoundBanks tab:
   - Set the SoundBank output folder for Windows to this folder:
       <this package>\game\base\wwise\Windows
     Init.bnk must end up directly in that folder.
   - Turn on JSON metadata and the estimated duration. The game needs the .json file of
     each SoundBank: without it the events in that bank do not play.
3. Make your SoundBanks, add your events to them and generate.
4. Write the names of your SoundBanks in game\base\wwise\Windows\banks.txt, one per line,
   without .bnk. Init does not go in the list.
5. Start "Play with Wwise.bat" or "Play Underground with Wwise.bat".

Quit the game before you generate SoundBanks, and start it again after.
As long as no SoundBanks are loaded, the game makes no sound.


3. MASTER VOLUME
The volume slider in the game menu sends one Game Parameter. Make it in your project with
exactly this name and range, and use it on the volume of your master bus:
   RTPC_MasterVolume    -96 to 12 dB
Without it the slider does nothing.


4. EFFECTS AND ENCODING
The effects and source plug-ins that come with Wwise work in the game, such as RoomVerb,
Parametric EQ, Compressor, Delay, Silence, Sine and Tone Generator. The exception is Audio
Input. Plug-ins you install or buy separately do not work.
Conversion formats: PCM, ADPCM, Vorbis and Opus.


5. IN THE GAME
   L           mounted flashlight on and off (change the key in settings.bat)
   F8          saves, then restarts the game at the same spot with the other sound
               engine: compare your sounds with the originals
   Shift+Esc   opens the console. Useful command:
                 wwise_missing   the sounds that had no event
   To profile the running game, use Remote > Connect to Platform in Wwise.

Savegames: this package keeps its own, in Documents\My Games\dhewm3\flashlight. Savegames
from a normal Doom 3 do not show up.


6. IF SOMETHING IS WRONG
- No sound at all with Wwise: check that Init.bnk is in game\base\wwise\Windows, that your
  SoundBanks are listed in banks.txt, and that you use Wwise 2024.1.18.
- One sound is silent: run wwise_missing in the console.
- The game runs too fast: start it with a launcher from this folder. They turn off vsync,
  which causes this on fast displays.


LICENSES
The game is dhewm3, based on the Doom 3 source code, under the GNU GPL version 3: see
COPYING.txt. Source code: https://github.com/Dreezn/dhewm3_Wwise
It contains the Wwise sound engine, (c) Audiokinetic Inc. This package holds no Doom 3
game data and no Doom 3 audio: you use your own copy of the game. Do not pass it on.
