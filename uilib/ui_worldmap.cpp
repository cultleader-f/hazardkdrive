/*
 * ui_worldmap.cpp -- Alice's loading screen: the map of Wonderland
 *
 * Alice draws it from the UI frame while a map loads (a flag set when the map
 * command starts and cleared when the game is entered). In order:
 *
 *   black over the whole screen
 *   the map, six tiles worldmapA..F (640x480)
 *   the zones visited: zone_1..zone_N, 128x128, at
 *     half alpha, the map's own zone at full alpha (UI_DrawZoneText)
 *   the fog over the regions not reached yet: each
 *     region whose zone is past the map's zone
 *   the indicator, its progress glows and the map's
 *     title (asrafel, scale 0.9)
 *
 * ui/maplist.scr gives each map its zone, title scale, bsp name and title
 * (UI_LoadMapList, from UI_Init). The map's name is the server's map up to
 * the '$' of a spawn point, except "wforest$wforest_start2" (the way back
 * from the Jabberwock), which shows jlair2 (SV_SpawnServer).
 *
 * The glows count the load's steps: 0 when the map command starts and when
 * CM_LoadMap starts, 1 when it ends, 7 and 8 around RE_LoadWorldMap. The
 * engine keeps them, because uilib restarts with the renderer during a load;
 * it redraws the screen at each step.
 *
 * Fixed: Alice draws the fog for a map missing from the list with the zone
 * read from before the list (index -1); here the map is drawn bare, as the
 * zones and the title already are.
 *
 * (ref: 9f1657ab)
 */
#include "ui_local.h"
#include "ui_script.h"
#include "ui_widget.h"

#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

namespace
{

struct MapEntry
{
	int         zone = 0;     // 1..9
	float       scale = 1.0f; // the title's
	std::string map;
	std::string title;
};

struct Region
{
	int         x, y, w, h;
	const char *shader;
	int         zone; // drawn while the map's zone is lower
};

// the fog's regions (ref: 676ac523)
const Region s_regions[] = {
	{ 107, 210, 256, 256, "ui/worldmap/region2_1.tga", 2 },
	{ 363, 210, 256, 256, "ui/worldmap/region2_2.tga", 2 },
	{ 97, 223, 128, 128, "ui/worldmap/region3.tga", 3 },
	{ 14, 207, 64, 128, "ui/worldmap/region4_1.tga", 4 },
	{ 78, 116, 256, 256, "ui/worldmap/region4_2.tga", 4 },
	{ 13, 36, 256, 256, "ui/worldmap/region5.tga", 5 },
	{ 13, 16, 256, 128, "ui/worldmap/region6_1.tga", 6 },
	{ 269, 16, 64, 128, "ui/worldmap/region6_2.tga", 6 },
	{ 269, 158, 256, 256, "ui/worldmap/region7.tga", 7 },
	{ 372, 210, 256, 256, "ui/worldmap/region8_1.tga", 8 },
	{ 372, 10, 256, 200, "ui/worldmap/region8_2.tga", 8 },
	{ 349, 16, 256, 256, "ui/worldmap/region9_1.tga", 9 },
	{ 222, 16, 128, 256, "ui/worldmap/region9_2.tga", 9 },
};

// zone_N's corner; the pictures are 128x128 (ref: 6f958871)
const int s_zones[][2] = {
	{ 20, 318 }, { 237, 354 }, { 69, 225 }, { 179, 188 }, { 23, 135 },
	{ 76, 1 },   { 285, 219 }, { 495, 243 }, { 430, 40 },
};
const int NUM_ZONES = (int)( sizeof( s_zones ) / sizeof( s_zones[0] ) );

// left to right (ref: 09c56f7e)
const float s_glowX[] = { 426, 444, 462, 479, 496, 514, 532, 550, 567 };
const int MAX_GLOWS = (int)( sizeof( s_glowX ) / sizeof( s_glowX[0] ) );

std::vector<MapEntry> s_maps;
bool                  s_mapsLoaded = false;
fontheader_t         *s_font = nullptr;
bool                  s_fontTried = false;

void UI_LoadMapList( void )
{
	s_mapsLoaded = true;
	s_maps.clear();

	UIScript script;
	if ( !script.Load( "ui/maplist.scr" ) )
	{
		uii.Printf( "Warning: UI_LoadMapList: couldn't load map list text file ui/maplist.scr\n" );
		return;
	}

	std::string token;
	while ( script.GetToken( true, token ) )
	{
		MapEntry entry;
		entry.zone = atoi( token.c_str() );

		std::string scale;
		if ( !script.GetToken( false, scale ) || !script.GetToken( false, entry.map ) ||
		     !script.GetToken( false, entry.title ) )
		{
			// Alice drops with Com_Error; a bad line only loses that map here
			uii.Printf( "UI_LoadMapList: %s line %d: expected zone, scale, map and title\n", script.Name(),
			            script.Line() );
			std::vector<std::string> rest;
			script.GetLineArgs( rest );
			continue;
		}
		entry.scale = (float)atof( scale.c_str() );
		s_maps.push_back( entry );
	}
}

const MapEntry *UI_FindMap( const char *name )
{
	for ( const MapEntry &entry : s_maps )
	{
		if ( !strcmp( entry.map.c_str(), name ) )
		{
			return &entry;
		}
	}
	return nullptr;
}

void UI_DrawMapPic( float x, float y, float w, float h, const char *shader, float alpha )
{
	UIRect rect;
	rect.x = x;
	rect.y = y;
	rect.w = w;
	rect.h = h;
	UI_DrawPic( rect, UI_RegisterShader( shader ), false, alpha );
}

} // namespace

