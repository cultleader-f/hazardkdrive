/*
 * ui_pulldown.cpp -- FAKK2's PulldownMenuContainer
 *
 * The options menus' drop-down lists (ui/options.urc, ui/advancedoptions.urc).
 * fakk2 builds one from three classes (ref: c204bcd6): the container
 * (the .urc widget), a pulldown bar inside it holding the named menus, and a
 * popup menu shown while one of them is pressed. FAKK2's menus use a single
 * menu, "MENU", drawn as a 16x16 arrow:
 *
 *   menushader <menu> <shader>        the menu's picture on the bar
 *   selmenushader <menu> <shader>     its picture while the popup is open
 *   addpopup <menu> <title> <type> <data>
 *                                     an entry: command or cvar (data is run),
 *                                     separator, or event / event_string
 *                                     (widget events: not supported)
 *   popup_fgcolor, popup_bgcolor, popup_highlight_fgcolor,
 *   popup_highlight_bgcolor <menu> r g b a
 *   highlight_fgcolor, highlight_bgcolor <menu> r g b a
 *                                     the bar's, behind a menu shown as text
 *
 * The popup works while mouse1 is held: pressing a menu opens it below the
 * menu, dragging highlights the entry under the cursor, and releasing over an
 * entry runs it. Releasing anywhere closes it. It is black with white text in
 * verdana-14; the highlighted entry is a white bar with black text.
 *
 * our additions:
 *   - A menu whose entries set r_mode lists the display's resolutions instead
 *     (at its refresh rate, 640x480 and up), with our own mode numbers:
 *     the .urc's carry FAKK2's.
 *   - A menu whose entries set s_milesdriver lists our drivers instead
 *     (UI_LNDItems): the .urc's are FAKK2's Miles providers.
 *   - A popup taller than the screen is cut to the screen's height and
 *     scrolls: arrows at its top and bottom, scrolling while the cursor is on
 *     them or beyond, and with the mouse wheel. fakk2's popups never
 *     needed it.
 */
#include "ui_local.h"
#include "ui_widget.h"
#include "../qcommon/keycodes.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace
{

const float POPUP_MARGIN_X = 24.0f;   // added to the widest entry
const float POPUP_MARGIN_Y = 8.0f;    // added to the entries' height
const float POPUP_TOP = 4.0f;         // the first entry's top
const float POPUP_TEXT_X = 4.0f;
const float POPUP_SEPARATOR = 8.0f;   // a separator's height
const float BAR_HIT_START = 2.0f;     // the bar's menus are hit from x = 2 (drawn from 0)
const float SCREEN_W = 640.0f;        // the virtual screen the popup must fit in
const float SCREEN_H = 480.0f;
const float SCROLL_ZONE = 12.0f;      // a scrolling popup's arrow strips, top and bottom
const int   SCROLL_INTERVAL = 80;     // msec between steps while the cursor is on an arrow

const UIColor COLOR_WHITE = { 1.0f, 1.0f, 1.0f, 1.0f };
const UIColor COLOR_BLACK = { 0.0f, 0.0f, 0.0f, 1.0f };

float ArgFloat( const UIArgs &args, size_t i )
{
	return i < args.size() ? (float)atof( args[i].c_str() ) : 0.0f;
}

bool ContainsNoCase( const std::string &text, const char *word )
{
	size_t len = strlen( word );
	for ( size_t i = 0; i + len <= text.size(); i++ )
	{
		if ( !_strnicmp( text.c_str() + i, word, len ) )
		{
			return true;
		}
	}
	return false;
}

// a triangle pointing up or down, centred in rect, of 1-unit rows
void DrawArrow( const UIRect &rect, bool up, const UIColor &color, float alpha )
{
	const int rows = 5;
	float cx = rect.x + rect.w * 0.5f;
	float top = rect.y + ( rect.h - rows ) * 0.5f;
	for ( int i = 0; i < rows; i++ )
	{
		float half = (float)( up ? i : rows - 1 - i ) + 0.5f;
		UIRect row = { cx - half, top + i, half * 2.0f, 1.0f };
		UI_FillRect( row, color, alpha );
	}
}

// "<menu> r g b a"
UIColor ArgMenuColor( const UIArgs &args )
{
	UIColor color;
	color.r = ArgFloat( args, 1 );
	color.g = ArgFloat( args, 2 );
	color.b = ArgFloat( args, 3 );
	color.a = args.size() > 4 ? ArgFloat( args, 4 ) : 1.0f;
	return color;
}

} // namespace

