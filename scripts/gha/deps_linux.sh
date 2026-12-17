#!/bin/bash
# GitHub Actions, ubuntu-22.04: the i386 toolchain and SDL3's build
# dependencies, and the SDL3 source (SDL_VERSION, set by the workflow).
set -euo pipefail

cd "$GITHUB_WORKSPACE"

sudo dpkg --add-architecture i386
sudo apt-get update
sudo apt-get install -y aptitude	# resolves the :i386 packages more reliably than apt

# SDL3 loads most of these at run time; the build needs their headers.
# X11 and Wayland video, ALSA and PulseAudio audio, udev for gamepads.
SDL_DEPS="libasound2-dev libpulse-dev libx11-dev libxext-dev libxrandr-dev \
	libxcursor-dev libxfixes-dev libxi-dev libxss-dev libxtst-dev libwayland-dev \
	libxkbcommon-dev libdrm-dev libgbm-dev libgl1-mesa-dev libgles2-mesa-dev \
	libegl1-mesa-dev libdbus-1-dev libudev-dev"

# shellcheck disable=SC2086 # the lists split on purpose
sudo aptitude install -y gcc-multilib g++-multilib cmake ninja-build pkg-config \
	wayland-protocols ${SDL_DEPS//-dev/-dev:i386}

wget -qO- "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VERSION/SDL3-$SDL_VERSION.tar.gz" | tar -xzf -
mv "SDL3-$SDL_VERSION" SDL3_src
