/*
 * ui_fakk.cpp -- FAKK2's HUD: UIFakkLabel and the four HUD menus
 *
 * FAKK2 draws its HUD in the engine, with .urc menus whose Labels read the
 * player's state (ref: 6b3e91d4):
 *
 *   healthhud    the health and water bars, always
 *   weaphud      the left and right hands' weapons and ammo (in ui/dualweaphud.urc)
 *   dualweaphud  a two-handed weapon (in ui/weaphud.urc: the file names are swapped)
 *   bosshud      the boss's health; slides in from the left while stats[13] is set
 *
 * They are shown while ui_hud is set, the game is on screen, no menu is
 * open and no letterbox is up; dualweaphud instead of weaphud while activeItems[4], the two-handed
 * weapon, is set. In a wide screen their align sides keep to the real
 * screen's edges.
 *
 * The weapon models come from the inventory script (ui_inventoryfile,
 * global/inventory.scr): each item's hud keys place its model (ref: b016dd10).
 *
 * While the cinematics' letterbox is up (the engine draws it with the script
 * fades, as fakk2's game view does) the HUD is hidden (ref: ee7b175f).
 */
#include "ui_local.h"
#include "ui_widget.h"
#include "ui_script.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace
{

const int FAKK_ACTIVE_ITEMS = 32;    // Client_GetPlayerStat: activeItems[] follow the 32 stats
const int FAKK_CS_ITEMS = 0x380;     // the item names' configstrings
const int FAKK_STAT_BOSSHEALTH = 13;
const int FAKK_STAT_LETTERBOX = 16;  // the bars' height, a fraction of the screen's times 0x7fff
const int FAKK_ITEM_WEAPON_DUAL = 4; // activeItems[]: the two-handed weapon, -1 if none

const float FAKK_FLASH_FADE = 0.0013333f; // the flash shader fades over 750 ms
const float FAKK_MODEL_DISTANCE = 1.8657f; // 0.5 / tan(15 degrees): the largest side fills the view
const float FAKK_MODEL_FOV = 30.0f;
const float FAKK_MODEL_MOVE_SPEED = 0.003f; // bob and spin, per msec
const float FAKK_MODEL_LIGHT = 150.0f;      // ambient and directed light without a world

/*
==============================================================================
The inventory's items (ref: b016dd10)

Only what the HUD draws is kept: the name and the hud keys. An item's model
is its hudmodel, or its model without one. hudscale is 1 and
hudangledeltas (45 0 0) unless the item gives them.
==============================================================================
*/

enum { HUD_MOVE_NONE, HUD_MOVE_BOB, HUD_MOVE_SPIN };

struct FakkItem
{
	std::string name;
	std::string model;
	std::string hudModel;
	float scale = 1.0f;
	float angles[3] = { 0.0f, 0.0f, 0.0f };
	float angleDeltas[3] = { 45.0f, 0.0f, 0.0f };
	float rotateOffset[3] = { 0.0f, 0.0f, 0.0f };
	float offset[3] = { 0.0f, 0.0f, 0.0f };
	int   move = HUD_MOVE_NONE;
	int   handle = -1; // the registered model, -1 before the first draw
};

std::vector<FakkItem> s_items;
bool s_itemsLoaded = false;

// a vector given "x y z" in one quoted argument or as three
void ParseVector( const UIArgs &args, float out[3] )
{
	std::string text;
	for ( const std::string &arg : args )
	{
		text += arg;
		text += ' ';
	}
	out[0] = out[1] = out[2] = 0.0f;
	sscanf( text.c_str(), "%f %f %f", &out[0], &out[1], &out[2] );
}

void LoadItems( void )
{
	s_itemsLoaded = true;
	s_items.clear();

	char path[256];
	uii.Cvar_GetString( "ui_inventoryfile", path, sizeof( path ) );
	UIScript script;
	if ( !path[0] || !script.Load( path ) )
	{
		UI_Warning( "couldn't load the inventory %s\n", path );
		return;
	}

	FakkItem *item = nullptr;
	std::string token;
	UIArgs args;
	while ( script.GetToken( true, token ) )
	{
		script.GetLineArgs( args );
		const char *k = token.c_str();

		if ( !_stricmp( k, "typedef" ) )
		{
			item = nullptr;
		}
		else if ( !_stricmp( k, "item" ) )
		{
			s_items.emplace_back();
			item = &s_items.back();
			item->name = args.empty() ? std::string() : args[0];
		}
		else if ( !item )
		{
			continue; // the inventory's layout and the types' keys
		}
		else if ( !_stricmp( k, "model" ) && !args.empty() )
		{
			item->model = args[0];
		}
		else if ( !_stricmp( k, "hudmodel" ) && !args.empty() )
		{
			item->hudModel = args[0];
		}
		else if ( !_stricmp( k, "hudscale" ) && !args.empty() )
		{
			item->scale = (float)atof( args[0].c_str() );
		}
		else if ( !_stricmp( k, "hudangles" ) )
		{
			ParseVector( args, item->angles );
		}
		else if ( !_stricmp( k, "hudangledeltas" ) )
		{
			ParseVector( args, item->angleDeltas );
		}
		else if ( !_stricmp( k, "hudrotateoffset" ) )
		{
			ParseVector( args, item->rotateOffset );
		}
		else if ( !_stricmp( k, "hudoffset" ) )
		{
			ParseVector( args, item->offset );
		}
		else if ( !_stricmp( k, "hudmove" ) && !args.empty() )
		{
			item->move = !_stricmp( args[0].c_str(), "bob" ) ? HUD_MOVE_BOB
			           : !_stricmp( args[0].c_str(), "spin" ) ? HUD_MOVE_SPIN
			           : HUD_MOVE_NONE;
		}
	}
}

FakkItem *FindItem( const char *name )
{
	if ( !s_itemsLoaded )
	{
		LoadItems();
	}
	if ( !name || !name[0] )
	{
		return nullptr;
	}
	for ( FakkItem &item : s_items )
	{
		if ( !_stricmp( item.name.c_str(), name ) )
		{
			return &item;
		}
	}
	return nullptr;
}

// the name of the item in activeItems[slot], or NULL
const char *ActiveItemName( int slot )
{
	int index = uii.Client_GetPlayerStat( FAKK_ACTIVE_ITEMS + slot );
	if ( index < 0 )
	{
		return nullptr;
	}
	return uii.Client_GetConfigString( FAKK_CS_ITEMS + index );
}

void AnglesToAxis( const float angles[3], float axis[3][3] )
{
	const float toRad = 3.14159265f / 180.0f;
	float sp = sinf( angles[0] * toRad ), cp = cosf( angles[0] * toRad );
	float sy = sinf( angles[1] * toRad ), cy = cosf( angles[1] * toRad );
	float sr = sinf( angles[2] * toRad ), cr = cosf( angles[2] * toRad );

	axis[0][0] = cp * cy; // forward
	axis[0][1] = cp * sy;
	axis[0][2] = -sp;
	axis[1][0] = sr * sp * cy - cr * sy; // left
	axis[1][1] = sr * sp * sy + cr * cy;
	axis[1][2] = sr * cp;
	axis[2][0] = cr * sp * cy + sr * sy; // up
	axis[2][1] = cr * sp * sy - sr * cy;
	axis[2][2] = cr * cp;
}

/*
==============================================================================
The HUD menus (ref: 6b3e91d4)
==============================================================================
*/

enum { HUD_WEAPON, HUD_DUALWEAPON, HUD_HEALTH, HUD_BOSS, HUD_NUM_MENUS };

const char *const s_hudMenuNames[HUD_NUM_MENUS] = { "weaphud", "dualweaphud", "healthhud", "bosshud" };

enum { HUD_HIDDEN, HUD_SHOWN, HUD_LEAVING };
int s_hudState[HUD_NUM_MENUS];

void SetHudMenu( int index, bool show, bool slideOut )
{
	UIMenu *menu = UI_FindMenu( s_hudMenuNames[index] );
	int &state = s_hudState[index];
	if ( !menu )
	{
		state = HUD_HIDDEN;
		return;
	}

	if ( show )
	{
		if ( state != HUD_SHOWN )
		{
			menu->SetScreenAnchored( true );
			menu->Show();
			state = HUD_SHOWN;
		}
		return;
	}
	if ( state == HUD_SHOWN && slideOut )
	{
		menu->SlideOut();
		state = HUD_LEAVING;
	}
	else if ( state != HUD_HIDDEN && ( state == HUD_SHOWN || !slideOut ) )
	{
		menu->Hide();
		state = HUD_HIDDEN;
	}
}

} // namespace

