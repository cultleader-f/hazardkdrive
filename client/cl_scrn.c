/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.

This file is part of Quake III Arena source code.

Quake III Arena source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Quake III Arena source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Foobar; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/
// cl_scrn.c -- master for refresh, status bar, console, chat, notify, etc

#include "client.h"

qboolean scr_initialized; // ready to draw

cvar_t   *cl_timegraph;
cvar_t   *cl_debuggraph;
cvar_t   *cl_graphheight;
cvar_t   *cl_graphscale;
cvar_t   *cl_graphshift;

/*
================
SCR_DrawNamedPic

Coordinates are 640*480 virtual values
=================
*/
void SCR_DrawNamedPic( float x, float y, float width, float height, const char *picname )
{
	qhandle_t hShader;

	assert( width != 0 );

	hShader = re.RegisterShader( picname );
	SCR_AdjustFrom640( &x, &y, &width, &height );
	re.DrawStretchPic( x, y, width, height, 0, 0, 1, 1, hShader );
}

/*
================
SCR_AdjustFrom640

Adjusted for resolution and screen aspect ratio
================
*/
void SCR_AdjustFrom640( float *x, float *y, float *w, float *h )
{
	float xscale;
	float yscale;

#if 0
	// adjust for wide screens
	if( cls.glconfig.vidWidth * 480 > cls.glconfig.vidHeight * 640 )
	{
		*x += 0.5 * ( cls.glconfig.vidWidth - ( cls.glconfig.vidHeight * 640 / 480 ));
	}
#endif

	// scale for screen sizes
	xscale = cls.glconfig.vidWidth / 640.0;
	yscale = cls.glconfig.vidHeight / 480.0;
	if( x )
	{
		*x *= xscale;
	}
	if( y )
	{
		*y *= yscale;
	}
	if( w )
	{
		*w *= xscale;
	}
	if( h )
	{
		*h *= yscale;
	}
}

/*
================
SCR_FillRect

Coordinates are 640*480 virtual values
=================
*/
void SCR_FillRect( float x, float y, float width, float height, const float *color )
{
	re.SetColor( color );

	SCR_AdjustFrom640( &x, &y, &width, &height );
	re.DrawStretchPic( x, y, width, height, 0, 0, 0, 0, cls.whiteShader );

	re.SetColor( NULL );
}

/*
================
SCR_DrawPic

Coordinates are 640*480 virtual values
=================
*/
void SCR_DrawPic( float x, float y, float width, float height, qhandle_t hShader )
{
	SCR_AdjustFrom640( &x, &y, &width, &height );
	re.DrawStretchPic( x, y, width, height, 0, 0, 1, 1, hShader );
}

/*
** SCR_LoadConsoleFont
** The console and the chat line draw on a grid of fixed cells, with the
** game's own characters: FAKK2 ships a grid charset, gfx/2d/bigchars (pak0,
** with its shader in gfx.shader); Alice has none, and its own console draws
** with the courier-14 Ritual font, which is monospaced (ref: b590aed6).
** FAKK2's monospaced font (courier) has no image.
*/
void SCR_LoadConsoleFont( void )
{
	const char *name = "courier-14";
	float      h = 0.0f;

	cls.charSetShader = 0;
	cls.consoleFont = NULL;
	if( Com_TargetGame() != GAME_ALICE )
	{
		cls.charSetShader = re.RegisterShader( "gfx/2d/bigchars" );
		return;
	}

	cls.consoleFont = re.LoadFont( name );
	if( cls.consoleFont )
	{
		h = re.GetFontHeight( cls.consoleFont );
	}
	if( h <= 0.0f )
	{
		Com_Printf( S_COLOR_YELLOW "WARNING: no console font %s, the console shows no text\n", name );
		cls.consoleFont = NULL;
		return;
	}
	cls.consoleFontHeight = h;
}

/*
** FAKK2's charset (gfx/2d/bigchars) is Quake 3's layout: its upper half
** holds graphics and a second and a serif alphabet, no accented letters (a
** Latin-1 'é', 0xE9, would draw the serif 'I'). The Latin-1 letters
** 0xC0-0xFF draw as their base letter instead.
*/
static const char scr_latin1Base[64] =
	"AAAAAAACEEEEIIII" "DNOOOOOxOUUUUYPs"
	"aaaaaaaceeeeiiii" "dnooooo/ouuuuypy";

