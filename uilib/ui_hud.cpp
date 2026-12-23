/*
 * ui_hud.cpp -- 3D models in the UI and Alice's in-game HUD
 *
 * Alice draws its HUD in the engine, not in the cgame: AliceHud holds eight
 * UIWidget3D models, each rendered in its own scene without a world. Draw
 * order is the order they were created in.
 *
 *   hud_health_back / hud_health_riser / hud_health_bar    left edge
 *   hud_mana_back   / hud_mana_riser   / hud_mana_bar      right edge
 *   hud_weapon_foldout (bottom left), hud_item_foldout (bottom right)
 *
 * The risers' animation frame is the level: (100 - stat) * 0.98, eased over
 * 500 ms (HUD_Riser; health is stat 0, mana stat 8). The foldouts open and
 * close over 200 ms: frames 50..0 open, 100..50 close.
 *
 * centerprint and locationprint are UI commands in Alice too, drawn by the
 * game view widget.
 *
 * The subtitles are AliceDialogText "aliceDialog" (built in UI_Init): the
 * game sends each line through game import 106 (WidgetPrintf). Shown while
 * ui_subtitles is set and no menu is open.
 *
 * (ref: c0c3d82a)
 */
#include "ui_local.h"
#include "ui_widget.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/*
==============================================================================
UI_DrawModel3D: UIWidget3D's draw, as in Alice (ref: 10f3a281)
==============================================================================
*/

static const float UI_MODEL_FOV = 30.0f;
static const float UI_MODEL_TAN_HALF_FOV = 0.268f; // Alice's constant for tan(15 degrees)

int UI_RegisterModel( const std::string &name )
{
	return name.empty() ? 0 : uii.Model_Register( name.c_str() );
}

/*
 * Alice renders the model's scene over the whole screen, shifted by pos
 * (virtual pixels): the model's centre lands at (320 + pos.x, 240 + pos.y).
 * Its distance makes its largest side `size` times smaller than the view.
 * uilib keeps the scene 4:3 like the menus; anchor -1 and 1 tie it to the left
 * and right edge of a wide screen instead of the 4:3 area's.
 */
void UI_ModelView( float posX, float posY, int anchor, uiModelDraw_t *draw, float hudScale )
{
	float scale, offsetX, offsetY;
	UI_ScreenTransform( &scale, &offsetX, &offsetY );

	float s = scale * hudScale;
	float centerX;
	if ( anchor < 0 )
	{
		centerX = ( 320.0f + posX ) * s;
	}
	else if ( anchor > 0 )
	{
		centerX = ui.vidWidth - ( 320.0f - posX ) * s;
	}
	else
	{
		centerX = offsetX + ( 320.0f + posX ) * scale;
	}
	float centerY = ( anchor != 0 ) ? ( ui.vidHeight * 0.5f + posY * s ) : ( offsetY + ( 240.0f + posY ) * scale );

	memset( draw, 0, sizeof( *draw ) );
	draw->width = 640.0f * s;
	draw->height = 480.0f * s;
	draw->x = centerX - draw->width * 0.5f;
	draw->y = centerY - draw->height * 0.5f;
	draw->fovX = UI_MODEL_FOV;
	draw->fovY = UI_MODEL_FOV;
	draw->scale = 1.0f;
	draw->time = ui.realtime;
}

void UI_ModelCenter( int model, float size, float origin[3] )
{
	float mins[3], maxs[3];
	uii.Model_Bounds( model, mins, maxs );
	float extent = maxs[0] - mins[0];
	if ( maxs[1] - mins[1] > extent ) extent = maxs[1] - mins[1];
	if ( maxs[2] - mins[2] > extent ) extent = maxs[2] - mins[2];

	origin[0] = size * 0.5f * extent / UI_MODEL_TAN_HALF_FOV;
	origin[1] = ( mins[1] + maxs[1] ) * 0.5f;
	origin[2] = -( mins[2] + maxs[2] ) * 0.5f;
}