UIPulldownMenuContainer::UIPulldownMenuContainer() : UIWidget( "PulldownMenuContainer" )
{
}

UIPulldownMenuContainer::Pulldown *UIPulldownMenuContainer::FindPulldown( const std::string &title, bool create )
{
	for ( Pulldown &pulldown : m_pulldowns )
	{
		if ( pulldown.title == title )
		{
			return &pulldown;
		}
	}
	if ( !create )
	{
		return nullptr;
	}

	// fakk2's new menu: white on black, highlighted black on white
	Pulldown pulldown;
	pulldown.title = title;
	pulldown.highlightFg = COLOR_BLACK;
	pulldown.highlightBg = COLOR_WHITE;
	pulldown.fg = COLOR_WHITE;
	pulldown.bg = COLOR_BLACK;
	m_pulldowns.push_back( pulldown );
	return &m_pulldowns.back();
}

bool UIPulldownMenuContainer::Command( const std::string &keyword, const UIArgs &args )
{
	const char *k = keyword.c_str();
	std::string menu = args.empty() ? std::string() : args[0];

	if ( !_stricmp( k, "menushader" ) || !_stricmp( k, "selmenushader" ) )
	{
		if ( args.size() >= 2 )
		{
			Pulldown *pulldown = FindPulldown( menu, true );
			int shader = UI_RegisterShader( args[1] );
			if ( !_stricmp( k, "menushader" ) )
			{
				pulldown->shader = shader;
			}
			else
			{
				pulldown->selShader = shader;
			}
		}
		return true;
	}
	if ( !_stricmp( k, "addpopup" ) )
	{
		if ( args.size() >= 3 )
		{
			Entry entry;
			entry.title = args[1];
			const char *type = args[2].c_str();
			entry.data = args.size() >= 4 ? args[3] : std::string();
			if ( !_stricmp( type, "command" ) || !_stricmp( type, "cvar" ) )
			{
				entry.type = ENTRY_COMMAND;
			}
			else if ( !_stricmp( type, "separator" ) )
			{
				entry.type = ENTRY_SEPARATOR;
			}
			else
			{
				UI_Warning( "PulldownMenuContainer %s: popup type '%s' is not supported\n", m_name.c_str(), type );
				entry.type = ENTRY_NONE;
			}
			Pulldown *pulldown = FindPulldown( menu, true );
			if ( entry.type == ENTRY_COMMAND && ContainsNoCase( entry.data, "s_milesdriver" ) )
			{
				// the first one brings our list, the others are dropped
				if ( !pulldown->driverList )
				{
					pulldown->driverList = true;
					for ( const auto &item : *UI_LNDItems( "s_milesdriver" ) )
					{
						Entry driver;
						driver.type = ENTRY_COMMAND;
						driver.title = item.second;
						driver.data = "set s_milesdriver " + item.first;
						pulldown->entries.push_back( driver );
					}
				}
				return true;
			}
			pulldown->entries.push_back( entry );
			if ( entry.type == ENTRY_COMMAND && ContainsNoCase( entry.data, "r_mode" ) )
			{
				pulldown->modeList = true; // listed from the display when opened
			}
		}
		return true;
	}
	if ( !_stricmp( k, "popup_fgcolor" ) || !_stricmp( k, "popup_bgcolor" ) ||
	     !_stricmp( k, "popup_highlight_fgcolor" ) || !_stricmp( k, "popup_highlight_bgcolor" ) )
	{
		Pulldown *pulldown = FindPulldown( menu, false );
		if ( pulldown )
		{
			UIColor color = ArgMenuColor( args );
			if ( !_stricmp( k, "popup_fgcolor" ) )                pulldown->fg = color;
			else if ( !_stricmp( k, "popup_bgcolor" ) )           pulldown->bg = color;
			else if ( !_stricmp( k, "popup_highlight_fgcolor" ) ) pulldown->highlightFg = color;
			else                                                  pulldown->highlightBg = color;
		}
		return true;
	}
	if ( !_stricmp( k, "highlight_fgcolor" ) )
	{
		m_barHighlightFg = ArgMenuColor( args ); // the menu name is not used
		return true;
	}
	if ( !_stricmp( k, "highlight_bgcolor" ) )
	{
		m_barHighlightBg = ArgMenuColor( args );
		return true;
	}
	return UIWidget::Command( keyword, args );
}