/*
** SCR_DrawFontChar
** One character in a w x h cell at screen pixel (x, y). From the charset:
** its cell (16 x 16 grid, cell = code). From the font: scaled to the cell's
** height, centred, squeezed if wider than the cell; 10 and 11 are the input
** cursor (insert, overstrike), which the font has no glyph for.
*/
static void SCR_DrawFontChar( float x, float y, float w, float h, int ch )
{
	char  text[2];
	float glyphWidth, heightScale, widthScale;
	float frow, fcol;

	ch &= 255;
	if( ch == ' ' )
	{
		return;
	}
	if( cls.charSetShader )
	{
		if( ch >= 0xC0 )
		{
			ch = (unsigned char)scr_latin1Base[ch - 0xC0];
		}
		frow = ( ch >> 4 ) * 0.0625f;
		fcol = ( ch & 15 ) * 0.0625f;
		re.DrawStretchPic( x, y, w, h, fcol, frow, fcol + 0.0625f, frow + 0.0625f, cls.charSetShader );
		return;
	}
	if( !cls.consoleFont )
	{
		return;
	}
	if( ch == 11 )
	{
		re.DrawStretchPic( x, y, w, h, 0, 0, 1, 1, cls.whiteShader );
		return;
	}
	if( ch == 10 )
	{
		ch = '_';
	}
	text[0] = (char)ch;
	text[1] = 0;
	glyphWidth = re.GetFontStringWidth( cls.consoleFont, text );
	if( glyphWidth <= 0.0f )
	{
		return;
	}
	heightScale = h / cls.consoleFontHeight;
	widthScale = heightScale;
	if( glyphWidth * widthScale > w )
	{
		widthScale = w / glyphWidth;
	}
	x += 0.5f * ( w - glyphWidth * widthScale );
	re.DrawString( cls.consoleFont, text, x, y, 0.0f, 0.0f, 0.0f, widthScale, heightScale, 1 );
}

/*
** SCR_DrawChar
** chars are drawn at 640*480 virtual screen size
*/
static void SCR_DrawChar( int x, int y, float size, int ch )
{
	float ax, ay, aw, ah;

	if( y < -size )
	{
		return;
	}

	ax = x;
	ay = y;
	aw = size;
	ah = size;
	SCR_AdjustFrom640( &ax, &ay, &aw, &ah );
	SCR_DrawFontChar( ax, ay, aw, ah, ch );
}

/*
** SCR_DrawSmallChar
** small chars are drawn at native screen resolution
*/
void SCR_DrawSmallChar( int x, int y, int ch )
{
	if( y < -SMALLCHAR_HEIGHT )
	{
		return;
	}

	SCR_DrawFontChar( x, y, SMALLCHAR_WIDTH, SMALLCHAR_HEIGHT, ch );
}

/*
==================
SCR_DrawBigString[Color]

Draws a multi-colored string with a drop shadow, optionally forcing
to a fixed color.

Coordinates are at 640 by 480 virtual resolution
==================
*/
void SCR_DrawStringExt( int x, int y, float size, const char *string, float *setColor, qboolean forceColor )
{
	vec4_t     color;
	const char *s;
	int xx;

	// draw the drop shadow
	color[0] = color[1] = color[2] = 0;
	color[3] = setColor[3];
	re.SetColor( color );
	s = string;
	xx = x;
	while( *s )
	{
		if( Q_IsColorString( s ))
		{
			s += 2;
			continue;
		}
		SCR_DrawChar( xx + 2, y + 2, size, *s );
		xx += size;
		s++;
	}


	// draw the colored text
	s = string;
	xx = x;
	re.SetColor( setColor );
	while( *s )
	{
		if( Q_IsColorString( s ))
		{
			if( !forceColor )
			{
				Com_Memcpy( color, g_color_table[ColorIndex( *( s + 1 ))], sizeof( color ));
				color[3] = setColor[3];
				re.SetColor( color );
			}
			s += 2;
			continue;
		}
		SCR_DrawChar( xx, y, size, *s );
		xx += size;
		s++;
	}
	re.SetColor( NULL );
}

void SCR_DrawBigString( int x, int y, const char *s, float alpha )
{
	float color[4];

	color[0] = color[1] = color[2] = 1.0;
	color[3] = alpha;
	SCR_DrawStringExt( x, y, BIGCHAR_WIDTH, s, color, qfalse );
}

void SCR_DrawBigStringColor( int x, int y, const char *s, vec4_t color )
{
	SCR_DrawStringExt( x, y, BIGCHAR_WIDTH, s, color, qtrue );
}