void UI_ShutdownWorldMap( void )
{
	s_maps.clear();
	s_mapsLoaded = false;
	s_font = nullptr; // the renderer's, gone with it
	s_fontTried = false;
}

void UI_DrawWorldMap( void )
{
	if ( !s_mapsLoaded )
	{
		UI_LoadMapList();
	}

	char server[256];
	int  step = uii.Client_GetLoadingInfo( server, sizeof( server ) );
	if ( step < 0 )
	{
		return; // not loading a map
	}

	char name[256];
	if ( !strcmp( server, "wforest$wforest_start2" ) )
	{
		strcpy( name, "jlair2" );
	}
	else
	{
		strcpy( name, server );
		char *spawn = strchr( name, '$' );
		if ( spawn )
		{
			*spawn = 0;
		}
	}
	const MapEntry *map = UI_FindMap( name );

	UI_BeginFrame();
	UI_FillScreen( UIColor{ 0.0f, 0.0f, 0.0f, 1.0f } );

	UI_DrawMapPic( 0, 0, 256, 256, "ui/worldmap/worldmapA", 1.0f );
	UI_DrawMapPic( 256, 0, 256, 256, "ui/worldmap/worldmapB", 1.0f );
	UI_DrawMapPic( 512, 0, 128, 256, "ui/worldmap/worldmapC", 1.0f );
	UI_DrawMapPic( 0, 256, 256, 224, "ui/worldmap/worldmapD", 1.0f );
	UI_DrawMapPic( 256, 256, 256, 224, "ui/worldmap/worldmapE", 1.0f );
	UI_DrawMapPic( 512, 256, 128, 224, "ui/worldmap/worldmapF", 1.0f );

	if ( map )
	{
		int zone = map->zone - 1;
		if ( zone < 0 || zone >= NUM_ZONES )
		{
			uii.Printf( "UI_DrawZoneText( %i ) Zone out of range.\n", zone );
		}
		else
		{
			for ( int i = 0; i <= zone; i++ )
			{
				char shader[64];
				snprintf( shader, sizeof( shader ), "ui/worldmap/zone_%d.tga", i + 1 );
				UI_DrawMapPic( (float)s_zones[i][0], (float)s_zones[i][1], 128, 128, shader, i == zone ? 1.0f : 0.5f );
			}
		}

		for ( const Region &region : s_regions )
		{
			if ( map->zone < region.zone )
			{
				UI_DrawMapPic( (float)region.x, (float)region.y, (float)region.w, (float)region.h, region.shader, 1.0f );
			}
		}
	}

	UI_DrawMapPic( 370, 401, 256, 64, "ui/worldmap/indicator", 1.0f );
	int glows = step < MAX_GLOWS ? step : MAX_GLOWS;
	for ( int i = 0; i < glows; i++ )
	{
		UI_DrawMapPic( s_glowX[i], 418, 16, 16, "ui/worldmap/indicator_glow", 1.0f );
	}

	if ( map )
	{
		if ( !s_fontTried )
		{
			s_fontTried = true;
			s_font = uii.Rend_LoadFont( "asrafel" );
		}
		// as in Alice: angle 0, one pixel between letters (ref: b6e52f38)
		UI_DrawString( s_font, map->title.c_str(), 400, 440, map->scale, 0.0f, 1.0f, 0.0f,
		               UIColor{ 0.1f, 0.04f, 0.04f, 1.0f }, 1.0f );
	}
}
