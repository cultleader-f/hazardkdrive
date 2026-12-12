![Logo](./resources/logo.png)

# The Hazard K-Drive
> **"The evil green orb might have given you the heebie-jeebies - but this in nothing more than a ketogenic funzone."**

An open-source patchwork of the id Tech 3 engine powering classic dark-fantasy and third-person action adventures.
Built on the foundations laid out by the [realice](https://github.com/FWGS/realice) project.

## Checklists, we all love checklists!
engine todo:
- [x] support FAKK2 BSP version 12 maps
- [x] support Alice BSP version 42 maps
- [x] (huge) add tiki model support (`qcommon/tiki.c`: `.tik`, `.skb`, `.ska`, `.tan`, anims, tags, aliases)
- [x] (tedious) direct native DLL ABI (`GetGameAPI` / `GetCGameAPI` via `sv_fgame 1` / `cl_fgame 1`, coexisting with Q3A VM fallback)
- [x] (huge) integrate fakk2-sdk DLLs (`fgamex86.dll` + `cgamex86.dll` running live with cutscenes, doors/triggers, `gamemap` transitions, MP3/ADPCM audio)
- [ ] drop the Q3A harness: Q3A game/cgame/UI, the VM, Q3A assets
- [ ] get rid of legacy unix/win32/macos code, port to SDL3

renderer todo:
- [x] support FAKK2 BSP version 12 maps
- [x] support Alice BSP version 42 maps
- [x] implement missing shader options (see shader_manual_new.doc from fakk2-sdk)
- [x] implement multitexturing path (if mtex in shaders)
- [x] implement actual drawing of these shader options

UI todo:
- [x] 2D rendering fixed with `renderer/` `Draw_SetColor`, `Draw_StretchPic`, `DrawBox`, `SetFull2DWindow`
- [x] native `.urc` UI (`uilib/`, modeled on OpenMOHAA's uilib): Alice and FAKK2 menus, HUDs, FAKK2 inventory

## How to run:
What I basically do at this point is copy selected files from FAKK2 or Alice game data into Q3A folder,
this way I don't have to implement all stuff at once by relying on Q3A assets temporarily.

## Third-Party Libraries & Disclaimer

This repository includes the following third-party libraries:
- single-header audio decoding libraries from [dr_libs](https://github.com/mackron/dr_libs) by David Reid (mackron), dual-licensed under the Public Domain (Unlicense) and MIT No Attribution (MIT-0):
  - `client/dr_mp3.h` — MP3 audio decoding (used for dialog and sound playback)
  - `client/dr_wav.h` — WAV audio decoding (including MS-ADPCM / IMA-ADPCM and stereo downmixing)

## AI Tools disclaimer:
AI was shamelessly and repeatedly fed to the green orb to produce this patchwork contraption.<br>
Reader discretion is **mandatory**.


![Logo simple](./resources/logo_simple.png)
> **"We are all mad down here - but some of us brought much bigger blades."**
