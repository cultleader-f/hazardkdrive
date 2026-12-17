hazardkdrive for Linux (i386)
========================

hazardkdrive is a 32-bit program. On a 64-bit Ubuntu (22.04 or later) or Debian,
install the 32-bit libraries it needs once:

  sudo dpkg --add-architecture i386
  sudo apt update
  sudo apt install libc6:i386 libstdc++6:i386 libgl1:i386 libgl1-mesa-dri:i386 \
      libegl1:i386 libx11-6:i386 libxext6:i386 libxcursor1:i386 libxi6:i386 \
      libxrandr2:i386 libxss1:i386 libxfixes3:i386 libxtst6:i386 libxkbcommon0:i386 \
      libwayland-client0:i386 libwayland-cursor0:i386 libwayland-egl1:i386 \
      libasound2:i386 libpulse0:i386 libudev1:i386 libdbus-1-3:i386 \
      libopenal1:i386

libopenal1:i386 is optional: without it, sound plays through SDL (the
software mixer).

Installing
----------

FAKK2: copy kdrive and libSDL3.so.0 into the game's folder (the one with
fakk/ in it), and fakk/cgame.so and fakk/fgame.so into its fakk/ folder.

Alice: copy kdrive and libSDL3.so.0 into the game's folder (the one with
base/ in it), and base/cgame.so and base/fgame.so into its base/ folder.

Running
-------

Start kdrive from the game's folder:

  cd <game folder>
  ./kdrive

or from anywhere with +set fs_basepath <game folder>.

Linux file names are case-sensitive. The games' pk3 files are fine; a loose
file whose name differs in case from what the game asks for is not found.

If kdrive crashes it writes kdrive_crash.txt in the folder it was started
from, with a backtrace. Please include it, and qconsole.log (+set logfile 2),
when reporting a problem.