fontheader_t *UIPulldownMenuContainer::PopupFont( void )
{
	if ( !m_popupFontTried )
	{
		m_popupFontTried = true;
		m_popupFont = uii.Rend_LoadFont( "verdana-14" );
	}
	return m_popupFont ? m_popupFont : UI_DefaultFont();
}

fontheader_t *UIPulldownMenuContainer::BarFont( void )
{
	return m_font ? m_font : UI_DefaultFont();
}

// a menu's size on the bar: its picture's, or its title's plus 8
void UIPulldownMenuContainer::ItemSize( const Pulldown &pulldown, float *w, float *h )
{
	if ( pulldown.shader )
	{
		*w = (float)uii.Rend_GetShaderWidth( pulldown.shader );
		*h = (float)uii.Rend_GetShaderHeight( pulldown.shader );
	}
	else
	{
		*w = UI_TextWidth( BarFont(), pulldown.title.c_str() ) + 8.0f;
		*h = UI_FontHeight( BarFont() );
	}
}

// the bar's height: its tallest menu, at least a line of text, plus 4
float UIPulldownMenuContainer::BarHeight( void )
{
	float height = UI_FontHeight( BarFont() );
	for ( const Pulldown &pulldown : m_pulldowns )
	{
		if ( pulldown.shader )
		{
			float h = (float)uii.Rend_GetShaderHeight( pulldown.shader );
			if ( h > height )
			{
				height = h;
			}
		}
	}
	return height + 4.0f;
}

int UIPulldownMenuContainer::PulldownAt( float x, float y, float *itemX, float *itemW )
{
	UIRect bar = { m_rect.x, m_rect.y, m_rect.w, BarHeight() };
	if ( !bar.Contains( x, y ) )
	{
		return -1;
	}

	float atX = BAR_HIT_START;
	for ( size_t i = 0; i < m_pulldowns.size(); i++ )
	{
		float w, h;
		ItemSize( m_pulldowns[i], &w, &h );
		if ( x - m_rect.x >= atX && x - m_rect.x < atX + w )
		{
			*itemX = m_rect.x + atX;
			*itemW = w;
			return (int)i;
		}
		atX += w;
	}
	return -1;
}

float UIPulldownMenuContainer::EntryHeight( const Entry &entry )
{
	return entry.type == ENTRY_SEPARATOR ? POPUP_SEPARATOR : UI_FontHeight( PopupFont() );
}

// a resolution menu's entries: the display's modes at its refresh rate, with
// our mode numbers
void UIPulldownMenuContainer::ListModes( Pulldown &pulldown )
{
	pulldown.entries.clear();

	int width, height;
	for ( int mode = 0; uii.Vid_GetModeInfo( mode, &width, &height ); mode++ )
	{
		if ( !uii.Vid_ModeListed( mode ) )
		{
			continue;
		}
		char text[32], command[64];
		snprintf( text, sizeof( text ), "%d x %d", width, height );
		snprintf( command, sizeof( command ), "set ui_newvidmode %d; set r_mode %d", mode, mode );
		Entry entry;
		entry.title = text;
		entry.type = ENTRY_COMMAND;
		entry.data = command;
		entry.mode = mode;
		pulldown.entries.push_back( entry );
	}
}