void UI_DrawModel3D( int model, const char *anim, int frame, const float angles[3],
                     float posX, float posY, float size, int anchor, float hudScale )
{
	if ( !model || !uii.Model_Draw )
	{
		return;
	}

	uiModelDraw_t draw;
	UI_ModelView( posX, posY, anchor, &draw, hudScale );
	UI_ModelCenter( model, size, draw.origin );
	draw.model = model;
	draw.anim = anim;
	draw.frame = frame;
	draw.angles[0] = angles[0];
	draw.angles[1] = angles[1];
	draw.angles[2] = angles[2];
	uii.Model_Draw( &draw );
}

/*
==============================================================================
HUD parts
==============================================================================
*/

namespace
{

const char *const HUD_ANIM = "idle";

struct HudModel
{
	std::string name;
	int handle = 0;

	void Set( const std::string &newName )
	{
		if ( newName != name )
		{
			name = newName;
			handle = 0;
		}
	}
	int Handle()
	{
		if ( !handle && !name.empty() )
		{
			handle = UI_RegisterModel( name );
		}
		return handle;
	}
};

struct HudPart
{
	HudModel model;
	float posX = 0, posY = 0;
	float size = 1;
	int anchor = 0;

	void Draw( int frame, float yaw = 180.0f )
	{
		float hudScale = uii.Cvar_GetValue( "ui_hudScale" );
		if ( hudScale < 0.25f ) hudScale = 0.25f;
		if ( hudScale > 2.0f )  hudScale = 2.0f;
		const float angles[3] = { 0.0f, yaw, 0.0f };
		UI_DrawModel3D( model.Handle(), HUD_ANIM, frame, angles, posX, posY, size, anchor, hudScale );
	}
};

/* HUD_Riser (ref: 5f2f37ae) */
struct HudRiser : HudPart
{
	int stat = 0;
	int target = 100;  // the value it eases to
	float from = 100;  // the value when the change started
	int current = 100; // the value drawn
	int timer = 0;     // msec left of the 500 ms ease