/*
==============================================================================
UIFakkLabel (ref: 6b3e91d4)
==============================================================================
*/

bool UIFakkLabel::Command( const std::string &keyword, const UIArgs &args )
{
	const char *k = keyword.c_str();
	const char *arg = args.empty() ? "" : args[0].c_str();

	if ( !_stricmp( k, "playerstat" ) )
	{
		m_playerStat = atoi( arg );
	}
	else if ( !_stricmp( k, "maxplayerstat" ) )
	{
		m_maxPlayerStat = atoi( arg );
	}
	else if ( !_stricmp( k, "itemstat" ) )
	{
		m_itemStat = atoi( arg );
	}
	else if ( !_stricmp( k, "invmodelrender" ) )
	{
		m_itemModelHand = atoi( arg );
	}
	else if ( !_stricmp( k, "statbar" ) )
	{
		// statbar <horizontal|vertical> [min max]
		if ( !_stricmp( arg, "horizontal" ) )
		{
			m_orientation = STATBAR_HORIZONTAL;
		}
		else if ( !_stricmp( arg, "vertical" ) )
		{
			m_orientation = STATBAR_VERTICAL;
		}
		else
		{
			UI_Warning( "statbar: invalid orientation %s\n", arg );
		}
		if ( args.size() > 2 )
		{
			m_min = (float)atof( args[1].c_str() );
			m_max = (float)atof( args[2].c_str() );
		}
	}
	else if ( !_stricmp( k, "statbar_shader" ) || !_stricmp( k, "statbar_tileshader" ) )
	{
		m_barShader = UI_RegisterShader( arg );
		m_barTile = !_stricmp( k, "statbar_tileshader" );
	}
	else if ( !_stricmp( k, "statbar_shader_flash" ) || !_stricmp( k, "statbar_tileshader_flash" ) )
	{
		m_flashShader = UI_RegisterShader( arg );
	}
	else
	{
		return UILabel::Command( keyword, args );
	}
	return true;
}