/*
==================
SCR_DrawSmallString[Color]

Draws a multi-colored string with a drop shadow, optionally forcing
to a fixed color.

Coordinates are at 640 by 480 virtual resolution
==================
*/
void SCR_DrawSmallStringExt( int x, int y, const char *string, float *setColor, qboolean forceColor )
{
	vec4_t     color;
	const char *s;
	int xx;

	// draw the colored text
	s = string;
	xx = x;
	re.SetColor( setColor );
	while( *s )
	{
		if( Q_IsColorString( s ))
		{
			if( !forceColor )
			{
				Com_Memcpy( color, g_color_table[ColorIndex( *( s + 1 ))], sizeof( color ));
				color[3] = setColor[3];
				re.SetColor( color );
			}
			s += 2;
			continue;
		}
		SCR_DrawSmallChar( xx, y, *s );
		xx += SMALLCHAR_WIDTH;
		s++;
	}
	re.SetColor( NULL );
}

/*
** SCR_Strlen -- skips color escape codes
*/
static int SCR_Strlen( const char *str )
{
	const char *s = str;
	int count = 0;

	while( *s )
	{
		if( Q_IsColorString( s ))
		{
			s += 2;
		}
		else
		{
			count++;
			s++;
		}
	}

	return count;
}

/*
** SCR_GetBigStringWidth
*/
int SCR_GetBigStringWidth( const char *str )
{
	return SCR_Strlen( str ) * 16;
}

// ===============================================================================

/*
=================
SCR_DrawDemoRecording
=================
*/
void SCR_DrawDemoRecording( void )
{
	char string[1024];
	int  pos;

	if( !clc.demorecording )
	{
		return;
	}
	if( clc.spDemoRecording )
	{
		return;
	}

	pos = FS_FTell( clc.demofile );
	sprintf( string, "RECORDING %s: %ik", clc.demoName, pos / 1024 );

	SCR_DrawStringExt( 320 - strlen( string ) * 4, 20, 8, string, g_color_table[7], qtrue );
}

/*
===============================================================================

DEBUG GRAPH

===============================================================================
*/

typedef struct
{
	float value;
	int   color;
} graphsamp_t;

static int current;
static graphsamp_t values[1024];

/*
==============
SCR_DebugGraph
==============
*/
void SCR_DebugGraph( float value, int color )
{
	values[current & 1023].value = value;
	values[current & 1023].color = color;
	current++;
}

/*
==============
SCR_DrawDebugGraph
==============
*/
void SCR_DrawDebugGraph( void )
{
	int   a, x, y, w, i, h;
	float v;
	int   color;

	//
	// draw the graph
	//
	w = cls.glconfig.vidWidth;
	x = 0;
	y = cls.glconfig.vidHeight;
	re.SetColor( g_color_table[0] );
	re.DrawStretchPic( x, y - cl_graphheight->integer,
			   w, cl_graphheight->integer, 0, 0, 0, 0, cls.whiteShader );
	re.SetColor( NULL );

	for( a = 0; a < w; a++ )
	{
		i = ( current - 1 - a + 1024 ) & 1023;
		v = values[i].value;
		color = values[i].color;
		v = v * cl_graphscale->integer + cl_graphshift->integer;

		if( v < 0 )
			v += cl_graphheight->integer * ( 1 + (int)( -v / cl_graphheight->integer ));
		h = (int)v % cl_graphheight->integer;
		re.DrawStretchPic( x + w - 1 - a, y - h, 1, h, 0, 0, 0, 0, cls.whiteShader );
	}
}

// =============================================================================

/*
==================
SCR_Init
==================
*/
void SCR_Init( void )
{
	cl_timegraph = Cvar_Get( "timegraph", "0", CVAR_CHEAT );
	cl_debuggraph = Cvar_Get( "debuggraph", "0", CVAR_CHEAT );
	cl_graphheight = Cvar_Get( "graphheight", "32", CVAR_CHEAT );
	cl_graphscale = Cvar_Get( "graphscale", "1", CVAR_CHEAT );
	cl_graphshift = Cvar_Get( "graphshift", "0", CVAR_CHEAT );

	scr_initialized = qtrue;
}

// =======================================================