	void Update( int frametime )
	{
		int value = uii.Client_GetPlayerStat( stat );
		if ( value != target )
		{
			from = (float)current;
			target = value;
			timer = 500;
		}
		if ( timer - frametime < 1 )
		{
			current = target;
			from = (float)target;
		}
		else
		{
			timer -= frametime;
			current = (int)( target + ( from - target ) * timer / 500.0f );
		}

		int missing = 100 - current;
		if ( missing < 0 ) missing = 0;
		float frame = missing * 0.98f;
		if ( frame < 0.0f ) frame = 0.0f;
		if ( frame > 100.0f ) frame = 100.0f;
		Draw( (int)frame );
	}
};

/* HUD_WeaponFoldout (ref: d8043476): the weapon in activeItems[3] (Alice's stats[35]) */
const int HUD_WEAPON_STAT = 35;
const int HUD_CS_ITEMS = 0x400;
const int HUD_INVENTORY_STAT = 64; // inventory_name_index[0], after 32 stats and 32 activeItems
const int HUD_INVENTORY_SIZE = 32;
const int HUD_DEMONDICE = 3;

struct HudWeapon
{
	const char *name;
	const char *model;
};

const HudWeapon s_hudWeapons[] =
{
	{ "knife",       "models/hud_foldout_knife.tik" },
	{ "cards",       "models/hud_foldout_cards.tik" },
	{ "mallet",      "models/hud_foldout_mallet.tik" },
	{ "demondice",   "models/hud_foldout_dice1.tik" },
	{ "jackbomb",    "models/hud_foldout_jackbomb.tik" },
	{ "icewand",     "models/hud_foldout_icewand.tik" },
	{ "jacks",       "models/hud_foldout_jacks.tik" },
	{ "eyestaff",    "models/hud_foldout_eyestaff.tik" },
	{ "blunderbuss", "models/hud_foldout_blunderbuss.tik" },
	{ "watch",       "models/hud_foldout_watchweapon.tik" },
};
const int HUD_NUM_WEAPONS = (int)( sizeof( s_hudWeapons ) / sizeof( s_hudWeapons[0] ) );

/* the shared block's fields (sv_game_api.c s_aliceSharedData, filled by the game) */
struct HudShared
{
	float itemTime;  // 0x20: the active item's time left
	int tea;         // 0x28
	int ragebox;     // 0x2c
	int glass;       // 0x30
	int watch;       // 0x34
	int demonDice;   // 0x38: dice count, picks hud_foldout_dice<N>
};

bool HudReadShared( HudShared *out )
{
	const unsigned char *block = (const unsigned char *)( uii.Client_GetSharedData ? uii.Client_GetSharedData() : nullptr );
	if ( !block )
	{
		return false;
	}
	memcpy( &out->itemTime, block + 0x20, 4 );
	memcpy( &out->tea, block + 0x28, 4 );
	memcpy( &out->ragebox, block + 0x2c, 4 );
	memcpy( &out->glass, block + 0x30, 4 );
	memcpy( &out->watch, block + 0x34, 4 );
	memcpy( &out->demonDice, block + 0x38, 4 );
	return true;
}

/* the weapon table index of the active weapon, -1 for none. Alice kept the
   raw item number when the weapon was not in the inventory and then indexed
   its 10-entry table with it; uilib treats that as no weapon. */
int HudCurrentWeapon( void )
{
	int item = uii.Client_GetPlayerStat( HUD_WEAPON_STAT );
	if ( item == -1 )
	{
		return -1;
	}
	bool owned = false;
	for ( int i = 0; i < HUD_INVENTORY_SIZE && !owned; i++ )
	{
		owned = uii.Client_GetPlayerStat( HUD_INVENTORY_STAT + i ) == item;
	}
	if ( !owned )
	{
		return -1;
	}
	const char *name = uii.Client_GetConfigString( HUD_CS_ITEMS + item );
	for ( int i = 0; i < HUD_NUM_WEAPONS; i++ )
	{
		if ( !_stricmp( name, s_hudWeapons[i].name ) )
		{
			return i;
		}
	}
	return -1;
}

std::string HudDiceModel( int count )
{
	return "models/hud_foldout_dice" + std::to_string( count ) + ".tik";
}

struct HudWeaponFoldout : HudPart
{
	int current = 0;       // 0x240: the weapon shown, -1 for none
	int timer = 0;         // 0x23c
	bool modelSet = true;  // 0x248: the model was swapped in while closed
	bool open = true;      // 0x24c
	int state = 0;         // 0x250: 0 still, 1 opening, 2 closing
	int dice = 0;          // 0x254
	float frame = 0;       // 0x220

	void SetWeaponModel( int weapon, const HudShared &shared )
	{
		if ( weapon == HUD_DEMONDICE && shared.demonDice )
		{
			model.Set( HudDiceModel( shared.demonDice ) );
			dice = shared.demonDice;
		}
		else
		{
			model.Set( s_hudWeapons[weapon].model );
		}
	}

	void Update( int frametime )
	{
		HudShared shared = {};
		HudReadShared( &shared );
		int weapon = HudCurrentWeapon();

		if ( state == 0 )
		{
			if ( current != -1 && weapon != -1 && current != weapon )
			{
				current = weapon;
				model.Set( s_hudWeapons[weapon].model );
			}
			if ( weapon == HUD_DEMONDICE && shared.demonDice )
			{
				if ( shared.demonDice != dice )
				{
					model.Set( HudDiceModel( shared.demonDice ) );
				}
				dice = shared.demonDice;
			}
			if ( current == -1 )
			{
				if ( weapon != -1 )
				{
					if ( open )
					{
						state = 2;
					}
					else
					{
						state = 1;
						modelSet = false;
					}
					timer = 200;
				}
			}
			else if ( weapon == -1 && open )
			{
				state = 2;
				timer = 200;
			}
			current = weapon;
		}

		if ( state == 2 )
		{
			if ( timer < 1 )
			{
				state = 0;
				open = false;
			}
			else
			{
				timer -= frametime;
				float f = timer / 200.0f * 50.0f;
				frame = f >= 0.0f ? f + 50.0f : 50.0f;
			}
		}
		else if ( state == 1 )
		{
			if ( timer < 1 )
			{
				state = 0;
				open = true;
			}
			else
			{
				timer -= frametime;
				float f = timer / 200.0f * 50.0f;
				frame = f >= 0.0f ? f : 0.0f;
			}
		}

		if ( !modelSet && frame < 50.0f && current != -1 )
		{
			modelSet = true;
			SetWeaponModel( current, shared );
		}

		// Alice also adds sin() * 0 to pitch and roll
		Draw( (int)frame, 180.0f + (float)sin( ui.realtime / 333.0 ) );
	}
};

/* HUD_ItemFoldout (ref: 431ce9a2): the ragebox, glass, tea or watch while it runs */
struct HudItemFoldout : HudPart
{
	int state = 0;   // 0x248: 0 hidden, 1 opening, 2 running
	int kind = 0;    // 0x24c: 1 watch, 2 ragebox, 3 tea, 4 glass
	int timer = 0;   // 0x23c
	int start = 0;   // 0x250: the item's time when it started