/*
 * The bar fills frac of the rect: from the left, or from the bottom. A tiled
 * shader keeps its texels at the rect's place, so the bar uncovers it; a
 * stretched one is squeezed into the bar.
 *
 * Fixed: FAKK2 draws a stretched vertical bar the whole rect's height,
 * moved down by frac of it, so a full bar is not seen and an empty one
 * fills the rect; here it fills from the bottom like the tiled one.
 */
void UIFakkLabel::DrawStatbar( float frac, float alpha )
{
	if ( frac == 0.0f )
	{
		return;
	}
	if ( frac != m_lastFrac )
	{
		m_changeTime = ui.realtime;
	}
	m_lastFrac = frac;

	float flash = 1.0f - ( ui.realtime - m_changeTime ) * FAKK_FLASH_FADE;
	if ( flash < 0.0f )
	{
		flash = 0.0f;
	}
	else if ( flash > 1.0f )
	{
		flash = 1.0f;
	}

	UIRect bar = m_rect;
	if ( !m_barShader )
	{
		bar.w *= frac; // as in FAKK2, a box of the fgcolor, from the left
		UI_FillRect( bar, m_fgColor, m_fgColor.a * alpha );
		return;
	}

	float s1 = 0.0f, t1 = 0.0f, s2 = 1.0f, t2 = 1.0f;
	float imageW = 1.0f, imageH = 1.0f;
	if ( m_barTile )
	{
		imageW = (float)uii.Rend_GetShaderWidth( m_barShader );
		imageH = (float)uii.Rend_GetShaderHeight( m_barShader );
		if ( imageW <= 0.0f || imageH <= 0.0f )
		{
			imageW = m_rect.w;
			imageH = m_rect.h;
		}
	}

	if ( m_orientation == STATBAR_VERTICAL )
	{
		bar.h = m_rect.h * frac;
		bar.y = m_rect.y + m_rect.h - bar.h;
		if ( m_barTile )
		{
			s2 = m_rect.w / imageW;
			t1 = ( m_rect.h - bar.h ) / imageH;
			t2 = m_rect.h / imageH;
		}
		else
		{
			t1 = 1.0f - frac;
		}
	}
	else
	{
		bar.w = m_rect.w * frac;
		if ( m_barTile )
		{
			s2 = bar.w / imageW;
			t2 = m_rect.h / imageH;
		}
	}

	UIColor white = { 1.0f, 1.0f, 1.0f, m_fgColor.a * alpha };
	UI_DrawSubPic( bar, m_barShader, s1, t1, s2, t2, white );
	if ( flash > 0.0f && m_flashShader )
	{
		UIColor flashColor = { flash, flash, flash, flash * m_fgColor.a * alpha };
		UI_DrawSubPic( bar, m_flashShader, s1, t1, s2, t2, flashColor );
	}
}

