/*
 * ui_inventory.h -- FAKK2's inventory script (global/inventory.scr), shared by
 * the inventory screen (ui_inventory.cpp) and the HUD's weapon models
 * (ui_fakklabel.cpp)
 */
#pragma once

#include <string>
#include <vector>

struct UIRect;

enum { FAKK_MOVE_NONE, FAKK_MOVE_BOB, FAKK_MOVE_SPIN };

// how an item's model sits in its window: the inventory's keys or the hud* ones
struct FakkModelPose
{
	float scale = 1.0f;
	float angles[3] = { 0.0f, 0.0f, 0.0f };
	float angleDeltas[3] = { 45.0f, 0.0f, 0.0f };
	float rotateOffset[3] = { 0.0f, 0.0f, 0.0f };
	float offset[3] = { 0.0f, 0.0f, 0.0f };
	int   move = FAKK_MOVE_NONE;
};

// equip's flags
enum
{
	FAKK_EQUIP_LEFT  = 1,
	FAKK_EQUIP_RIGHT = 2,
	FAKK_EQUIP_DUAL  = 4,
	FAKK_EQUIP_USE   = 8,
	FAKK_EQUIP_NONE  = 16
};

struct FakkItem
{
	std::string name;
	std::string ammo;      // the ammo's name, for the bar and checkammo
	std::string command;   // run instead of "use"
	std::string model;
	std::string hudModel;  // the HUD's model; model without one
	std::string anim;
	int   equip = 0;
	bool  checkAmmo = false;
	FakkModelPose pose;
	FakkModelPose hudPose;

	int   bgShader = 0;
	int   barShader = 0;
	int   selShader = 0;
	bool  selOnTop = false;
	float modelWindow[4] = { 0.0f, 0.0f, 1.0f, 1.0f }; // x y w h, fractions of the row
	int   width = 0;
	int   height = 0;
	int   barWidth = 0;
	int   barHeight = 0;
	int   barOffsetX = 0;
	int   barOffsetY = 0;

	int   handle = -1;     // the registered models, -1 before the first draw
	int   hudHandle = -1;
};

struct FakkItemType
{
	std::string name;
	int   buttonShader = 0;
	int   hoverShader = 0;
	int   selShader = 0;
	int   bgShader = 0;    // behind the whole item list
	bool  bgTile = false;
	// the defaults of the type's items
	int   width = 0;
	int   height = 0;
	int   barWidth = 0;
	int   barHeight = 0;
	int   barOffsetX = 0;
	int   barOffsetY = 0;
	std::vector<FakkItem> items;
};

enum { FAKK_ALIGN_LEFT, FAKK_ALIGN_RIGHT };

struct FakkInventoryDef
{
	int   vertOffset = 0;
	int   horizOffset = 0;
	int   width = 0;   // a type's button
	int   height = 0;
	int   align = FAKK_ALIGN_RIGHT;
	int   cascade = FAKK_ALIGN_LEFT; // the side the item list opens to
	std::string selectSound;
	std::string rejectSound;
	std::string changeSound;
	std::vector<FakkItemType> types;
};

// the script of ui_inventoryfile, loaded at the first use after UI_ResetInventoryDef
FakkInventoryDef &UI_InventoryDef( void );
void UI_ResetInventoryDef( void );
FakkItem *UI_FindInventoryItem( const char *name );

// the item's model in rect: its inventory pose, or its HUD's; animate turns
// it by its move
void UI_DrawInventoryModel( FakkItem &item, bool hud, const UIRect &rect, bool animate );