	void Start( int newKind, const char *modelName, const HudShared &shared )
	{
		if ( state == 0 || kind != newKind )
		{
			model.Set( modelName );
			start = (int)shared.itemTime;
			state = 1;
			timer = 200;
			kind = newKind;
		}
	}

	void Update( int frametime )
	{
		HudShared shared;
		if ( !HudReadShared( &shared ) )
		{
			return;
		}

		if ( shared.ragebox )
		{
			Start( 2, "models/hud_foldout_ragebox.tik", shared );
		}
		else if ( shared.glass )
		{
			Start( 4, "models/hud_foldout_glass.tik", shared );
		}
		else if ( shared.tea )
		{
			Start( 3, "models/hud_foldout_tea.tik", shared );
		}
		else if ( shared.watch )
		{
			Start( 1, "models/hud_foldout_watch.tik", shared );
		}
		else if ( state == 1 )
		{
			state = 2;
			timer = 200;
		}
		else if ( state == 0 )
		{
			return;
		}

		float frame = 0.0f;
		if ( state == 2 )
		{
			if ( timer < 1 )
			{
				state = 0;
				kind = 0;
				return;
			}
			// Alice divides by the start time unchecked
			float ratio = start ? shared.itemTime / start : 0.0f;
			float f = 35.0f * ratio + 15.0f;
			if ( f < 0.0f ) f = 0.0f;
			frame = f + 50.0f;
			if ( ratio == 0.0f )
			{
				state = 0;
				return;
			}
		}
		else if ( state == 1 )
		{
			if ( timer < 1 )
			{
				state = 2;
				timer = 1;
			}
			else
			{
				timer -= frametime;
				float f = timer / 200.0f * 50.0f;
				frame = f >= 0.0f ? f : 0.0f;
			}
		}

		if ( frame < 0.0f ) frame = 0.0f;
		if ( frame > 100.0f ) frame = 100.0f;
		Draw( (int)frame );
	}
};

struct AliceHud
{
	HudPart healthBack, healthBar, manaBack, manaBar;
	HudRiser healthRiser, manaRiser;
	HudWeaponFoldout weapon;
	HudItemFoldout item;

	int lastRealtime = 0;
	int shownDelay = 0; // Alice waits 550 ms before showing the HUD

	AliceHud()
	{
		// positions and sizes from Alice's AliceHud setup (ref: 3ae6ff08)
		Setup( healthBack, "models/hud_health_back.tik", -312, -25, 2.45f );
		Setup( healthRiser, "models/hud_health_riser.tik", -312, -25, 2.45f );
		Setup( weapon, "models/hud_foldout_knife.tik", -275, 182, 6.0f );
		Setup( healthBar, "models/hud_health_bar.tik", -312, 42, 1.2f );
		Setup( item, "models/hud_itemfoldout.tik", 275, 182, 6.0f );
		Setup( manaBack, "models/hud_mana_back.tik", 312, -25, 2.45f );
		Setup( manaRiser, "models/hud_mana_riser.tik", 312, -25, 2.45f );
		Setup( manaBar, "models/hud_mana_bar.tik", 312, 42, 1.2f );
		healthRiser.stat = 0;
		manaRiser.stat = 8;
	}