/*
==================
SCR_DrawScreenField

This will be called twice if rendering in stereo mode
==================
*/
void SCR_DrawScreenField( stereoFrame_t stereoFrame )
{
	re.BeginFrame( stereoFrame );
	re.SetFull2DWindow();

	// wide aspect ratio screens need to have the sides cleared
	// unless they are displaying game renderings
	if( cls.state != CA_ACTIVE )
	{
		if( cls.glconfig.vidWidth * 480 > cls.glconfig.vidHeight * 640 )
		{
			re.SetColor( g_color_table[0] );
			re.DrawStretchPic( 0, 0, cls.glconfig.vidWidth, cls.glconfig.vidHeight, 0, 0, 0, 0, cls.whiteShader );
			re.SetColor( NULL );
		}
	}

	if( !CL_UI_Loaded() )
	{
		Com_DPrintf( "draw screen without UI loaded\n" );
		return;
	}

	// if the menu is going to cover the entire screen, we
	// don't need to render anything under it
	if( !CL_UI_IsFullscreen() )
	{
		switch( cls.state )
		{
		default:
			Com_Error( ERR_FATAL, "SCR_DrawScreenField: bad cls.state" );
			break;
		case CA_CINEMATIC:
			SCR_DrawCinematic();
			break;
		case CA_DISCONNECTED:
			// force menu up; one that is up but doesn't cover the screen keeps
			// its sounds and music
			if( !( cls.keyCatchers & KEYCATCH_UI ))
			{
				S_StopAllSounds();
			}
			CL_UI_SetActiveMenu( UIMENU_MAIN );
			break;
		case CA_CONNECTING:
		case CA_CHALLENGING:
		case CA_CONNECTED:
			// connecting clients will only show the connection dialog
			// refresh to update the time
			CL_UI_Refresh( cls.realtime );
			CL_UI_DrawConnectScreen( qfalse );
			break;
		case CA_LOADING:
		case CA_PRIMED:
			// draw the game information screen and loading progress
			CL_CGameRendering( stereoFrame );

			// also draw the connection information, so it doesn't
			// flash away too briefly on local or lan games
			// refresh to update the time
			CL_UI_Refresh( cls.realtime );
			CL_UI_DrawConnectScreen( qtrue );
			break;
		case CA_ACTIVE:
			CL_CGameRendering( stereoFrame );
			if( CL_FCGame_Active() )
			{
				re.SetFull2DWindow();
				CL_FGame_DrawViewBlends();
				CL_FCGame_Draw2D();
				CL_UI_DrawHUD( cls.realtime );
			}
			SCR_DrawDemoRecording();
			break;
		}
	}

	// the menu draws next
	re.SetFull2DWindow();
	if( cls.keyCatchers & KEYCATCH_UI )
	{
		CL_UI_Refresh( cls.realtime );
		re.SetFull2DWindow();
	}

	// console draws next
	Con_DrawConsole();

	// debug graph can be drawn on top of anything
	if( cl_debuggraph->integer || cl_timegraph->integer || cl_debugMove->integer )
	{
		SCR_DrawDebugGraph();
	}
}

/*
==================
SCR_UpdateScreen

This is called every frame, and can also be called explicitly to flush
text to the screen.
==================
*/
void SCR_UpdateScreen( void )
{
	static int recursive;

	if( !scr_initialized )
	{
		return; // not initialized yet
	}

	if( ++recursive > 2 )
	{
		Com_Error( ERR_FATAL, "SCR_UpdateScreen: recursively called" );
	}
	recursive = 1;

	{
		int hitchThresh = ( com_hitchlog && com_hitchlog->integer > 0 ) ? com_hitchlog->integer : 0;
		int t0 = hitchThresh ? Sys_Milliseconds() : 0;
		int t1, t2;

		// the shader time of the 2D drawn without a 3D scene before it (the
		// menus: FAKK2's scrolling clouds): Alice's renderer does not set it
		// in its 2D setup, as Q3's did; a scene sets its own for what follows
		if( re.SetRenderTime )
		{
			re.SetRenderTime( cls.realtime );
		}

		// if running in stereo, we need to draw the frame twice
		if( cls.glconfig.stereoEnabled )
		{
			SCR_DrawScreenField( STEREO_LEFT );
			SCR_DrawScreenField( STEREO_RIGHT );
		}
		else
		{
			SCR_DrawScreenField( STEREO_CENTER );
		}

		t1 = hitchThresh ? Sys_Milliseconds() : 0;

		if( com_speeds->integer || hitchThresh )
		{
			re.EndFrame( &time_frontend, &time_backend );
		}
		else
		{
			re.EndFrame( NULL, NULL );
		}

		if( hitchThresh )
		{
			t2 = Sys_Milliseconds();
			if( ( t2 - t0 ) >= hitchThresh )
			{
				Com_Printf( "HITCH: SCR_UpdateScreen total=%ims (drawField=%i endFrame=%i fe=%i be=%i)\n",
				            t2 - t0, t1 - t0, t2 - t1, time_frontend, time_backend );
			}
		}
	}

	recursive = 0;
}
