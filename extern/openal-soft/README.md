# OpenAL Soft 1.25.2

Files taken unchanged from the official binary release `openal-soft-1.25.2-bin.zip`,
keeping its folder layout:

- `include/AL/` - headers. hazardkdrive compiles against these only.
- `bin/Win32/soft_oal.dll`, `bin/Win64/soft_oal.dll` - the OpenAL Soft library.
  The build copies the one for the target platform next to `kdrive.exe`, renamed
  `OpenAL32.dll`, as the release's `readme.txt` describes for use without the router.
- `libs/Win32/`, `libs/Win64/` - MSVC import libraries. Not linked: hazardkdrive loads
  `OpenAL32.dll` at run time and falls back to its own mixer when it is missing.
- `COPYING`, `LICENSE-pffft`, `readme.txt` - from the release.

OpenAL Soft is licensed under the GNU LGPL version 2 or later (see `COPYING`).
Source code: https://github.com/kcat/openal-soft (tag `1.25.2`),
home page: https://openal-soft.org/

When distributing realice with `OpenAL32.dll`, include `COPYING` and this note.

To update: replace these files with the same ones from a newer release and update
the version above.