	static void Setup( HudPart &part, const char *model, float x, float y, float size )
	{
		part.model.Set( model );
		part.posX = x;
		part.posY = y;
		part.size = size;
		part.anchor = x < 0 ? -1 : 1;
	}

	void Draw( int realtime, bool visible )
	{
		int frametime = realtime - lastRealtime;
		lastRealtime = realtime;
		if ( frametime < 0 || frametime > 1000 )
		{
			frametime = 0;
		}

		if ( !visible )
		{
			shownDelay = 0;
			return;
		}
		if ( shownDelay < 550 )
		{
			shownDelay += frametime;
			return;
		}

		healthBack.Draw( 0 );
		healthRiser.Update( frametime );
		weapon.Update( frametime );
		healthBar.Draw( 0 );
		item.Update( frametime );
		manaBack.Draw( 0 );
		manaRiser.Update( frametime );
		manaBar.Draw( 0 );
	}
};

AliceHud *s_aliceHud = nullptr;

/* the centerprint/locationprint message: 4 seconds, a 750 ms fade at each end */
struct CenterPrint
{
	std::string text;
	int shader = 0;         // "@name" prints a picture
	float fadeRate = 1.0f;  // the optional alpha argument scales the fades
	float time = 0.0f;      // msec left
	bool located = false;   // locationprint
	int x = -1, y = -1;     // virtual pixels; -1 centres
	int w = 0, h = 0;       // the picture's size
	fontheader_t *font = nullptr;
	bool fontTried = false;

	void Set( const char *message, float rate )
	{
		text = message;
		shader = message[0] == '@' ? UI_RegisterShader( message + 1 ) : 0;
		fadeRate = rate;
		time = 4000.0f;
		located = false;
	}

	float Alpha() const
	{
		float alpha;
		if ( time > 3250.0f )
		{
			alpha = 1.0f - ( time - 3250.0f ) / 750.0f * fadeRate;
		}
		else if ( time >= 750.0f )
		{
			return 1.0f;
		}
		else
		{
			alpha = time / 750.0f * fadeRate;
		}
		return alpha < 0.0f ? 0.0f : alpha > 1.0f ? 1.0f : alpha;
	}

	fontheader_t *Font()
	{
		if ( !font && !fontTried )
		{
			fontTried = true;
			font = uii.Rend_LoadFont( "courier-14" ); // the game view widget's font
		}
		return font ? font : UI_DefaultFont();
	}

	void Draw( int frametime )
	{
		if ( time <= 0.0f )
		{
			return;
		}

		float alpha = Alpha();
		if ( shader )
		{
			UIRect rect;
			rect.w = located && w ? (float)w : (float)uii.Rend_GetShaderWidth( shader );
			rect.h = located && h ? (float)h : (float)uii.Rend_GetShaderHeight( shader );
			rect.x = located && x != -1 ? (float)x : ( 640.0f - rect.w ) * 0.5f;
			rect.y = located && y != -1 ? (float)y : ( 480.0f - rect.h ) * 0.5f;
			UI_DrawPic( rect, shader, false, alpha );
		}
		else
		{
			fontheader_t *f = Font();
			float width = UI_TextWidth( f, text.c_str() );
			float height = UI_FontHeight( f );
			float left = located && x != -1 ? (float)x : ( 640.0f - width ) * 0.5f;
			float top = located && y != -1 ? (float)y : ( 480.0f - height ) * 0.5f;
			UIColor black;
			black.r = black.g = black.b = 0.0f;
			UI_DrawString( f, text.c_str(), left + 1.0f, top + 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, black, alpha );
			UI_DrawString( f, text.c_str(), left, top, 1.0f, 0.0f, 0.0f, 0.0f, UIColor(), alpha );
		}

		time -= frametime;
		if ( time < 0.0f )
		{
			time = 0.0f;
		}
	}
};

CenterPrint *s_centerPrint = nullptr;
int s_lastHudTime = 0;

/*
AliceDialogText: a 384x64 parchment at the bottom of the screen; the text is
word-wrapped into lines 296 wide, fades in over 200 ms, stays 5 s (or the
"*time" the game gives, + 200 ms) and fades out over 1 s. Longer text than
the parchment holds scrolls up through the time it is shown.
*/
struct DialogText
{
	static constexpr float WIDTH = 384.0f, HEIGHT = 64.0f;
	static constexpr float LINE_WIDTH = WIDTH - 88.0f; // 296
	static constexpr float TEXT_X = 40.0f;