/*
 * The item in activeItems[hand], turned and moved as its hud keys say, in a
 * scene of the label's rect: 30 degrees each way, the largest side filling
 * the view at hudscale 1.
 */
void UIFakkLabel::DrawItemModel( void )
{
	FakkItem *item = FindItem( ActiveItemName( m_itemModelHand ) );
	if ( !item || !uii.Model_Draw )
	{
		return;
	}
	if ( item->handle < 0 )
	{
		item->handle = UI_RegisterModel( item->hudModel.empty() ? item->model : item->hudModel );
	}
	if ( !item->handle )
	{
		return;
	}

	uiModelDraw_t draw;
	memset( &draw, 0, sizeof( draw ) );
	UI_RectToScreen( m_rect, &draw.x, &draw.y, &draw.width, &draw.height );
	draw.fovX = FAKK_MODEL_FOV;
	draw.fovY = FAKK_MODEL_FOV;
	draw.model = item->handle;
	draw.anim = "";
	draw.scale = 1.0f;
	draw.time = ui.realtime;

	float move = 0.0f;
	if ( item->move == HUD_MOVE_BOB )
	{
		move = sinf( ui.realtime * FAKK_MODEL_MOVE_SPEED );
	}
	else if ( item->move == HUD_MOVE_SPIN )
	{
		move = ui.realtime * FAKK_MODEL_MOVE_SPEED;
	}
	for ( int i = 0; i < 3; i++ )
	{
		draw.angles[i] = item->angles[i] + move * item->angleDeltas[i];
	}

	float mins[3], maxs[3];
	uii.Model_Bounds( item->handle, mins, maxs );
	float extent = maxs[0] - mins[0];
	if ( maxs[1] - mins[1] > extent ) extent = maxs[1] - mins[1];
	if ( maxs[2] - mins[2] > extent ) extent = maxs[2] - mins[2];

	float axis[3][3];
	AnglesToAxis( draw.angles, axis );
	float origin[3] =
	{
		extent * item->scale * FAKK_MODEL_DISTANCE,
		( mins[1] + maxs[1] ) * 0.5f,
		-( mins[2] + maxs[2] ) * 0.5f
	};
	for ( int i = 0; i < 3; i++ )
	{
		draw.origin[i] = origin[i] + item->offset[i] + item->rotateOffset[0] * axis[0][i] +
		                 item->rotateOffset[1] * axis[1][i] + item->rotateOffset[2] * axis[2][i];
	}

	// FAKK2's renderer lights a model in a scene without a world with 150 of
	// ambient and 150 of directed light; realice's (Alice's) gives it none and
	// leaves the light to the scene. A light at the eye gives the directed
	// part: the renderer's power is radius * 30000 / distance^2, for a light
	// whose radius reaches the model
	float distance = sqrtf( draw.origin[0] * draw.origin[0] + draw.origin[1] * draw.origin[1] + draw.origin[2] * draw.origin[2] );
	if ( distance < 1.0f )
	{
		distance = 1.0f;
	}
	float radius = distance * 2.0f;
	float level = FAKK_MODEL_LIGHT / ( radius * 30000.0f / ( distance * distance ) );
	draw.numLights = 1;
	draw.lights[0].intensity = radius;
	draw.lights[0].color[0] = draw.lights[0].color[1] = draw.lights[0].color[2] = level;
	draw.ambient = (int)FAKK_MODEL_LIGHT;

	uii.Model_Draw( &draw );
}

