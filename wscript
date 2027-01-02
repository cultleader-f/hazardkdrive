#! /usr/bin/env python
# encoding: utf-8
# hazardkdrive with waf: the Linux build (SDL3), with the game SDKs' cgame and fgame.
# Windows builds with hazardkdrive.sln (MSBuild).
#
#   ./waf configure [--sdl3=<SDL3 prefix>]
#   ./waf build
#   ./waf install --destdir=<folder>
#
# install puts hazardkdrive in <folder>, FAKK2's cgame.so and game.so in
# <folder>/fakk and Alice's cgame.so and fgame.so in <folder>/base, the
# layout of the games' folders. Without --sdl3, SDL3 comes from pkg-config.

from waflib import Logs
import os

VERSION = '0.1'
APPNAME = 'kdrive'
top = '.'
default_prefix = '/'

# the game SDKs (git submodules); a missing one is skipped
GAME_SDKS = [
	'game_sdks/fakk2_sdk/source/source/cgame',
	'game_sdks/fakk2_sdk/source/source/fgame',
	'game_sdks/alice_sdk/cgame',
	'game_sdks/alice_sdk/fgame',
]

def game_sdks(ctx):
	return [d for d in GAME_SDKS if os.path.isfile(os.path.join(ctx.path.abspath(), d, 'wscript'))]

def options(opt):
	opt.load('compiler_c compiler_cxx subproject clang_compilation_database')
	opt.add_option('--sdl3', action = 'store', dest = 'SDL3', default = None,
		help = 'SDL3 install prefix (include/ and lib/), instead of pkg-config')
	opt.add_option('--disable-game-sdks', action = 'store_true', dest = 'NO_GAME_SDKS', default = False,
		help = 'build the engine only [default: %(default)s]')
	opt.add_subproject(game_sdks(opt))

def configure(conf):
	conf.load('fwgslib compiler_c compiler_cxx subproject enforce_pic force_32bit clang_compilation_database')

	if conf.env.DEST_OS == 'win32':
		conf.fatal('Windows builds with hazardkdrive.sln (MSBuild)')

	# the engine is 32-bit: the renderer and the game libraries share
	# structures with it that hold pointers as 32-bit values
	conf.force_32bit()
	conf.check_pic(True)

	flags = ['-O2', '-g', '-fno-strict-aliasing']
	conf.env.append_unique('CFLAGS', flags)
	conf.env.append_unique('CXXFLAGS', flags + ['-std=gnu++17'])

	# the game libraries are unloaded between maps to get fresh static data.
	# GCC's unique symbols (static locals of inline functions) make dlclose
	# keep them loaded. Set here: the SDKs' top wscripts aren't used
	if conf.env.CXX_NAME == 'gcc':
		conf.env.append_unique('CXXFLAGS', ['-fno-gnu-unique'])

	# the game libraries must call their own functions: kdrive exports its
	# symbols (-rdynamic) and ELF would pick its COM_Parse, va, ... over theirs
	for var in ('LINKFLAGS_cshlib', 'LINKFLAGS_cxxshlib'):
		conf.env.append_unique(var, ['-Wl,-Bsymbolic'])

	# cgame.so, not libcgame.so
	for pat in ('cshlib_PATTERN', 'cxxshlib_PATTERN'):
		if conf.env[pat].startswith('lib'):
			conf.env[pat] = conf.env[pat][3:]

	conf.check_cc(lib = 'm', uselib_store = 'M')

	if conf.options.SDL3:
		prefix = os.path.abspath(conf.options.SDL3)
		conf.env.INCLUDES_SDL3 = [os.path.join(prefix, 'include')]
		conf.env.LIBPATH_SDL3 = [os.path.join(prefix, 'lib')]
		conf.env.LIB_SDL3 = ['SDL3']
		conf.check_cc(header_name = 'SDL3/SDL.h', use = 'SDL3 M', msg = 'Checking for SDL3 in ' + prefix)
	else:
		conf.check_cfg(package = 'sdl3', args = '--cflags --libs', uselib_store = 'SDL3')

	conf.env.GAME_SDKS = [] if conf.options.NO_GAME_SDKS else game_sdks(conf)
	for d in GAME_SDKS:
		if d not in conf.env.GAME_SDKS:
			Logs.warn('%s: skipped' % d)
	conf.add_subproject(conf.env.GAME_SDKS)

def build(bld):
	if bld.is_install and not bld.options.destdir:
		bld.fatal('Set the install destination directory using --destdir option')

	# win32/ is the Windows build's; the renderer's win_* files build on
	# Linux too (their Win32 parts are behind USE_SDL or _WIN32)
	source = bld.path.ant_glob([
		'qcommon/*.c',
		'client/*.c',
		'server/*.c',
		'renderer/*.c',
		'renderer/*.cpp',
		'uilib/*.cpp',
		'sdl/*.c',
		'sys/*.c',
	])

	includes = ['qcommon', 'client', 'server', 'renderer', 'extern/openal-soft/include', 'extern/dr_libs']
	compat = ['-include', bld.path.find_node('sys/compat_msvc.h').abspath()]

	bld.program(target = 'kdrive',
		features = 'c cxx cxxprogram',
		source = source,
		defines = ['USE_SDL'],
		includes = includes,
		cflags = compat,
		cxxflags = compat,
		# -rdynamic: function names in the crash report's backtrace
		linkflags = ['-rdynamic', '-Wl,--no-undefined'],
		rpath = ['$ORIGIN'],	# libSDL3.so next to kdrive
		use = 'SDL3 M',
		install_path = '${PREFIX}')

	bld.add_subproject(bld.env.GAME_SDKS)