	UIRect rect;
	std::vector<std::string> lines;
	fontheader_t *font = nullptr;
	bool fontTried = false;
	int leftFrame = 0, rightFrame = 0;
	float fadeIn = 200.0f, hold = 5000.0f, fadeOut = 1000.0f; // msec
	int start = -99999;
	int scrollTimer = 0;
	int lastFirst = -1;

	DialogText()
	{
		rect.x = (float)(int)( ( 640.0f - WIDTH ) * 0.5f );
		rect.y = (float)(int)( 480.0f - HEIGHT - 10.0f );
		rect.w = WIDTH;
		rect.h = HEIGHT;
	}

	fontheader_t *Font()
	{
		if ( !font && !fontTried )
		{
			fontTried = true;
			font = uii.Rend_LoadFont( "asrafel" );
		}
		return font ? font : UI_DefaultFont();
	}

	float LineHeight() { return UI_FontHeight( Font() ) - 10.0f; }

	int MaxLines()
	{
		float lineHeight = LineHeight();
		int count = lineHeight > 0.0f ? (int)( HEIGHT / lineHeight ) : 1;
		return count < 1 ? 1 : count;
	}

	float CharWidth( char c )
	{
		char s[2] = { c, 0 };
		return c == '\n' ? 0.0f : UI_TextWidth( Font(), s );
	}

	static float Arg( const char *text, size_t len ) { return (float)atof( text + len ); }

	// "*" lines set the timing, as in Alice (ref: 0aa3568c)
	void Control( const char *text )
	{
		if ( !_strnicmp( text, "*fadetime", 9 ) )
		{
			float t = Arg( text, 10 ) * 1000.0f;
			if ( t > 0.0f ) hold = t;
		}
		else if ( !_strnicmp( text, "*fadespeed", 10 ) )
		{
			float t = Arg( text, 11 ) * 1000.0f;
			if ( t > 0.0f ) fadeOut = t;
		}
		else if ( !_strnicmp( text, "*fadeinspeed", 12 ) )
		{
			float t = Arg( text, 13 ) * 1000.0f;
			if ( t > 0.0f ) fadeIn = t;
		}
		else if ( !_strnicmp( text, "*position", 9 ) )
		{
			// kept by Alice (1..10) but not used when drawing
		}
		else if ( !_strnicmp( text, "*cleartext", 10 ) )
		{
			lastFirst = 0;
			scrollTimer = 0;
			lines.clear();
		}
		else if ( !_strnicmp( text, "*resetdialog", 12 ) )
		{
			start = -99999;
		}
		else if ( !_strnicmp( text, "*time", 5 ) )
		{
			float t = Arg( text, 6 ) * 1000.0f;
			fadeIn = 200.0f;
			hold = t > 0.0f ? t + 200.0f : 5000.0f;
			fadeOut = 1000.0f;
		}
	}

	void Print( const char *text )
	{
		if ( text[0] == '*' )
		{
			Control( text );
			return;
		}

		std::string s = text;
		if ( s.empty() || s.back() != '\n' )
		{
			s += '\n';
		}

		// break at the last space before the line is too wide
		float width = 0.0f;
		int lastSpace = -1;
		for ( int i = 0; i < (int)s.size(); i++ )
		{
			char c = s[i];
			if ( c == ' ' )
			{
				lastSpace = i;
				if ( width == 0.0f )
				{
					continue; // no space at the start of a line
				}
			}
			width += CharWidth( c );
			if ( width > LINE_WIDTH )
			{
				width = 0.0f;
				if ( c == ' ' )
				{
					s[i] = '\n';
				}
				else if ( lastSpace >= 0 )
				{
					s[lastSpace] = '\n';
					i = lastSpace;
					lastSpace = -1;
				}
			}
			else if ( c == '\n' )
			{
				width = 0.0f;
				lastSpace = -1;
			}
		}

		// the lines; a word wider than a line is cut
		lines.clear();
		lines.emplace_back();
		width = 0.0f;
		for ( char c : s )
		{
			if ( c == '\n' )
			{
				lines.emplace_back();
				width = 0.0f;
				continue;
			}
			float w = CharWidth( c );
			width += w;
			if ( width > LINE_WIDTH )
			{
				lines.emplace_back();
				width = w;
			}
			lines.back() += c;
		}

		start = ui.realtime;
	}

