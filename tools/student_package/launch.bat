@echo off
rem Started by the Play launchers: launch.bat <wwise or openal> [map]
setlocal
cd /d "%~dp0"
call "%~dp0settings.bat"
if not "%DOOM3%"=="" goto check
set STEAM=
for /f "tokens=1,2,*" %%a in ('%SystemRoot%\System32\reg.exe query HKCU\Software\Valve\Steam /v SteamPath 2^>nul') do if "%%a"=="SteamPath" set "STEAM=%%c"
if exist "%STEAM%\steamapps\common\Doom 3\base\pak000.pk4" set "DOOM3=%STEAM%\steamapps\common\Doom 3"
if not "%DOOM3%"=="" goto check
if exist "%ProgramFiles(x86)%\Steam\steamapps\common\Doom 3\base\pak000.pk4" set "DOOM3=%ProgramFiles(x86)%\Steam\steamapps\common\Doom 3"
:check
if exist "%DOOM3%\base\pak000.pk4" goto found
echo Doom 3 was not found.
echo Open settings.bat in Notepad and fill in your Doom 3 folder after DOOM3=
echo It is the folder that holds "base" with pak000.pk4. The BFG Edition does not work.
pause
exit /b 1
:found
if not "%1"=="wwise" goto start
if exist "game\base\wwise\Windows\Init.bnk" goto start
echo There are no SoundBanks yet: no Init.bnk in game\base\wwise\Windows.
echo Generate your SoundBanks first, see README.txt. Without them the game
echo would play its original sounds.
pause
exit /b 1
:start
set "MODS=%CD%\game\mods"
set "MODS=%MODS:\=/%"
set "DOOM3=%DOOM3:\=/%"
set ARGS=+set fs_basepath "%DOOM3%" +set fs_cdpath "%MODS%" +set fs_game flashlight +set s_backend %1 +set r_swapInterval 0 +set com_allowConsole 1 +bind %FLASHLIGHT_KEY% _button5
if not "%RADIO_MUTE%"=="" set ARGS=%ARGS% +set g_radioChatterMute "%RADIO_MUTE%"
if not "%2"=="" set ARGS=%ARGS% +map %2
cd game
start "" "%CD%\dhewm3.exe" %ARGS%