// the entries' area: below the top arrow and above the bottom one when the
// popup scrolls
float UIPulldownMenuContainer::ListTop( void ) const
{
	return POPUP_TOP + ( m_scrolls ? SCROLL_ZONE : 0.0f );
}

float UIPulldownMenuContainer::ListBottom( void ) const
{
	return m_popup.h - POPUP_MARGIN_Y + POPUP_TOP - ( m_scrolls ? SCROLL_ZONE : 0.0f );
}

// one past the last entry that fits from the first shown one
int UIPulldownMenuContainer::VisibleEnd( void )
{
	const std::vector<Entry> &entries = m_pulldowns[m_open].entries;
	float top = ListTop();
	int i = m_scroll;
	while ( i < (int)entries.size() && top + EntryHeight( entries[i] ) <= ListBottom() )
	{
		top += EntryHeight( entries[i] );
		i++;
	}
	return i;
}

// the first entry shown when the list is scrolled to its end
int UIPulldownMenuContainer::MaxScroll( void )
{
	const std::vector<Entry> &entries = m_pulldowns[m_open].entries;
	float room = ListBottom() - ListTop();
	int i = (int)entries.size();
	while ( i > 0 && room - EntryHeight( entries[i - 1] ) >= 0.0f )
	{
		room -= EntryHeight( entries[i - 1] );
		i--;
	}
	return i;
}

void UIPulldownMenuContainer::ScrollBy( int steps )
{
	int scroll = m_scroll + steps;
	int maxScroll = MaxScroll();
	m_scroll = scroll < 0 ? 0 : scroll > maxScroll ? maxScroll : scroll;
}

// opens the menu's popup below its place on the bar, or above or to the
// side where the screen ends (fakk2's popup Create); one taller than the
// screen is cut to it and scrolls
void UIPulldownMenuContainer::OpenPopup( int index, float itemX, float itemW )
{
	Pulldown &pulldown = m_pulldowns[index];
	if ( pulldown.modeList )
	{
		ListModes( pulldown );
	}

	float width = 0.0f, height = 0.0f;
	for ( const Entry &entry : pulldown.entries )
	{
		height += EntryHeight( entry );
		if ( entry.type != ENTRY_SEPARATOR )
		{
			float w = UI_TextWidth( PopupFont(), entry.title.c_str() );
			if ( w > width )
			{
				width = w;
			}
		}
	}

	m_open = index;
	m_selectedEntry = -1;
	m_scroll = 0;
	m_scrolls = false;
	if ( width == 0.0f || height == 0.0f )
	{
		m_popup = UIRect(); // nothing to show; the menu still shows as open
		return;
	}
	width += POPUP_MARGIN_X;
	height += POPUP_MARGIN_Y;
	if ( height > SCREEN_H )
	{
		height = SCREEN_H;
		m_scrolls = true;
	}

	// the menu's place on the bar, in the virtual screen
	float cursorX, cursorY, localX, localY;
	UI_CursorPosition( &cursorX, &cursorY );
	m_menu->LocalCursor( &localX, &localY );
	float originX = cursorX - localX, originY = cursorY - localY;
	UIRect item = { originX + itemX, originY + m_rect.y, itemW, BarHeight() };

	float x = item.x;
	float y = item.y + item.h;
	if ( x + width > SCREEN_W )
	{
		x = item.x + item.w;
		x = x < width ? ( SCREEN_W - width > 0.0f ? SCREEN_W - width : 0.0f ) : x - width;
	}
	if ( y + height > SCREEN_H )
	{
		y = item.y;
		y = y < height ? ( SCREEN_H - height > 0.0f ? SCREEN_H - height : 0.0f ) : y - height;
	}

	m_popup.x = x - originX;
	m_popup.y = y - originY;
	m_popup.w = width;
	m_popup.h = height;

	// a resolution list starts with the current one in view
	if ( m_scrolls && pulldown.modeList )
	{
		int current = atoi( UI_CvarValue( "r_mode" ).c_str() );
		for ( size_t i = 0; i < pulldown.entries.size(); i++ )
		{
			if ( pulldown.entries[i].mode == current )
			{
				m_scroll = (int)i;
				ScrollBy( -( VisibleEnd() - m_scroll ) / 2 );
				break;
			}
		}
	}
	m_lastScrollTime = ui.realtime;
}