	void Draw( int frametime )
	{
		int t = ui.realtime - start;
		float alpha;
		if ( t < 0 || t >= hold + fadeOut )
		{
			lastFirst = -1;
			return;
		}
		if ( t < fadeIn )
		{
			alpha = t / fadeIn;
		}
		else if ( t < hold )
		{
			alpha = 1.0f;
		}
		else
		{
			alpha = 1.0f - ( t - hold ) / fadeOut;
		}

		if ( !leftFrame )
		{
			leftFrame = UI_RegisterShader( "ui/dialog/leftFrame.tga" );
			rightFrame = UI_RegisterShader( "ui/dialog/rightFrame.tga" );
		}
		UIRect half = rect;
		half.w = rect.w * 0.5f;
		UI_DrawPic( half, leftFrame, false, alpha );
		half.x += half.w;
		UI_DrawPic( half, rightFrame, false, alpha );

		int count = (int)lines.size();
		if ( !count )
		{
			return;
		}

		UIColor color;
		color.r = 0.1242f;
		color.g = 0.0984f;
		color.b = 0.0164f;
		float lineHeight = LineHeight();
		int maxLines = MaxLines();
		fontheader_t *f = Font();

		if ( maxLines < count )
		{
			// scrolls up through the time it is shown
			int first = (int)ceilf( t / hold * ( count - maxLines ) );
			int last = first - 1 + maxLines;
			if ( count < last )
			{
				first = count - maxLines + 1;
				last = count;
			}
			float y = -lineHeight * ( first - 1 );
			if ( first != 1 && first != lastFirst )
			{
				scrollTimer = 500;
			}
			if ( scrollTimer > 0 )
			{
				y += scrollTimer / 500.0f * lineHeight;
			}
			for ( int i = 1; i <= last; i++, y += lineHeight )
			{
				if ( y >= -lineHeight && y <= HEIGHT + lineHeight )
				{
					UI_DrawString( f, lines[i - 1].c_str(), rect.x + TEXT_X, rect.y + y, 1.0f, 0.0f, 0.0f, 0.0f, color, alpha );
				}
			}
			lastFirst = first;
			scrollTimer -= frametime;
			return;
		}

		// the last line at the bottom (an empty one after a final newline)
		float y = HEIGHT - lineHeight;
		for ( int i = count; i > 0 && y > -lineHeight; i--, y -= lineHeight )
		{
			UI_DrawString( f, lines[i - 1].c_str(), rect.x + TEXT_X, rect.y + y, 1.0f, 0.0f, 0.0f, 0.0f, color, alpha );
		}
	}
};

DialogText *s_dialog = nullptr;

} // namespace

/*
==============================================================================
Entry points
==============================================================================
*/

void UI_InitHUD( void )
{
	uii.Cvar_Create( "ui_hud", "1", UILIB_CVAR_ARCHIVE );
	uii.Cvar_Create( "ui_hudScale", "1", UILIB_CVAR_ARCHIVE );
	if ( ui.game == GAME_ALICE && !s_aliceHud )
	{
		s_aliceHud = new AliceHud();
	}
	if ( !s_centerPrint )
	{
		s_centerPrint = new CenterPrint();
	}
	if ( ui.game == GAME_ALICE && !s_dialog )
	{
		uii.Cvar_Create( "ui_subtitles", "1", UILIB_CVAR_ARCHIVE );
		s_dialog = new DialogText();
	}
	if ( ui.game == GAME_FAKK )
	{
		UI_InitFakkHud();
	}
	s_lastHudTime = ui.realtime;
}

