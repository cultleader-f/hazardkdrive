/*
 * ui_local.h -- uilib internals shared by the library's source files
 */
#pragma once

#include "ui_public.h"

extern uiimport_t uii; // the engine's services, copied in UILib_GetAPI

struct uiGlobals_t
{
	int game;          // uilibGame_t
	int vidWidth;
	int vidHeight;
	int realtime;      // last Refresh time, in msec

	int mouseX;        // cursor, in screen pixels
	int mouseY;

	bool hasCatcher;   // the UI holds the engine's key catcher
	int requestedMenu; // last UILIB_MENU_* asked for by the engine
};

extern uiGlobals_t ui;

const char *UI_GameName( void );
void UI_SetKeyCatcher( bool wantsInput );
