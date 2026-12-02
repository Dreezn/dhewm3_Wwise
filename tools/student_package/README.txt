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
     Init.bnk must end up directly in that folder, with "Event" and "Media" next to it.
   - Turn on auto-defined SoundBanks, for all events.
   - Turn on JSON metadata and the estimated duration. The game reads from them how long
     your radio messages last.
3. Make an event (see part 3) and generate the SoundBanks.
4. Start "Play with Wwise.bat" or "Play Underground with Wwise.bat".

Quit the game before you generate SoundBanks, and start it again after.

Using your own (user-defined) SoundBanks instead? Write their names in
game\base\wwise\Windows\banks.txt, one per line.


3. NAMING
The game asks for a sound by its Doom name. Your event is Play_ plus that name:
       Doom sound      player_rocket_explode
       Wwise event     Play_player_rocket_explode
Your assignment lists the events you need. A sound without an event stays silent, and
the game goes on. Distances in Wwise are in metres.

A few sounds loop in one place and play once in another. For those the game uses
Play_<name>_Loop for the loop, if you made that event next to Play_<name>.

The game sets these Game Parameters. Make them in your project, with exactly these
names, if you want to use them:
   RTPC_Volume          per sound   -96 to 24 dB   volume change by the level
   RTPC_Fade            per sound   -96 to 0 dB    fades
   RTPC_Spatialization  per sound   0 to 100       0 = no panning
   RTPC_SoundClass0 to RTPC_SoundClass3
                        global      -96 to 0 dB    fades in cutscenes and menus
   RTPC_MasterVolume    global      -96 to 12 dB   the volume slider in the menu
Without RTPC_MasterVolume on your master bus, the volume slider does nothing.

The mounted flashlight has two events for you to design:
   Play_mounted_flashlight_on    Play_mounted_flashlight_off


4. EFFECTS AND PLUG-INS
@EFFECTS@


5. IN THE GAME
   L           mounted flashlight on and off (change the key in settings.bat)
   F8          saves, then restarts the game at the same spot with the other sound
               engine: compare your sounds with the originals
   Shift+Esc   opens the console. Useful commands:
                 wwise_missing   the sounds that had no event
                 wwise_banks     which event banks are loaded
   To profile the running game, use Remote > Connect to Platform in Wwise.

Savegames: this package keeps its own, in Documents\My Games\dhewm3\flashlight. Savegames
from a normal Doom 3 do not show up.


6. IF SOMETHING IS WRONG
- "There are no SoundBanks yet": Init.bnk is not in game\base\wwise\Windows. Check the
  output folder in Wwise and generate again.
- You hear the original sounds with Wwise: the banks could not be loaded. Check your
  Wwise version.
- One sound is silent: run wwise_missing in the console and compare the name with yours.
- The game runs too fast: start it with a launcher from this folder. They turn off vsync,
  which causes this on fast displays.


LICENSES
The game is dhewm3, based on the Doom 3 source code, under the GNU GPL version 3: see
COPYING.txt. Source code: https://github.com/Dreezn/dhewm3_Wwise
It contains the Wwise sound engine, (c) Audiokinetic Inc. This package holds no Doom 3
game data and no Doom 3 audio: you use your own copy of the game. Do not pass it on.