void UI_ShutdownHUD( void )
{
	delete s_aliceHud;
	s_aliceHud = nullptr;
	delete s_centerPrint;
	s_centerPrint = nullptr;
	delete s_dialog;
	s_dialog = nullptr;
	UI_ShutdownFakkHud();
}

/* the game's WidgetPrintf (Alice's UI_WidgetPrint; ref: 351b6b07): only
   the subtitles take text; another name is reported and printed to the console */
void UI_WidgetPrint( const char *widget, const char *text )
{
	if ( s_dialog && widget && !_stricmp( widget, "aliceDialog" ) )
	{
		s_dialog->Print( text );
		return;
	}
	uii.Printf( "WARNING: UI_WidgetPrint couldn't find widget named %s\n", widget ? widget : "" );
	uii.Printf( "%s", text );
}

/* as in Alice's UI frame (ref: 5a4b176e): shown while ui_hud is set, the game is
   on screen, no menu is open and bit 0 of stats[5] is clear (the game sets it
   to hide the HUD) */
void UI_DrawHUD( int realtime )
{
	int frametime = realtime - s_lastHudTime;
	s_lastHudTime = realtime;
	if ( frametime < 0 || frametime > 1000 )
	{
		frametime = 0;
	}
	ui.realtime = realtime;
	UI_BeginFrame();

	if ( s_aliceHud )
	{
		bool visible = uii.Client_IsActive() && uii.Cvar_GetValue( "ui_hud" ) != 0.0f &&
		               !( uii.Client_GetPlayerStat( 5 ) & 1 ) && !UI_CurrentMenu();
		s_aliceHud->Draw( realtime, visible );
		UI_BeginFrame();
	}
	if ( ui.game == GAME_FAKK )
	{
		UI_DrawFakkHud();
		UI_BeginFrame();
		UI_DrawInventory();
		UI_BeginFrame();
	}
	if ( s_dialog && uii.Cvar_GetValue( "ui_subtitles" ) != 0.0f && !UI_CurrentMenu() )
	{
		s_dialog->Draw( frametime );
	}
	if ( s_centerPrint )
	{
		s_centerPrint->Draw( frametime );
	}
}

static float UI_PrintAlphaArg( int arg )
{
	return uii.Cmd_Argc() > arg ? (float)atof( uii.Cmd_Argv( arg ) ) : 1.0f;
}

/* centerprint <string> [alpha] */
void UI_CenterPrint_f( void )
{
	if ( uii.Cmd_Argc() < 2 )
	{
		uii.Printf( "Usage: centerprint string [alpha]\n" );
		return;
	}
	UI_CenterPrint( uii.Cmd_Argv( 1 ), UI_PrintAlphaArg( 2 ) );
}

void UI_CenterPrint( const char *text, float alpha )
{
	if ( s_centerPrint )
	{
		s_centerPrint->Set( text, alpha );
	}
}

/* locationprint <x> <y> <string> [alpha] [width height] */
void UI_LocationPrint_f( void )
{
	if ( uii.Cmd_Argc() < 4 )
	{
		uii.Printf( "Usage: locationprint x y string [alpha]\n" );
		return;
	}
	if ( s_centerPrint )
	{
		s_centerPrint->Set( uii.Cmd_Argv( 3 ), UI_PrintAlphaArg( 4 ) );
		s_centerPrint->located = true;
		s_centerPrint->x = atoi( uii.Cmd_Argv( 1 ) );
		s_centerPrint->y = atoi( uii.Cmd_Argv( 2 ) );
		s_centerPrint->w = uii.Cmd_Argc() > 6 ? atoi( uii.Cmd_Argv( 5 ) ) : 0;
		s_centerPrint->h = uii.Cmd_Argc() > 6 ? atoi( uii.Cmd_Argv( 6 ) ) : 0;
	}
}

/* ui_hud [1|0] */
void UI_Hud_f( void )
{
	if ( uii.Cmd_Argc() != 2 )
	{
		uii.Printf( "Usage: ui_hud [1|0]\n" );
		return;
	}
	uii.Cvar_Set( "ui_hud", atoi( uii.Cmd_Argv( 1 ) ) ? "1" : "0" );
}