int UIPulldownMenuContainer::EntryAt( float x, float y )
{
	if ( m_open < 0 || m_popup.w <= 0.0f )
	{
		return -1;
	}
	float px = x - m_popup.x, py = y - m_popup.y;
	if ( py < ListTop() || py >= ListBottom() || px < 2.0f || px >= m_popup.w - 2.0f )
	{
		return -1;
	}

	const std::vector<Entry> &entries = m_pulldowns[m_open].entries;
	float top = ListTop();
	int end = VisibleEnd();
	for ( int i = m_scroll; i < end; i++ )
	{
		float h = EntryHeight( entries[i] );
		if ( py >= top && py < top + h )
		{
			return i;
		}
		top += h;
	}
	return -1;
}

// a scrolling popup steps while the cursor is on an arrow or beyond it
void UIPulldownMenuContainer::AutoScroll( void )
{
	if ( !m_scrolls || ui.realtime - m_lastScrollTime < SCROLL_INTERVAL )
	{
		return;
	}

	float x, y;
	m_menu->LocalCursor( &x, &y );
	if ( x < m_popup.x || x >= m_popup.x + m_popup.w )
	{
		return;
	}

	int step = 0;
	if ( y < m_popup.y + ListTop() )
	{
		step = -1;
	}
	else if ( y >= m_popup.y + ListBottom() )
	{
		step = 1;
	}
	if ( step )
	{
		ScrollBy( step );
		m_selectedEntry = EntryAt( x, y );
		m_lastScrollTime = ui.realtime;
	}
}

void UIPulldownMenuContainer::MousePressed( float x, float y )
{
	MouseDragged( x, y );
}

// over the bar, the menu under the cursor opens; elsewhere the popup's entry
// under the cursor is highlighted (fakk2's pulldown drag)
void UIPulldownMenuContainer::MouseDragged( float x, float y )
{
	float itemX, itemW;
	int index = PulldownAt( x, y, &itemX, &itemW );

	if ( index >= 0 && index != m_open )
	{
		OpenPopup( index, itemX, itemW );
		return;
	}
	if ( m_open >= 0 )
	{
		m_selectedEntry = EntryAt( x, y );
	}
}

// the entry under the cursor runs; the popup closes wherever the button
// comes up
void UIPulldownMenuContainer::MouseReleased( float x, float y, bool inside )
{
	(void)inside;
	if ( m_open < 0 )
	{
		return;
	}

	int entry = EntryAt( x, y );
	if ( entry >= 0 )
	{
		const Entry &chosen = m_pulldowns[m_open].entries[entry];
		if ( chosen.type == ENTRY_COMMAND )
		{
			UI_Execute( chosen.data );
		}
	}
	ClosePopup();
}

// the wheel scrolls an open popup
bool UIPulldownMenuContainer::KeyEvent( int key )
{
	if ( m_open < 0 || !m_scrolls || ( key != K_MWHEELUP && key != K_MWHEELDOWN ) )
	{
		return false;
	}

	ScrollBy( key == K_MWHEELUP ? -1 : 1 );
	float x, y;
	m_menu->LocalCursor( &x, &y );
	m_selectedEntry = EntryAt( x, y );
	return true;
}

