# SDL 3.4.22

Files taken unchanged from the official development release
`SDL3-devel-3.4.22-VC.zip` (git revision `4efb4a0d95e8187a77f2574d197e6843e483c5bf`),
in the folder layout every library in `extern/` uses (one folder per platform and
architecture):

- `include/SDL3/` - headers, the same for every platform.
- `windows-x86/`, `windows-x64/` - `SDL3.dll` and its MSVC import library `SDL3.lib`
  (the release's `lib/x86` and `lib/x64`).
- `LICENSE.txt` - from the release.

Left out of the release: the `.pdb` debug symbols (about 15 MB each, only needed to
debug inside SDL), `SDL3_test.lib`, the `arm64` (Windows on ARM) folder and the
CMake files.

hazardkdrive uses it for the window, the OpenGL context, input, controllers and the
software mixer's output. The build links `SDL3.lib` and copies the `SDL3.dll` for the target platform next to
`kdrive.exe`, which needs it to start.

Other platforms (planned): Linux uses the distribution's SDL3 package; a
`linux-x86/` folder only if a 32-bit build needs one built from source. Android uses
the `.aar` from `SDL3-devel-<version>-android.zip`, in an `android/` folder.

SDL is licensed under the zlib licence (see `LICENSE.txt`).
Source code: https://github.com/libsdl-org/SDL (tag `release-3.4.22`),
home page: https://libsdl.org/

To update: replace these files with the same ones from a newer `SDL3-devel-*-VC.zip`
and update the version and revision above.
