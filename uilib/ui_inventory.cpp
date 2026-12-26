/*
 * ui_inventory.cpp -- FAKK2's inventory screen (ref: b8de7cf9)
 *
 * fakk2 draws the inventory in the engine, from the script in
 * ui_inventoryfile (global/inventory.scr): a column of item types, one
 * button each, at a side of the screen, and the open type's items in a list
 * beside it, each with its model (turning while selected) and its ammo bar.
 *
 *   inventory          opens it for the mouse, at the first type
 *   warpinv <type>     opens it for the keyboard, at that type's first item
 *   nextinv, previnv   opens it for the keyboard, at the next or previous
 *                      item the player has, across the types
 *
 * While it is open the keys bound to those commands and to +attackleft and
 * +attackright move through it and use the selected item (in the left or
 * right hand); the mouse wheel steps, and for the mouse the arrows and the
 * buttons too. Every other key keeps its binding, so the player still moves.
 * Using an item sends the game "use <item> <hand>" or the item's command. It
 * closes itself 5 seconds after the last change, at once after a use from
 * the keyboard, or with Escape.
 *
 * The HUD's weapon models come from the same script (ui_fakklabel.cpp).
 */
#include "ui_local.h"
#include "ui_widget.h"
#include "ui_script.h"
#include "ui_inventory.h"
#include "../qcommon/keycodes.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace
{

// Client_GetPlayerStat: the playerState's arrays after the 32 stats
const int FAKK_INVENTORY_NAMES = 64; // inventory_name_index[32]
const int FAKK_AMMO_NAMES = 96;      // ammo_name_index[32]
const int FAKK_AMMO_AMOUNT = 128;    // ammo_amount[32]
const int FAKK_AMMO_MAX = 160;       // max_ammo_amount[32]
const int FAKK_NUM_SLOTS = 32;
const int FAKK_CS_ITEMS = 0x380;     // the item and ammo names' configstrings

const int INVENTORY_TIMEOUT = 5000;  // msec after the last change

const float FAKK_MODEL_DISTANCE = 1.8657f; // 0.5 / tan(15 degrees): the largest side fills the view
const float FAKK_MODEL_FOV = 30.0f;
const float FAKK_MODEL_MOVE_SPEED = 0.003f; // bob and spin, per msec
const float FAKK_MODEL_LIGHT = 150.0f;      // ambient and directed light without a world

/*
==============================================================================
The script (ref: b016dd10)
==============================================================================
*/

FakkInventoryDef s_def;
bool s_defLoaded = false;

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

int ParseMove( const char *arg )
{
	return !_stricmp( arg, "bob" ) ? FAKK_MOVE_BOB : !_stricmp( arg, "spin" ) ? FAKK_MOVE_SPIN : FAKK_MOVE_NONE;
}

// the keys of a model pose, with or without the hud prefix; false if k is none
bool ParsePoseKey( const char *k, const UIArgs &args, FakkModelPose &pose )
{
	const char *arg = args.empty() ? "" : args[0].c_str();

	if ( !_stricmp( k, "scale" ) )               pose.scale = (float)atof( arg );
	else if ( !_stricmp( k, "angles" ) )         ParseVector( args, pose.angles );
	else if ( !_stricmp( k, "angledeltas" ) )    ParseVector( args, pose.angleDeltas );
	else if ( !_stricmp( k, "rotateoffset" ) )   ParseVector( args, pose.rotateOffset );
	else if ( !_stricmp( k, "offset" ) )         ParseVector( args, pose.offset );
	else if ( !_stricmp( k, "move" ) )           pose.move = ParseMove( arg );
	else                                         return false;
	return true;
}

int ParseEquip( const UIArgs &args )
{
	int equip = 0;
	for ( const std::string &arg : args )
	{
		const char *a = arg.c_str();
		if ( !_stricmp( a, "left" ) )        equip |= FAKK_EQUIP_LEFT;
		else if ( !_stricmp( a, "right" ) )  equip |= FAKK_EQUIP_RIGHT;
		else if ( !_stricmp( a, "dual" ) )   equip |= FAKK_EQUIP_DUAL;
		else if ( !_stricmp( a, "use" ) )    equip |= FAKK_EQUIP_USE;
		else if ( !_stricmp( a, "none" ) )   equip |= FAKK_EQUIP_NONE;
		else UI_Warning( "inventory: unknown equip %s\n", a );
	}
	return equip;
}

void ParseItemKey( const char *k, const UIArgs &args, FakkItem &item )
{
	const char *arg = args.empty() ? "" : args[0].c_str();
	int value = atoi( arg );

	if ( !_strnicmp( k, "hud", 3 ) && ParsePoseKey( k + 3, args, item.hudPose ) ) {}
	else if ( ParsePoseKey( k, args, item.pose ) ) {}
	else if ( !_stricmp( k, "ammo" ) )                item.ammo = arg;
	else if ( !_stricmp( k, "equip" ) )               item.equip |= ParseEquip( args );
	else if ( !_stricmp( k, "checkammo" ) )           item.checkAmmo = value != 0;
	else if ( !_stricmp( k, "command" ) )             item.command = arg;
	else if ( !_stricmp( k, "model" ) )               item.model = arg;
	else if ( !_stricmp( k, "hudmodel" ) )            item.hudModel = arg;
	else if ( !_stricmp( k, "anim" ) )                item.anim = arg;
	else if ( !_stricmp( k, "bgshader" ) )            item.bgShader = UI_RegisterShader( arg );
	else if ( !_stricmp( k, "barshader" ) )           item.barShader = UI_RegisterShader( arg );
	else if ( !_stricmp( k, "selitem_shader" ) )      item.selShader = UI_RegisterShader( arg );
	else if ( !_stricmp( k, "selitem_shaderontop" ) ) item.selOnTop = true;
	else if ( !_stricmp( k, "width" ) )               item.width = value;
	else if ( !_stricmp( k, "height" ) )              item.height = value;
	else if ( !_stricmp( k, "barwidth" ) )            item.barWidth = value;
	else if ( !_stricmp( k, "barheight" ) )           item.barHeight = value;
	else if ( !_stricmp( k, "baroffsetx" ) )          item.barOffsetX = value;
	else if ( !_stricmp( k, "baroffsety" ) )          item.barOffsetY = value;
	else if ( !_stricmp( k, "modelwindow" ) )
	{
		std::string text;
		for ( const std::string &a : args )
		{
			text += a + ' ';
		}
		sscanf( text.c_str(), "%f %f %f %f", &item.modelWindow[0], &item.modelWindow[1], &item.modelWindow[2],
		        &item.modelWindow[3] );
	}
	else UI_Warning( "inventory: %s: unknown item key %s\n", item.name.c_str(), k );
}

void ParseTypeKey( const char *k, const UIArgs &args, FakkItemType &type )
{
	const char *arg = args.empty() ? "" : args[0].c_str();
	int value = atoi( arg );

	if ( !_stricmp( k, "button_shader" ) )     type.buttonShader = UI_RegisterShader( arg );
	else if ( !_stricmp( k, "hover_shader" ) ) type.hoverShader = UI_RegisterShader( arg );
	else if ( !_stricmp( k, "sel_shader" ) )   type.selShader = UI_RegisterShader( arg );
	else if ( !_stricmp( k, "bgshader" ) )     type.bgShader = UI_RegisterShader( arg );
	else if ( !_stricmp( k, "bg_tile" ) )      type.bgTile = true;
	else if ( !_stricmp( k, "width" ) )        type.width = value;
	else if ( !_stricmp( k, "height" ) )       type.height = value;
	else if ( !_stricmp( k, "barwidth" ) )     type.barWidth = value;
	else if ( !_stricmp( k, "barheight" ) )    type.barHeight = value;
	else if ( !_stricmp( k, "baroffsetx" ) )   type.barOffsetX = value;
	else if ( !_stricmp( k, "baroffsety" ) )   type.barOffsetY = value;
	else UI_Warning( "inventory: %s: unknown type key %s\n", type.name.c_str(), k );
}

void ParseInventoryKey( const char *k, const UIArgs &args )
{
	const char *arg = args.empty() ? "" : args[0].c_str();
	int value = atoi( arg );

	if ( !_stricmp( k, "inv_vert_offset" ) )       s_def.vertOffset = value;
	else if ( !_stricmp( k, "inv_horiz_offset" ) ) s_def.horizOffset = value;
	else if ( !_stricmp( k, "inv_width" ) )        s_def.width = value;
	else if ( !_stricmp( k, "inv_height" ) )       s_def.height = value;
	else if ( !_stricmp( k, "inv_align" ) )        s_def.align = !_stricmp( arg, "left" ) ? FAKK_ALIGN_LEFT : FAKK_ALIGN_RIGHT;
	else if ( !_stricmp( k, "inv_cascade" ) )      s_def.cascade = !_stricmp( arg, "right" ) ? FAKK_ALIGN_RIGHT : FAKK_ALIGN_LEFT;
	else if ( !_stricmp( k, "inv_selectsound" ) )  s_def.selectSound = arg;
	else if ( !_stricmp( k, "inv_rejectsound" ) )  s_def.rejectSound = arg;
	else if ( !_stricmp( k, "inv_changesound" ) )  s_def.changeSound = arg;
	else UI_Warning( "inventory: unknown key %s\n", k );
}

void LoadInventoryDef( void )
{
	s_defLoaded = true;
	s_def = FakkInventoryDef();

	char path[256];
	uii.Cvar_GetString( "ui_inventoryfile", path, sizeof( path ) );
	UIScript script;
	if ( !path[0] || !script.Load( path ) )
	{
		UI_Warning( "couldn't load the inventory %s\n", path );
		return;
	}

	FakkItemType *type = nullptr;
	FakkItem *item = nullptr;
	std::string token;
	UIArgs args;
	while ( script.GetToken( true, token ) )
	{
		script.GetLineArgs( args );
		const char *k = token.c_str();

		if ( !strcmp( k, "{" ) )
		{
			continue;
		}
		if ( !strcmp( k, "}" ) )
		{
			type = nullptr;
			item = nullptr;
		}
		else if ( !_stricmp( k, "typedef" ) )
		{
			s_def.types.emplace_back();
			type = &s_def.types.back();
			type->name = args.empty() ? std::string() : args[0];
			item = nullptr;
		}
		else if ( type && !_stricmp( k, "item" ) )
		{
			type->items.emplace_back();
			item = &type->items.back();
			item->name = args.empty() ? std::string() : args[0];
			item->width = type->width;
			item->height = type->height;
			item->barWidth = type->barWidth;
			item->barHeight = type->barHeight;
			item->barOffsetX = type->barOffsetX;
			item->barOffsetY = type->barOffsetY;
		}
		else if ( item )
		{
			ParseItemKey( k, args, *item );
		}
		else if ( type )
		{
			ParseTypeKey( k, args, *type );
		}
		else
		{
			ParseInventoryKey( k, args );
		}
	}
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
The player's items and ammo
==============================================================================
*/

// the slot of name in one of the playerState's name arrays, or -1
int FindSlot( int names, const std::string &name )
{
	if ( name.empty() )
	{
		return -1;
	}
	for ( int i = 0; i < FAKK_NUM_SLOTS; i++ )
	{
		int index = uii.Client_GetPlayerStat( names + i );
		if ( index <= 0 )
		{
			continue;
		}
		if ( !_stricmp( uii.Client_GetConfigString( FAKK_CS_ITEMS + index ), name.c_str() ) )
		{
			return i;
		}
	}
	return -1;
}

bool HasItem( const FakkItem &item )
{
	return FindSlot( FAKK_INVENTORY_NAMES, item.name ) >= 0;
}

// the ammo's amount, and its most in max; 0 if the player has none
int AmmoAmount( const std::string &ammo, int *max )
{
	int slot = FindSlot( FAKK_AMMO_NAMES, ammo );
	if ( slot < 0 )
	{
		*max = 0;
		return 0;
	}
	*max = uii.Client_GetPlayerStat( FAKK_AMMO_MAX + slot );
	return uii.Client_GetPlayerStat( FAKK_AMMO_AMOUNT + slot );
}

/*
==============================================================================
The inventory screen's state
==============================================================================
*/

bool s_open = false;
bool s_mouseMode = false; // opened by inventory: the mouse moves a cursor
int  s_type = -1;         // the open type, -1 for none
int  s_item = -1;         // the selected item of the open type, -1 for none
int  s_closeTime = 0;

enum { SOUND_SELECT, SOUND_REJECT, SOUND_CHANGE };

void PlaySound( int which )
{
	const std::string &name = which == SOUND_SELECT ? s_def.selectSound
	                        : which == SOUND_REJECT ? s_def.rejectSound : s_def.changeSound;
	if ( !name.empty() )
	{
		UI_PlaySound( name );
	}
}

void ArmTimer( void )
{
	s_closeTime = ui.realtime + INVENTORY_TIMEOUT;
}

FakkItemType *OpenType( void )
{
	return s_type >= 0 && s_type < (int)s_def.types.size() ? &s_def.types[s_type] : nullptr;
}

FakkItem *SelectedItem( void )
{
	FakkItemType *type = OpenType();
	return type && s_item >= 0 && s_item < (int)type->items.size() ? &type->items[s_item] : nullptr;
}

// the column of type buttons, in virtual coordinates: its align side keeps to
// the real screen's edge
UIRect ColumnRect( void )
{
	float scale, offsetX, offsetY;
	UI_ScreenTransform( &scale, &offsetX, &offsetY );
	float left = -offsetX / scale;
	float right = ( ui.vidWidth - offsetX ) / scale;
	float top = -offsetY / scale;

	UIRect rect;
	rect.w = (float)s_def.width;
	rect.h = (float)( s_def.height * (int)s_def.types.size() );
	rect.x = s_def.align == FAKK_ALIGN_RIGHT ? right + s_def.horizOffset - rect.w : left + s_def.horizOffset;
	rect.y = top + s_def.vertOffset;
	return rect;
}

// the open type's item list, beside the column at its top
UIRect ListRect( const FakkItemType &type )
{
	UIRect column = ColumnRect();
	UIRect rect;
	for ( const FakkItem &item : type.items )
	{
		if ( item.width > rect.w )
		{
			rect.w = (float)item.width;
		}
		rect.h += item.height;
	}
	rect.x = s_def.cascade == FAKK_ALIGN_RIGHT ? column.x + column.w : column.x - rect.w;
	rect.y = column.y;
	return rect;
}

UIRect TypeRect( int index )
{
	UIRect rect = ColumnRect();
	rect.y += (float)( index * s_def.height );
	rect.h = (float)s_def.height;
	return rect;
}

UIRect ItemRect( const FakkItemType &type, int index )
{
	UIRect list = ListRect( type );
	UIRect rect = list;
	for ( int i = 0; i < index; i++ )
	{
		rect.y += type.items[i].height;
	}
	rect.w = (float)type.items[index].width;
	rect.h = (float)type.items[index].height;
	return rect;
}

// the item of the open type's list under a point, -1 if none
int ItemAt( float x, float y )
{
	FakkItemType *type = OpenType();
	if ( !type )
	{
		return -1;
	}
	for ( int i = 0; i < (int)type->items.size(); i++ )
	{
		if ( ItemRect( *type, i ).Contains( x, y ) )
		{
			return i;
		}
	}
	return -1;
}

void WarpCursorTo( const UIRect &rect )
{
	if ( s_mouseMode )
	{
		UI_SetCursorPosition( rect.x + rect.w * 0.5f, rect.y + rect.h * 0.5f );
	}
}

// opens a type's item list, with no item selected
void SetType( int index, bool warp )
{
	ArmTimer();
	if ( index != s_type )
	{
		s_type = index;
		s_item = -1;
		if ( OpenType() )
		{
			PlaySound( SOUND_CHANGE );
		}
	}
	if ( warp && OpenType() )
	{
		WarpCursorTo( TypeRect( s_type ) );
	}
}

void SelectItem( int index, bool warp )
{
	FakkItemType *type = OpenType();
	if ( !type || index < 0 || index >= (int)type->items.size() )
	{
		return;
	}
	ArmTimer();
	if ( index != s_item )
	{
		s_item = index;
		PlaySound( SOUND_CHANGE );
	}
	if ( warp )
	{
		WarpCursorTo( ItemRect( *type, index ) );
	}
}

// from index on, by step, the first item of the open type that the player
// has: its index, or one out of the list
int NextOwned( int index, int step )
{
	const FakkItemType *type = OpenType();
	while ( type && index >= 0 && index < (int)type->items.size() )
	{
		if ( HasItem( type->items[index] ) )
		{
			return index;
		}
		index += step;
	}
	return index;
}

// nextinv and previnv: the next item the player has, in this type or the
// next one's (only one type further); the first item if there is none
void StepOwnedItem( int step )
{
	if ( !OpenType() )
	{
		SetType( 0, true );
	}
	FakkItemType *type = OpenType();
	if ( !type )
	{
		return;
	}

	int index = 0;
	if ( s_item >= 0 )
	{
		index = NextOwned( s_item + step, step );
		if ( index < 0 || index >= (int)type->items.size() )
		{
			int count = (int)s_def.types.size();
			SetType( ( s_type + step + count ) % count, false );
			type = OpenType();
			index = NextOwned( step > 0 ? 0 : (int)type->items.size() - 1, step );
			if ( index < 0 || index >= (int)type->items.size() )
			{
				index = 0;
			}
		}
	}
	SelectItem( index, false );
}

// the next or previous item of the open type, wrapping
void StepItem( int step )
{
	FakkItemType *type = OpenType();
	if ( !type || type->items.empty() )
	{
		return;
	}
	int count = (int)type->items.size();
	SelectItem( ( s_item + step + count ) % count, true );
}

// the next or previous type, wrapping
void StepType( int step )
{
	int count = (int)s_def.types.size();
	SetType( ( ( s_type < 0 ? 0 : s_type ) + step + count ) % count, true );
}

int FindType( const char *name )
{
	for ( int i = 0; i < (int)s_def.types.size(); i++ )
	{
		if ( !_stricmp( s_def.types[i].name.c_str(), name ) )
		{
			return i;
		}
	}
	return -1;
}

// warpinv: the type's list and its first item
void WarpTo( const char *name )
{
	int index = FindType( name );
	if ( index < 0 )
	{
		return;
	}
	SetType( index, true );
	SelectItem( 0, true );
}

bool Open( bool mouseMode )
{
	if ( s_open )
	{
		return true;
	}
	if ( ui.game != GAME_FAKK || !uii.Client_IsActive() || UI_CurrentMenu() )
	{
		return false;
	}
	FakkInventoryDef &def = UI_InventoryDef();
	if ( def.types.empty() )
	{
		UI_CenterPrint( "-- No inventory --", 1.0f );
		return false;
	}
	s_open = true;
	s_mouseMode = mouseMode;
	s_type = -1;
	s_item = -1;
	ArmTimer();
	UI_UpdateKeyCatcher();
	return true;
}

/*
 * The command that uses an item in a hand, or "" if none fits. The game's
 * use command equips a weapon in the hand its equip allows: both for a
 * two-handed one, the one asked for for a one-handed one; "use" uses an item
 */
std::string ItemCommand( const FakkItem &item, bool left )
{
	const char *name = item.name.c_str();
	char command[512];

	if ( !item.command.empty() )
	{
		return item.command + "\n";
	}
	if ( item.equip & FAKK_EQUIP_DUAL )
	{
		snprintf( command, sizeof( command ), "use \"%s\" dualhand\n", name );
	}
	else if ( left && ( item.equip & FAKK_EQUIP_LEFT ) )
	{
		snprintf( command, sizeof( command ), "use \"%s\" lefthand\n", name );
	}
	else if ( !left && ( item.equip & FAKK_EQUIP_RIGHT ) )
	{
		snprintf( command, sizeof( command ), "use \"%s\" righthand\n", name );
	}
	else if ( item.equip & FAKK_EQUIP_USE )
	{
		snprintf( command, sizeof( command ), "use \"%s\"\n", name );
	}
	else
	{
		return std::string();
	}
	return command;
}

/*
 * Uses the selected item in a hand. An item the player does not have, one
 * that equips nowhere, one whose ammo checkammo finds empty, or one with no
 * equip that fits the hand is rejected
 */
void UseItem( bool left )
{
	FakkItem *item = SelectedItem();
	if ( !item )
	{
		return;
	}
	ArmTimer();

	int max;
	std::string command;
	if ( HasItem( *item ) && !( item->equip & FAKK_EQUIP_NONE ) &&
	     !( item->checkAmmo && AmmoAmount( item->ammo, &max ) <= 0 ) )
	{
		command = ItemCommand( *item, left );
	}
	if ( command.empty() )
	{
		PlaySound( SOUND_REJECT );
		return;
	}
	uii.Cmd_Execute( command.c_str() );
	PlaySound( SOUND_SELECT );
	if ( !s_mouseMode )
	{
		UI_CloseInventory();
	}
}

// a mouse button on the column: its type's list, or that list's first item
// if it is open already
bool ClickColumn( float x, float y )
{
	UIRect column = ColumnRect();
	if ( !column.Contains( x, y ) || s_def.height <= 0 )
	{
		return false;
	}
	int index = (int)( ( y - column.y ) / s_def.height );
	if ( index == s_type )
	{
		SelectItem( 0, true );
	}
	else
	{
		SetType( index, true );
	}
	return true;
}

// the first word of a binding, and its second in arg
std::string BindingCommand( const char *binding, std::string *arg )
{
	std::string words[2];
	int count = 0;
	for ( const char *p = binding; *p && *p != ';' && count < 2; )
	{
		while ( *p == ' ' || *p == '\t' )
		{
			p++;
		}
		const char *start = p;
		while ( *p && *p != ' ' && *p != '\t' && *p != ';' )
		{
			p++;
		}
		if ( p > start )
		{
			words[count++].assign( start, p - start );
		}
	}
	*arg = words[1];
	return words[0];
}

/*
 * A key's binding while the inventory is open: true if it moved through the
 * inventory; false to run it as always
 */
bool BindingKey( int key )
{
	const char *binding = uii.Key_GetBinding( key );
	if ( !binding )
	{
		return false;
	}
	std::string arg;
	std::string command = BindingCommand( binding, &arg );
	const char *c = command.c_str();

	if ( !_stricmp( c, "+attackleft" ) || !_stricmp( c, "+attackright" ) )
	{
		// with no item selected nothing is used, and the weapon not swung
		UseItem( !_stricmp( c, "+attackleft" ) );
	}
	else if ( !_stricmp( c, "warpinv" ) )
	{
		int index = FindType( arg.c_str() );
		if ( index >= 0 && index == s_type && s_item >= 0 )
		{
			StepItem( 1 );
		}
		else
		{
			WarpTo( arg.c_str() );
		}
	}
	else if ( !_stricmp( c, "inventory" ) )
	{
		UI_CloseInventory();
	}
	else if ( !_stricmp( c, "nextinv" ) )
	{
		StepOwnedItem( 1 );
	}
	else if ( !_stricmp( c, "previnv" ) )
	{
		StepOwnedItem( -1 );
	}
	else
	{
		return false;
	}
	return true;
}

/*
==============================================================================
Drawing
==============================================================================
*/

// the ammo bar: from the bottom of the row, all of it or barwidth by
// barheight at its left; the shader tiled from the list's corner, moved by
// the bar offsets, so the bar uncovers it
void DrawAmmoBar( const FakkItem &item, const UIRect &list, float rowY )
{
	int max;
	int amount = AmmoAmount( item.ammo, &max );
	float frac = max > 0 ? (float)amount / max : 0.0f;
	frac = frac < 0.0f ? 0.0f : frac > 1.0f ? 1.0f : frac;

	UIRect bar;
	bar.x = list.x;
	if ( item.barWidth == 0 && item.barHeight == 0 )
	{
		bar.w = (float)item.width;
		bar.h = item.height * frac;
	}
	else
	{
		bar.w = (float)item.barWidth;
		bar.h = item.barHeight * frac;
	}
	bar.y = list.y + rowY + item.height - bar.h;
	if ( bar.w <= 0.0f || bar.h <= 0.0f )
	{
		return;
	}

	float imageW = (float)uii.Rend_GetShaderWidth( item.barShader );
	float imageH = (float)uii.Rend_GetShaderHeight( item.barShader );
	if ( imageW <= 0.0f || imageH <= 0.0f )
	{
		imageW = bar.w;
		imageH = bar.h;
	}
	float localY = bar.y - list.y;
	UIColor white;
	UI_DrawSubPic( bar, item.barShader, item.barOffsetX / imageW, ( localY + item.barOffsetY ) / imageH,
	               ( bar.w + item.barOffsetX ) / imageW, ( localY + bar.h + item.barOffsetY ) / imageH, white );
}

void DrawList( FakkItemType &type )
{
	UIRect list = ListRect( type );
	UI_DrawPic( list, type.bgShader, type.bgTile, 1.0f );

	float rowY = 0.0f;
	for ( int i = 0; i < (int)type.items.size(); i++ )
	{
		FakkItem &item = type.items[i];
		bool selected = i == s_item;
		UIRect row = { list.x, list.y + rowY, (float)item.width, (float)item.height };

		if ( !item.ammo.empty() && item.barShader )
		{
			DrawAmmoBar( item, list, rowY );
		}
		UI_DrawPic( row, item.bgShader, false, 1.0f );
		if ( selected && !item.selOnTop )
		{
			UI_DrawPic( row, item.selShader, false, 1.0f );
		}
		if ( HasItem( item ) )
		{
			UIRect window = { row.x + row.w * item.modelWindow[0], row.y + row.h * item.modelWindow[1],
			                  row.w * item.modelWindow[2], row.h * item.modelWindow[3] };
			UI_DrawInventoryModel( item, false, window, selected );
		}
		if ( selected && item.selOnTop )
		{
			UI_DrawPic( row, item.selShader, false, 1.0f );
		}
		rowY += item.height;
	}
}

} // namespace

/*
==============================================================================
Shared with the HUD
==============================================================================
*/

FakkInventoryDef &UI_InventoryDef( void )
{
	if ( !s_defLoaded )
	{
		LoadInventoryDef();
	}
	return s_def;
}

void UI_ResetInventoryDef( void )
{
	s_def = FakkInventoryDef();
	s_defLoaded = false;
}

FakkItem *UI_FindInventoryItem( const char *name )
{
	if ( !name || !name[0] )
	{
		return nullptr;
	}
	for ( FakkItemType &type : UI_InventoryDef().types )
	{
		for ( FakkItem &item : type.items )
		{
			if ( !_stricmp( item.name.c_str(), name ) )
			{
				return &item;
			}
		}
	}
	return nullptr;
}

/*
 * The model in a scene of rect: 30 degrees each way, the largest side filling
 * the view at scale 1, then moved by offset and by rotateoffset along its
 * turned axes (ref: b016dd10)
 */
void UI_DrawInventoryModel( FakkItem &item, bool hud, const UIRect &rect, bool animate )
{
	if ( !uii.Model_Draw )
	{
		return;
	}
	int &handle = hud ? item.hudHandle : item.handle;
	if ( handle < 0 )
	{
		handle = UI_RegisterModel( hud && !item.hudModel.empty() ? item.hudModel : item.model );
	}
	if ( !handle )
	{
		return;
	}
	const FakkModelPose &pose = hud ? item.hudPose : item.pose;

	uiModelDraw_t draw;
	memset( &draw, 0, sizeof( draw ) );
	UI_RectToScreen( rect, &draw.x, &draw.y, &draw.width, &draw.height );
	draw.fovX = FAKK_MODEL_FOV;
	draw.fovY = FAKK_MODEL_FOV;
	draw.model = handle;
	draw.anim = hud ? "" : item.anim.c_str();
	draw.scale = 1.0f;
	draw.time = ui.realtime;

	float move = 0.0f;
	if ( animate && pose.move == FAKK_MOVE_BOB )
	{
		move = sinf( ui.realtime * FAKK_MODEL_MOVE_SPEED );
	}
	else if ( animate && pose.move == FAKK_MOVE_SPIN )
	{
		move = ui.realtime * FAKK_MODEL_MOVE_SPEED;
	}
	for ( int i = 0; i < 3; i++ )
	{
		draw.angles[i] = pose.angles[i] + move * pose.angleDeltas[i];
	}

	float mins[3], maxs[3];
	uii.Model_Bounds( handle, mins, maxs );
	float extent = maxs[0] - mins[0];
	if ( maxs[1] - mins[1] > extent ) extent = maxs[1] - mins[1];
	if ( maxs[2] - mins[2] > extent ) extent = maxs[2] - mins[2];

	float axis[3][3];
	AnglesToAxis( draw.angles, axis );
	float origin[3] =
	{
		extent * pose.scale * FAKK_MODEL_DISTANCE,
		( mins[1] + maxs[1] ) * 0.5f,
		-( mins[2] + maxs[2] ) * 0.5f
	};
	for ( int i = 0; i < 3; i++ )
	{
		draw.origin[i] = origin[i] + pose.offset[i] + pose.rotateOffset[0] * axis[0][i] +
		                 pose.rotateOffset[1] * axis[1][i] + pose.rotateOffset[2] * axis[2][i];
	}

	// FAKK2's renderer lights a model in a scene without a world with 150 of
	// ambient and 150 of directed light; Alice's gives it none and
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
	// the renderer, as Alice's, doesn't turn the light into the model's space:
	// place it so that its direction is already the eye's as the model sees it
	for ( int i = 0; i < 3; i++ )
	{
		draw.lights[0].origin[i] = draw.origin[i] - ( draw.origin[0] * axis[i][0] +
		                           draw.origin[1] * axis[i][1] + draw.origin[2] * axis[i][2] );
	}
	draw.lights[0].intensity = radius;
	draw.lights[0].color[0] = draw.lights[0].color[1] = draw.lights[0].color[2] = level;
	draw.ambient = (int)FAKK_MODEL_LIGHT;

	uii.Model_Draw( &draw );
}

/*
==============================================================================
Entry points
==============================================================================
*/

bool UI_InventoryOpen( void )
{
	return s_open;
}

bool UI_InventoryWantsMouse( void )
{
	return s_open && s_mouseMode;
}

void UI_CloseInventory( void )
{
	if ( !s_open )
	{
		return;
	}
	s_open = false;
	s_type = -1;
	s_item = -1;
	UI_UpdateKeyCatcher();
}

void UI_ShutdownInventory( void )
{
	s_open = false;
	s_type = -1;
	s_item = -1;
	UI_ResetInventoryDef();
}

void UI_DrawInventory( void )
{
	if ( !s_open )
	{
		return;
	}
	if ( !uii.Client_IsActive() || UI_CurrentMenu() || ui.realtime - s_closeTime >= 0 )
	{
		UI_CloseInventory();
		return;
	}

	// the open type's button lights while the cursor is on the inventory
	bool hover = false;
	if ( s_mouseMode )
	{
		float x, y;
		UI_CursorPosition( &x, &y );
		hover = ColumnRect().Contains( x, y ) || ItemAt( x, y ) >= 0;
	}

	for ( int i = 0; i < (int)s_def.types.size(); i++ )
	{
		const FakkItemType &type = s_def.types[i];
		int shader = i != s_type ? type.buttonShader : hover ? type.hoverShader : type.selShader;
		UI_DrawPic( TypeRect( i ), shader, false, 1.0f );
	}
	if ( FakkItemType *type = OpenType() )
	{
		DrawList( *type );
	}
}

void UI_InventoryMouseMoved( void )
{
	if ( !UI_InventoryWantsMouse() )
	{
		return;
	}
	float x, y;
	UI_CursorPosition( &x, &y );
	int index = ItemAt( x, y );
	if ( index >= 0 )
	{
		SelectItem( index, false );
	}
}

bool UI_InventoryKeyEvent( int key, bool down )
{
	if ( !s_open )
	{
		return false;
	}
	if ( !down )
	{
		return true; // the engine has run the key's up command
	}
	if ( key == K_ESCAPE )
	{
		UI_CloseInventory();
		return true;
	}

	bool towardList = s_def.cascade == FAKK_ALIGN_LEFT ? key == K_LEFTARROW : key == K_RIGHTARROW;
	bool awayFromList = s_def.cascade == FAKK_ALIGN_LEFT ? key == K_RIGHTARROW : key == K_LEFTARROW;
	int step = key == K_MWHEELDOWN || ( s_mouseMode && key == K_DOWNARROW ) ? 1
	         : key == K_MWHEELUP || ( s_mouseMode && key == K_UPARROW ) ? -1 : 0;

	if ( step )
	{
		if ( s_item < 0 )
		{
			StepType( step );
		}
		else
		{
			StepItem( step );
		}
		return true;
	}
	if ( s_mouseMode && ( towardList || awayFromList ) )
	{
		if ( towardList && s_item < 0 )
		{
			SelectItem( 0, true );
		}
		else if ( awayFromList && s_item >= 0 )
		{
			s_item = -1;
			ArmTimer();
			WarpCursorTo( TypeRect( s_type ) );
		}
		return true;
	}
	if ( s_mouseMode && ( key == K_MOUSE1 || key == K_MOUSE2 ) )
	{
		float x, y;
		UI_CursorPosition( &x, &y );
		if ( ClickColumn( x, y ) )
		{
			return true;
		}
		int index = ItemAt( x, y );
		if ( index >= 0 )
		{
			SelectItem( index, false );
			UseItem( key == K_MOUSE1 );
			return true;
		}
	}
	return BindingKey( key );
}

/*
==============================================================================
Console commands
==============================================================================
*/

void UI_Inventory_f( void )
{
	if ( Open( true ) )
	{
		SetType( 0, true );
	}
}

void UI_WarpInv_f( void )
{
	bool open = Open( false );
	if ( uii.Cmd_Argc() != 2 )
	{
		uii.Printf( "Usage: warpinv <slot_name>\n" );
		return;
	}
	if ( open )
	{
		WarpTo( uii.Cmd_Argv( 1 ) );
	}
}

void UI_NextInv_f( void )
{
	if ( Open( false ) )
	{
		SetType( 0, true );
		StepOwnedItem( 1 );
	}
}

void UI_PrevInv_f( void )
{
	if ( Open( false ) )
	{
		SetType( 0, true );
		StepOwnedItem( -1 );
	}
}
