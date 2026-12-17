# OpenAL Soft 1.25.2

Files taken unchanged from the official binary release `openal-soft-1.25.2-bin.zip`,
in the folder layout every library in `extern/` uses (one folder per platform and
architecture; the release's `bin/Win32` and `libs/Win32` became `windows-x86`, its
`Win64` folders `windows-x64`):

- `include/AL/` - headers, the same for every platform. hazardkdrive compiles against these only.
- `windows-x86/`, `windows-x64/`:
  - `soft_oal.dll` - the OpenAL Soft library. The build copies the one for the
    target platform next to `kdrive.exe`, renamed `OpenAL32.dll`, as the release's
    `readme.txt` describes for use without the router.
  - `OpenAL32.lib`, `OpenAL32.def` - MSVC import library. Not linked: hazardkdrive loads
    `OpenAL32.dll` at run time and falls back to its own mixer when it is missing.
- `COPYING`, `LICENSE-pffft`, `readme.txt` - from the release (`readme.txt` names the
  release's own folders).

Other platforms (planned): Linux uses the distribution's OpenAL Soft package; a
`linux-x86/` folder only if a 32-bit build needs one built from source. Android has
no official binaries, so its build compiles OpenAL Soft from source.

OpenAL Soft is licensed under the GNU LGPL version 2 or later (see `COPYING`).
Source code: https://github.com/kcat/openal-soft (tag `1.25.2`),
home page: https://openal-soft.org/

When distributing hazardkdrive with `OpenAL32.dll`, include `COPYING` and this note.

To update: replace these files with the same ones from a newer release (moving
`bin/` and `libs/` into the platform folders as above) and update the version above.
