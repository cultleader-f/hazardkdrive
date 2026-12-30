![Logo](./resources/logo.png)

# The Hazard K-Drive
> **"The evil green orb might have given you the heebie-jeebies - but this is nothing more than a ketogenic funzone."**

An open-source patchwork of the id Tech 3 engine powering classic dark-fantasy and third-person action adventures.
Built on the foundations laid out by the [realice](https://github.com/FWGS/realice) project.

## Checklists, we all love checklists!
engine todo:
- [x] support FAKK2 BSP version 12 maps
- [x] support Alice BSP version 42 maps
- [x] add tiki model support (`qcommon/tiki.c`: `.tik`, `.skb`, `.ska`, `.tan`, anims, tags, aliases)
- [x] direct native DLL ABI (`GetGameAPI` / `GetCGameAPI`: `server/sv_game_api.c`, `client/cl_cgame_api.c`)
- [x] integrate fakk2-sdk DLLs (`(f)gamex86.dll` + `cgamex86.dll` running live with cutscenes, doors/triggers, gamemap transitions, MP3/ADPCM audio)
- [x] drop the Q3A harness: Q3A game/cgame/UI, the VM, Q3A assets
- [x] OpenAL Soft sound: 3D world sounds, HRTF for headphones, speaker layouts, FAKK2's room reverb (software mixer as fallback)
- [x] controller support through SDL3: analog movement and camera, menus, rebindable buttons
- [x] SDL3 port: window, OpenGL context, input, controllers and the software mixer's output, on Windows and Linux
- [ ] get rid of legacy unix/win32/macos code

renderer todo:
- [x] support FAKK2 BSP version 12 maps
- [x] support Alice BSP version 42 maps
- [x] implement missing shader options (see shader_manual_new.doc from fakk2-sdk)
- [x] implement multitexturing path (if mtex in shaders)
- [x] implement actual drawing of these shader options

UI todo:
- [x] 2D rendering fixed with `renderer/` `Draw_SetColor`, `Draw_StretchPic`, `DrawBox`, `SetFull2DWindow`
- [x] native `.urc` UI (`uilib/`, modeled on OpenMOHAA's uilib): Alice and FAKK2 menus, HUDs, FAKK2 inventory

validation:
- [x] FAKK2: full playthrough (win10)
- [ ] Alice: full playthrough

## How to run:
1. Make a new game folder and copy the game's asset folder there (`fakk` for FAKK2, `base` for Alice)
   - this is needed because I'm supplying my own FAKK2 SDK (cgamex86.dll and gamex86.dll) and they overwrite the originals, which even if compatible, yours may contain widescreen fixes - they break this engine, better keep a copy
2. Unzip the game's Release archive (`hazardkdrive-fakk2-...` or `hazardkdrive-alice-...`) into that new folder. You should have now:
   - `fakk` folder, with this engine's `gamex86.dll` and `cgamex86.dll` in it, or `base` folder
   - `kdrive.exe`
   - `kdrive.pdb`
   - `OpenAL32.dll`
   - `SDL3.dll`
3. Start `kdrive.exe` and play
   - the engine autodetects the game from those asset folders (`fakk` for FAKK2, `base` for Alice); game can also be forced with `+set com_game fakk` or `+set com_game alice`.

## Notes:
- ui_hudScale will shrink the UI if set to a value less than 1.0
- ui_mouseSpeed can increase or decrease the menu movement speed of the mouse
- ui_hoversounds if 0, silences julie's voice when moving over menu items
- ui_menumusic if 0, turns off the music in the main menu

## Sound:
With `OpenAL32.dll` sound plays through OpenAL Soft with HRTF and room reverb.
- select Headphones turn on HRTF, which lets you hear where a sound comes from (s_speaker_type 1)
- s_reverb plays the room reverb that FAKK2's levels set (default 1, 0 turns it off)
- by default the sound follows the system's default output device. To pick another one, enter `s_info` in the console to list the devices, then set s_alDevice to the full name from the list and restart the sound (`s_alDevice ""` goes back to the default):
```
s_alDevice "OpenAL Soft on Headphones (My Headset)"
snd_restart
```

## Controller support:
Any controller SDL3 recognizes works, and you can plug it in at any time.
- left stick: move (how far you push it sets the speed)
- right stick: turn and look
- D-pad or left stick: move through the menus; `A` selects, `B` goes back
- `Start`: opens and closes the menu and skips cinematics, like Escape (can't be rebound)

The other buttons have no default bindings. Bind them in the game's controls menu or in the console, for example for FAKK2:
```
bind PAD_A "+moveup"
bind PAD_B "+movedown"
bind PAD_X "+use"
bind PAD_Y "warpinv health"
bind PAD_LT "+attackleft"
bind PAD_RT "+attackright"
bind PAD_LB "holster"
bind PAD_RB "warpinv bigguns"
bind PAD_UP "warpinv swords"
bind PAD_DOWN "warpinv explosives"
bind PAD_LEFT "warpinv defense"
bind PAD_RIGHT "warpinv guns"
bind PAD_BACK "savegame quick"
bind PAD_GUIDE "loadgame quick"
```
The buttons are named after the Xbox layout: `PAD_A`, `PAD_B`, `PAD_X`, `PAD_Y`, `PAD_LB`, `PAD_RB`, `PAD_LT`, `PAD_RT`, `PAD_LS`, `PAD_RS` (stick clicks), `PAD_BACK`, `PAD_GUIDE`, `PAD_UP`, `PAD_DOWN`, `PAD_LEFT`, `PAD_RIGHT`.

Settings:
- in_gamepad 0 turns the controller off (default 1)
- in_padDeadzone sets the sticks' dead zone (default 0.2)
- in_padMoveSnap snaps movement to straight forward, back, left or right within this many degrees (default 20, 0 is off)
- j_yaw and j_pitch scale the camera speed; a negative value inverts the axis (j_pitch -1 inverts up and down)

## The "Family-Friendly" SFW Initiative (Sponsored by the Normalization Commission)
Welcome to the new, legally compliant, 100% wholesome [Julie](./resources/fakk/julie_sfw_skins.md)!

After rigorous testing by the Normalization Commission, Julie has been generously retrofitted with the minimum required square inches of non-mesh fabric necessary to prevent immediate planetary censure. Get your SFW skin collection from [here](./resources/fakk/pak8.pk3).
- **Compliance Status**: Approved (with vigorous eye-rolling from the Oversight Committee).
- **Objectification Rating**: Officially regulated to bureaucratic standards.
- **Modesty Level**: We tried. God knows we tried.

Any complaints regarding remaining aerodynamic properties should be submitted in triplicate to the nearest airlock.

## Third-Party Libraries & Disclaimer

This repository includes the following third-party libraries:
- single-header audio decoding libraries from [dr_libs](https://github.com/mackron/dr_libs) by David Reid (mackron), dual-licensed under the Public Domain (Unlicense) and MIT No Attribution (MIT-0), in `extern/dr_libs/`:
  - `dr_mp3.h` — MP3 audio decoding (used for dialog and sound playback)
  - `dr_wav.h` — WAV audio decoding (including MS-ADPCM / IMA-ADPCM and stereo downmixing)
- [OpenAL Soft](https://openal-soft.org/) 1.25.2 by Chris Robinson and contributors, LGPL 2 or later: headers and the official Windows binaries in `extern/openal-soft/` (see its `README.md`); the build copies `soft_oal.dll` next to `kdrive.exe` as `OpenAL32.dll`, loaded at run time
- [SDL](https://libsdl.org/) 3.4.22 by Sam Lantinga and contributors, zlib licence: headers and the official Windows binaries in `extern/SDL3/` (see its `README.md`), used for the window, input, controllers and the software mixer's output; the build copies `SDL3.dll` next to `kdrive.exe`, which needs it to start

## AI Tools disclaimer:
AI was shamelessly and repeatedly fed to the green orb to produce this patchwork contraption.<br>
Reader discretion is **mandatory**.


![Logo simple](./resources/logo_simple.png)
> **"We are all mad down here - but some of us brought much bigger blades."**
