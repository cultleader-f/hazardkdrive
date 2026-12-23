/*
 * ui_fakklabel.cpp -- FAKK2's HUD: UIFakkLabel and the four HUD menus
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
 * global/inventory.scr, read in ui_inventory.cpp): each item's hud keys
 * place its model (ref: b016dd10).
 *
 * While the cinematics' letterbox is up (the engine draws it with the script
 * fades, as fakk2's game view does) the HUD is hidden (ref: ee7b175f).
 */
#include "ui_local.h"
#include "ui_widget.h"
#include "ui_inventory.h"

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

	// half a texel in where the bar meets the texture's own edges, as
	// UI_DrawPicColor does: the gradients repeat ("map"), and once the HUD is
	// scaled up the bar's last pixels blend in the opposite edge (the water
	// gradient's opaque first column: a blue line at the health HUD's right)
	float texW = (float)uii.Rend_GetShaderWidth( m_barShader );
	float texH = (float)uii.Rend_GetShaderHeight( m_barShader );
	if ( texW > 0.0f && texH > 0.0f )
	{
		float hs = 0.5f / texW, ht = 0.5f / texH;
		if ( s1 < hs ) s1 = hs;
		if ( t1 < ht ) t1 = ht;
		if ( s2 > 1.0f - hs && s2 <= 1.0f ) s2 = 1.0f - hs;
		if ( t2 > 1.0f - ht && t2 <= 1.0f ) t2 = 1.0f - ht;
	}

	UIColor white = { 1.0f, 1.0f, 1.0f, m_fgColor.a * alpha };
	UI_DrawSubPic( bar, m_barShader, s1, t1, s2, t2, white );
	if ( flash > 0.0f && m_flashShader )
	{
		UIColor flashColor = { flash, flash, flash, flash * m_fgColor.a * alpha };
		UI_DrawSubPic( bar, m_flashShader, s1, t1, s2, t2, flashColor );
	}
}

// the item in activeItems[hand], placed by its hud keys
void UIFakkLabel::DrawItemModel( void )
{
	if ( FakkItem *item = UI_FindInventoryItem( ActiveItemName( m_itemModelHand ) ) )
	{
		UI_DrawInventoryModel( *item, true, m_rect, true );
	}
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
	UI_ResetInventoryDef();
	for ( int &state : s_hudState )
	{
		state = HUD_HIDDEN;
	}
}

void UI_ShutdownFakkHud( void )
{
	UI_ResetInventoryDef();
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

	float hudScale = uii.Cvar_GetValue( "ui_hudScale" );
	if ( hudScale < 0.25f ) hudScale = 0.25f;
	if ( hudScale > 2.0f )  hudScale = 2.0f;

	UI_SetDrawScale( hudScale );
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
	UI_SetDrawScale( 1.0f );
}