void UIFakkLabel::Draw( float alpha )
{
	if ( m_playerStat != -1 )
	{
		int value = uii.Client_GetPlayerStat( m_playerStat );
		if ( m_orientation == STATBAR_NONE )
		{
			DrawText( std::to_string( value ), m_fgColor, m_fgColor.a * alpha, 0.0f, 0.0f );
			return;
		}

		// Fixed: FAKK2 divides by a full value of 0 too (a max stat not set
		// yet, or statbar without min and max); here the bar is empty
		float full = m_maxPlayerStat >= 0 ? (float)uii.Client_GetPlayerStat( m_maxPlayerStat ) : m_max - m_min;
		float frac = full > 0.0f ? value / full : 0.0f;
		if ( frac > 1.0f )
		{
			frac = 1.0f;
		}
		else if ( frac < 0.0f )
		{
			frac = 0.0f;
		}
		DrawStatbar( frac, alpha );
		return;
	}
	if ( m_itemStat != -1 )
	{
		const char *name = m_itemStat >= 0 ? ActiveItemName( m_itemStat ) : nullptr;
		if ( name )
		{
			DrawText( name, m_fgColor, m_fgColor.a * alpha, 0.0f, 0.0f );
		}
		return;
	}
	if ( m_itemModelHand != -1 )
	{
		if ( m_itemModelHand >= 0 && alpha > 0.0f )
		{
			DrawItemModel();
		}
		return;
	}
	UILabel::Draw( alpha );
}

/*
==============================================================================
Entry points
==============================================================================
*/

void UI_InitFakkHud( void )
{
	uii.Cvar_Create( "ui_inventoryfile", "global/inventory.scr", 0 );
	s_items.clear();
	s_itemsLoaded = false;
	for ( int &state : s_hudState )
	{
		state = HUD_HIDDEN;
	}
}

void UI_ShutdownFakkHud( void )
{
	s_items.clear();
	s_itemsLoaded = false;
	for ( int &state : s_hudState )
	{
		state = HUD_HIDDEN;
	}
}

// FAKK2's UI frame (ref: 6b3e91d4)
// the cinematics' letterbox is up: the engine draws its bars, the HUD hides
static bool LetterboxUp( void )
{
	return uii.Client_GetPlayerStat( FAKK_STAT_LETTERBOX ) > 0;
}

void UI_DrawFakkHud( void )
{
	bool letterbox = uii.Client_IsActive() && LetterboxUp();
	bool visible = uii.Client_IsActive() && !letterbox && uii.Cvar_GetValue( "ui_hud" ) != 0.0f && !UI_CurrentMenu();

	if ( !visible )
	{
		for ( int i = 0; i < HUD_NUM_MENUS; i++ )
		{
			SetHudMenu( i, false, false );
		}
		return;
	}

	bool dual = uii.Client_GetPlayerStat( FAKK_ACTIVE_ITEMS + FAKK_ITEM_WEAPON_DUAL ) >= 0;
	SetHudMenu( HUD_WEAPON, !dual, false );
	SetHudMenu( HUD_DUALWEAPON, dual, false );
	SetHudMenu( HUD_HEALTH, true, false );
	SetHudMenu( HUD_BOSS, uii.Client_GetPlayerStat( FAKK_STAT_BOSSHEALTH ) >= 1, true );

	for ( int i = 0; i < HUD_NUM_MENUS; i++ )
	{
		if ( s_hudState[i] == HUD_HIDDEN )
		{
			continue;
		}
		UIMenu *menu = UI_FindMenu( s_hudMenuNames[i] );
		if ( !menu )
		{
			s_hudState[i] = HUD_HIDDEN;
			continue;
		}
		menu->Display( 1.0f );
		if ( s_hudState[i] == HUD_LEAVING && menu->IsSlidOut() )
		{
			menu->Hide();
			s_hudState[i] = HUD_HIDDEN;
		}
	}
}