void UIPulldownMenuContainer::ClosePopup( void )
{
	m_open = -1;
	m_selectedEntry = -1;
	m_scroll = 0;
	m_scrolls = false;
	m_popup = UIRect();
}

// the bar: each menu's picture, selmenushader while its popup is open
void UIPulldownMenuContainer::Draw( float alpha )
{
	// a menu hidden or a button released elsewhere leaves no popup behind
	if ( m_open >= 0 && ( !m_menu || m_menu->Pressed() != this ) )
	{
		ClosePopup();
	}

	m_drawAlpha = alpha;
	float barHeight = BarHeight();
	float atX = 0.0f;
	for ( size_t i = 0; i < m_pulldowns.size(); i++ )
	{
		const Pulldown &pulldown = m_pulldowns[i];
		bool open = (int)i == m_open;
		float w, h;
		ItemSize( pulldown, &w, &h );
		UIRect rect = { m_rect.x + atX, m_rect.y, w, h };

		if ( open )
		{
			if ( pulldown.selShader )
			{
				UI_DrawPic( rect, pulldown.selShader, false, alpha );
			}
			else
			{
				UIRect box = { rect.x, rect.y, w, barHeight };
				UI_FillRect( box, m_barHighlightBg, alpha );
			}
		}
		if ( pulldown.shader )
		{
			if ( !open )
			{
				UI_DrawPic( rect, pulldown.shader, false, alpha );
			}
		}
		else
		{
			UI_DrawString( BarFont(), pulldown.title.c_str(), rect.x + 4.0f, rect.y + 2.0f, 1.0f, 0.0f, 0.0f, 0.0f,
			               open ? m_barHighlightFg : m_fgColor, alpha );
		}
		atX += w;
	}
}

// the open popup, over the menu's other widgets
void UIPulldownMenuContainer::DrawOverlay( void )
{
	if ( m_open < 0 || m_popup.w <= 0.0f || m_drawAlpha <= 0.0f )
	{
		return;
	}

	AutoScroll();

	const Pulldown &pulldown = m_pulldowns[m_open];
	float alpha = m_drawAlpha;
	float fontHeight = UI_FontHeight( PopupFont() );

	// the popup's border is drawn in shades of its background: black on black
	UI_FillRect( m_popup, pulldown.bg, pulldown.bg.a * alpha );

	float top = ListTop();
	int end = VisibleEnd();
	for ( int i = m_scroll; i < end; i++ )
	{
		const Entry &entry = pulldown.entries[i];
		if ( entry.type == ENTRY_SEPARATOR )
		{
			UIRect line = { m_popup.x + 8.0f, m_popup.y + top + 4.0f, m_popup.w - 16.0f, 1.0f };
			UI_FillRect( line, pulldown.fg, alpha );
		}
		else
		{
			const UIColor *color = &pulldown.fg;
			if ( i == m_selectedEntry )
			{
				UIRect bar = { m_popup.x + 2.0f, m_popup.y + top, m_popup.w - 4.0f, fontHeight };
				UI_FillRect( bar, pulldown.highlightBg, alpha );
				color = &pulldown.highlightFg;
			}
			UI_DrawString( PopupFont(), entry.title.c_str(), m_popup.x + POPUP_TEXT_X, m_popup.y + top, 1.0f, 0.0f,
			               0.0f, 0.0f, *color, alpha );
		}
		top += EntryHeight( entry );
	}

	// the arrows of a scrolling popup, where there is more to see
	if ( m_scrolls )
	{
		if ( m_scroll > 0 )
		{
			UIRect zone = { m_popup.x, m_popup.y + POPUP_TOP, m_popup.w, SCROLL_ZONE };
			DrawArrow( zone, true, pulldown.fg, alpha );
		}
		if ( end < (int)pulldown.entries.size() )
		{
			UIRect zone = { m_popup.x, m_popup.y + ListBottom(), m_popup.w, SCROLL_ZONE };
			DrawArrow( zone, false, pulldown.fg, alpha );
		}
	}
}
