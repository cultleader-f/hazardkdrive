/*
 * ui_loadsave.cpp -- FakkLoadGameClass, ui/loadsave.urc's save list
 *
 * The two games' classes share the name and the commands loadgame, savegame
 * and removegame, and nothing else.
 *
 * Alice's UIFAKKLoadGameClass (ref: 2346a78c) keeps a list of the saves and
 * shows them six to a page in widgets the menu file places: LoadSaveShot1..6
 * (the thumbnails), LoadButton1..6 (lit for the selected one), BigSaveShot,
 * MapName, DateTime and PageNum. The menu's buttons send it selecttab,
 * nextpage, prevpage, loadgame, savegame and removegame. quicksave is not
 * listed (Alice skips it too).
 *
 * FAKK2's (ref: 7c3e91a2) is a UIListCtrl, the list itself: a header of the
 * columns Location, Elapsed Time and Date & Time, a row per save, and the
 * scrollbar (UIVertScroll). It reads the saves when the menu is shown, the
 * newest first and selected; the selected save's screenshot goes to the
 * menu's LoadSaveShot. A header click sorts by that column (Location A to Z,
 * the others the largest first), a drag at a column's right edge sizes it, a
 * double click loads. Every save is listed, quicksave too, as in FAKK2.
 *
 * engine keeps a save in a folder, save/<name>/ (meta.txt: map, server
 * time, date, difficulty, level name, the time of the save in seconds;
 * level.sav; portals.dat; shot.tga), where the originals have
 * save/<name>.ssv, .sav, .spv and .tga.
 */
#include "ui_local.h"
#include "ui_widget.h"
#include "../qcommon/keycodes.h"

#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const int SAVES_PER_PAGE = 6;
static const char DEFAULT_SHOT[] = "ui/load/bigDefault.tga";

// FAKK2's list
static const char  NO_SAVES_SHOT[] = "textures/menu/no_saved_games.tga";
static const int   DOUBLE_CLICK_TIME = 500;  // msec
static const float DOUBLE_CLICK_MOVE = 2.0f; // how far the cursor may move between the clicks
static const float SIZE_GRAB = 2.0f;         // a column's right edge, give or take
static const float MAX_COLUMN_WIDTH = 600.0f;
static const int   WHEEL_ROWS = 2;
static const UIColor COLOR_HEADER = { 0.3f, 0.3f, 0.3f, 1.0f };
static const UIColor COLOR_WHITE = { 1.0f, 1.0f, 1.0f, 1.0f };
static const UIColor COLOR_BLACK = { 0.0f, 0.0f, 0.0f, 1.0f };
static const UIColor COLOR_DELETE = { 0.6f, 0.05f, 0.05f, 1.0f }; // a row marked for deletion
static const int   DELETE_CONFIRM_TIME = 3000; // msec
static const UIColor COLOR_FOCUS = { 0.45f, 0.7f, 1.0f, 1.0f }; // the frame of the list while selected
static const float FOCUS_WIDTH = 2.0f;

// the lines of a meta.txt, without their line ends
static std::vector<std::string> UI_ReadLines( const std::string &path )
{
	std::vector<std::string> lines;
	void *buffer = nullptr;
	int length = uii.FS_ReadFile( path.c_str(), &buffer );

	if ( length <= 0 || !buffer )
	{
		return lines;
	}
	std::string text( (const char *)buffer, length );
	uii.FS_FreeFile( buffer );

	size_t start = 0;
	while ( start < text.size() )
	{
		size_t end = text.find( '\n', start );
		if ( end == std::string::npos )
		{
			end = text.size();
		}
		std::string line = text.substr( start, end - start );
		if ( !line.empty() && line.back() == '\r' )
		{
			line.pop_back();
		}
		lines.push_back( line );
		start = end + 1;
	}
	return lines;
}

// "YYYY-MM-DD HH:MM", meta.txt's date, in seconds; 0 if it is not one
static long long UI_DateSeconds( const std::string &date )
{
	int year, month, day, hour, minute;
	if ( sscanf( date.c_str(), "%d-%d-%d %d:%d", &year, &month, &day, &hour, &minute ) != 5 )
	{
		return 0;
	}
	struct tm t = {};
	t.tm_year = year - 1900;
	t.tm_mon = month - 1;
	t.tm_mday = day;
	t.tm_hour = hour;
	t.tm_min = minute;
	t.tm_isdst = -1;
	time_t seconds = mktime( &t );
	return seconds == (time_t)-1 ? 0 : (long long)seconds;
}

// every save folder with a meta.txt, oldest first (ref: 10ab8880)
void UILoadGame::Refresh( bool quicksave )
{
	m_saves.clear();

	int count = 0;
	char **folders = uii.FS_ListFiles( "save", "/", &count );
	for ( int i = 0; i < count; i++ )
	{
		const char *name = folders[i];
		if ( !name[0] || !strcmp( name, "." ) || !strcmp( name, ".." ) || ( !quicksave && !_stricmp( name, "quicksave" ) ) )
		{
			continue;
		}

		std::string folder = std::string( "save/" ) + name;
		std::vector<std::string> lines = UI_ReadLines( folder + "/meta.txt" );
		if ( lines.empty() || lines[0].empty() )
		{
			continue;
		}

		Save save;
		save.name = name;
		save.map = lines[0];
		save.date = lines.size() > 2 ? lines[2] : "";
		save.elapsed = lines.size() > 1 ? atoi( lines[1].c_str() ) / 1000 : 0;
		save.level = lines.size() > 4 && !lines[4].empty() ? lines[4] : save.map;
		save.time = lines.size() > 5 ? strtoll( lines[5].c_str(), nullptr, 10 ) : UI_DateSeconds( save.date );
		if ( uii.FS_ReadFile( ( folder + "/shot.tga" ).c_str(), nullptr ) > 0 )
		{
			save.shot = folder + "/shot.tga";
		}
		m_saves.push_back( save );
	}
	if ( folders )
	{
		uii.FS_FreeFileList( folders );
	}

	// "YYYY-MM-DD HH:MM" sorts by time; saves from before the date line first
	std::stable_sort( m_saves.begin(), m_saves.end(), []( const Save &a, const Save &b ) {
		if ( a.date != b.date )
		{
			return a.date < b.date;
		}
		return _stricmp( a.name.c_str(), b.name.c_str() ) < 0;
	} );
}

// the newest save, on the last page (ref: a66dee75)
void UILoadGame::SelectNewest( void )
{
	int count = (int)m_saves.size();

	if ( count > 0 )
	{
		m_page = ( count - 1 ) / SAVES_PER_PAGE;
		m_tab = ( count - 1 ) % SAVES_PER_PAGE;
	}
	else
	{
		m_page = 0;
		m_tab = 0;
	}
}

int UILoadGame::Selected( void ) const
{
	int index = m_page * SAVES_PER_PAGE + m_tab;
	return index >= 0 && index < (int)m_saves.size() ? index : -1;
}

void UILoadGame::SetWidget( const char *name, const char *keyword, const UIArgs &args )
{
	if ( m_menu )
	{
		if ( UIWidget *widget = m_menu->FindWidget( name ) )
		{
			widget->Command( keyword, args );
		}
	}
}

// fills the menu's widgets (ref: b5df32a8)
void UILoadGame::Update( void )
{
	if ( !m_menu )
	{
		return;
	}

	char text[64];
	snprintf( text, sizeof( text ), "%i", m_page + 1 );
	SetWidget( "PageNum", "title", { text } );

	for ( int i = 0; i < SAVES_PER_PAGE; i++ )
	{
		int index = m_page * SAVES_PER_PAGE + i;
		bool exists = index < (int)m_saves.size();
		std::string shot = exists && !m_saves[index].shot.empty() ? m_saves[index].shot : DEFAULT_SHOT;

		snprintf( text, sizeof( text ), "LoadSaveShot%d", i + 1 );
		if ( UIWidget *widget = m_menu->FindWidget( text ) )
		{
			widget->SetStaticImage( shot );
		}

		snprintf( text, sizeof( text ), "LoadButton%d", i + 1 );
		SetWidget( text, "shader", { i == m_tab ? "ui/load/pushbtn_med_lit" : "ui/load/pushbtn_med" } );
	}

	int selected = Selected();
	const Save *save = selected >= 0 ? &m_saves[selected] : nullptr;

	if ( UIWidget *widget = m_menu->FindWidget( "BigSaveShot" ) )
	{
		widget->SetStaticImage( save && !save->shot.empty() ? save->shot : DEFAULT_SHOT );
	}
	SetWidget( "MapName", "title", { save ? save->map : "" } );
	SetWidget( "DateTime", "title", { save ? save->date : "" } );
}

bool UILoadGame::Command( const std::string &keyword, const UIArgs &args )
{
	const char *k = keyword.c_str();

	if ( IsList() )
	{
		return ListCommand( keyword, args );
	}

	if ( !_stricmp( k, "resetpage" ) )
	{
		Refresh();
		SelectNewest();
		Update();
	}
	else if ( !_stricmp( k, "CheckErrorState" ) )
	{
		// the disk-full notice; Q3's save has no such check (ref: 21d9989e)
		SetWidget( "MsgBackground", "disable", {} );
		SetWidget( "DiskFull", "disable", {} );
	}
	else if ( !_stricmp( k, "nextpage" ) )
	{
		if ( ( m_page + 1 ) * SAVES_PER_PAGE < (int)m_saves.size() )
		{
			m_page++;
			Update();
		}
	}
	else if ( !_stricmp( k, "prevpage" ) )
	{
		if ( m_page > 0 )
		{
			m_page--;
			Update();
		}
	}
	else if ( !_stricmp( k, "selecttab" ) )
	{
		int tab = args.empty() ? 1 : atoi( args[0].c_str() );
		m_tab = tab >= 1 && tab <= SAVES_PER_PAGE ? tab - 1 : 0;
		Update();
	}
	else if ( !_stricmp( k, "refreshtab" ) )
	{
		Update();
	}
	else if ( !_stricmp( k, "loadgame" ) )
	{
		// as in Alice (ref: fbd7e90e)
		int selected = Selected();
		if ( selected >= 0 )
		{
			std::string command = "loadgame " + m_saves[selected].name + "\n";
			UI_ClearMenus();
			UI_Execute( command );
		}
	}
	else if ( !_stricmp( k, "savegame" ) )
	{
		// a new save, then back to the game with the menus closed (ref: bcc37414)
		if ( uii.Client_IsActive() )
		{
			UI_ClearMenus();
			UI_Execute( "savegame\n" );
		}
	}
	else if ( !_stricmp( k, "removegame" ) )
	{
		// the list is read again once deletegame has run (ref: 48236214)
		int selected = Selected();
		if ( selected >= 0 )
		{
			UI_Execute( "deletegame " + m_saves[selected].name + "\nwidgetcommand " + Name() + " reload\n" );
		}
	}
	else if ( !_stricmp( k, "reload" ) )
	{
		// uilib's own: after deletegame, the same place in the shorter list
		Refresh();
		int count = (int)m_saves.size();
		if ( m_page * SAVES_PER_PAGE >= count && m_page > 0 )
		{
			m_page = ( count - 1 ) / SAVES_PER_PAGE;
		}
		Update();
	}
	else
	{
		return UIWidget::Command( keyword, args );
	}
	return true;
}

/*
==============================================================================
FAKK2's list (ref: 7c3e91a2)
==============================================================================
*/

bool UILoadGame::IsList( void ) const
{
	return ui.game == GAME_FAKK;
}

bool UILoadGame::ListCommand( const std::string &keyword, const UIArgs &args )
{
	const char *k = keyword.c_str();
	const Save *save = m_current > 0 && m_current <= (int)m_saves.size() ? &m_saves[m_current - 1] : nullptr;

	if ( !_stricmp( k, "loadgame" ) )
	{
		// FAKK2 leaves the menus to the load; Q3 closes them as Alice does
		if ( save )
		{
			std::string command = "loadgame " + save->name + "\n";
			UI_ClearMenus();
			UI_Execute( command );
		}
	}
	else if ( !_stricmp( k, "savegame" ) )
	{
		// a new save, and the list read again with it; the menu stays
		if ( uii.Client_IsActive() )
		{
			UI_Execute( "savegame\nwidgetcommand " + Name() + " reload\n" );
		}
	}
	else if ( !_stricmp( k, "removegame" ) )
	{
		RemoveGame( false ); // the Delete button
	}
	else if ( !_stricmp( k, "reload" ) )
	{
		RefreshList(); // uilib's own, once savegame or deletegame has run
	}
	else
	{
		return UIWidget::Command( keyword, args );
	}
	return true;
}

/*
   FAKK2 deleted the save at once. we ask first: the Delete button, the
   Delete or Backspace key or the gamepad's X on the list marks the selected
   row red with a prompt, and the same again on it within three seconds
   removes the save. Another row, another key on the list or the time running
   out takes the mark away. The prompt names the button for the input used.
*/
bool UILoadGame::DeleteMarked( void ) const
{
	return m_deleteRow > 0 && m_deleteRow == m_current && ui.realtime - m_deleteTime < DELETE_CONFIRM_TIME;
}

void UILoadGame::RemoveGame( bool fromKey )
{
	const Save *save = m_current > 0 && m_current <= (int)m_saves.size() ? &m_saves[m_current - 1] : nullptr;

	if ( !save )
	{
		return;
	}
	if ( DeleteMarked() )
	{
		m_deleteRow = 0;
		UI_Execute( "deletegame " + save->name + "\nwidgetcommand " + Name() + " reload\n" );
		return;
	}

	const char *button = UI_PadInput() ? ( fromKey ? "X" : "A" ) : "Delete";
	m_deleteRow = m_current;
	m_deleteTime = ui.realtime;
	m_deletePrompt = std::string( "Delete this save? Press " ) + button + " again";
}

bool UILoadGame::IsInteractive( void ) const
{
	return IsList() ? !m_noInput : UIWidget::IsInteractive();
}

void UILoadGame::OnMenuShown( int now )
{
	UIWidget::OnMenuShown( now );
	if ( IsList() )
	{
		RefreshList();
	}
}

void UILoadGame::InitColumns( void )
{
	if ( !m_columns.empty() )
	{
		return;
	}
	float width = m_rect.w;
	m_columns.push_back( { "Location", 0.4f * width, false, false } );
	m_columns.push_back( { "Elapsed Time", 0.2f * width, true, true } );
	m_columns.push_back( { "Date & Time", 0.4f * width, true, true } );
}

fontheader_t *UILoadGame::ListFont( void ) const
{
	return m_font ? m_font : UI_DefaultFont();
}

float UILoadGame::RowHeight( void ) const
{
	float height = UI_FontHeight( ListFont() ) * m_fontScale;
	return height > 0.0f ? height : 12.0f;
}

float UILoadGame::HeaderHeight( void ) const
{
	return RowHeight() + 4.0f;
}

void UILoadGame::PlaceScroll( void )
{
	int page = (int)( ( m_rect.h - HeaderHeight() ) / RowHeight() );
	m_scroll.Place( { m_rect.x + m_rect.w - UIVertScroll::WIDTH, m_rect.y, UIVertScroll::WIDTH, m_rect.h },
	                (int)m_saves.size(), page );
}

void UILoadGame::RefreshList( void )
{
	InitColumns();
	Refresh( true );
	m_current = 0;
	m_deleteRow = 0;
	m_scroll.ScrollTo( 0 );
	SortList( 2 ); // the newest first, as FAKK2 shows the list
	SelectRow( 1 );
}

void UILoadGame::SortList( int column )
{
	if ( column < 0 || column >= (int)m_columns.size() )
	{
		return;
	}
	m_sortColumn = column;

	std::string selected = m_current > 0 && m_current <= (int)m_saves.size() ? m_saves[m_current - 1].name : "";
	const Column &c = m_columns[column];
	auto value = [column]( const Save &save ) { return column == 1 ? (long long)save.elapsed : save.time; };

	std::stable_sort( m_saves.begin(), m_saves.end(), [&]( const Save &a, const Save &b ) {
		int order;
		if ( c.numeric )
		{
			long long va = value( a ), vb = value( b );
			order = va < vb ? -1 : va > vb ? 1 : 0;
		}
		else
		{
			order = _stricmp( a.level.c_str(), b.level.c_str() );
		}
		return c.reverse ? order > 0 : order < 0;
	} );

	// the same save stays selected
	for ( int i = 0; i < (int)m_saves.size(); i++ )
	{
		if ( m_saves[i].name == selected )
		{
			m_current = i + 1;
			ShowRow( m_current );
		}
	}
}

void UILoadGame::SelectRow( int row )
{
	int count = (int)m_saves.size();
	if ( count == 0 )
	{
		m_current = 0;
	}
	else
	{
		m_current = row < 1 ? 1 : row > count ? count : row;
		ShowRow( m_current );
	}
	if ( m_current != m_deleteRow )
	{
		m_deleteRow = 0;
	}
	UpdateShot();
}

void UILoadGame::ShowRow( int row )
{
	PlaceScroll();
	int index = row - 1;
	int top = m_scroll.Top();
	int page = m_scroll.PageItems();
	if ( index < top )
	{
		m_scroll.ScrollTo( index );
	}
	else if ( index >= top + page )
	{
		m_scroll.ScrollTo( index - page + 1 );
	}
}

void UILoadGame::UpdateShot( void )
{
	if ( !m_menu )
	{
		return;
	}
	if ( UIWidget *widget = m_menu->FindWidget( "LoadSaveShot" ) )
	{
		const Save *save = m_current > 0 && m_current <= (int)m_saves.size() ? &m_saves[m_current - 1] : nullptr;
		widget->SetStaticImage( save && !save->shot.empty() ? save->shot : NO_SAVES_SHOT );
	}
}

std::string UILoadGame::CellText( const Save &save, int column ) const
{
	char text[64];

	switch ( column )
	{
	case 0:
		return save.level;
	case 1:
		snprintf( text, sizeof( text ), "%d:%02d:%02d", save.elapsed / 3600, save.elapsed / 60 % 60, save.elapsed % 60 );
		return text;
	case 2:
	{
		// ctime's form, as FAKK2 shows it, without the line end
		struct tm t;
		time_t seconds = (time_t)save.time;
#ifdef _WIN32
		if ( save.time <= 0 || localtime_s( &t, &seconds ) != 0 || asctime_s( text, sizeof( text ), &t ) != 0 )
#else
		if ( save.time <= 0 || !localtime_r( &seconds, &t ) || !asctime_r( &t, text ) )
#endif
		{
			return "";
		}
		std::string date = text;
		while ( !date.empty() && ( date.back() == '\n' || date.back() == '\r' ) )
		{
			date.pop_back();
		}
		return date;
	}
	default:
		return "";
	}
}

void UILoadGame::MousePressed( float x, float y )
{
	if ( !IsList() )
	{
		UIWidget::MousePressed( x, y );
		return;
	}

	InitColumns();
	PlaceScroll();
	if ( x >= m_scroll.Rect().x )
	{
		m_scroll.MousePressed( x, y );
		return;
	}

	float header = HeaderHeight();
	if ( y < m_rect.y + header )
	{
		// a column's right edge sizes it, the rest of the title sorts by it
		float left = m_rect.x;
		for ( int i = 0; i < (int)m_columns.size(); i++ )
		{
			float right = left + m_columns[i].width;
			if ( fabsf( x - right ) <= SIZE_GRAB )
			{
				m_sizeColumn = i;
				m_sizeLeft = left;
				return;
			}
			left = right;
		}
		left = m_rect.x;
		for ( int i = 0; i < (int)m_columns.size(); i++ )
		{
			float right = left + m_columns[i].width;
			if ( x >= left && x < right )
			{
				SortList( i );
				return;
			}
			left = right;
		}
		return;
	}

	int count = (int)m_saves.size();
	if ( count == 0 )
	{
		return;
	}
	int row = m_scroll.Top() + 1 + (int)( ( y - m_rect.y - header ) / RowHeight() );
	if ( row > count )
	{
		row = count;
	}

	bool doubleClick = row == m_clickRow && ui.realtime - m_clickTime <= DOUBLE_CLICK_TIME
	                   && fabsf( x - m_clickX ) <= DOUBLE_CLICK_MOVE && fabsf( y - m_clickY ) <= DOUBLE_CLICK_MOVE;
	SelectRow( row );
	if ( doubleClick )
	{
		// after the press is done with: the load closes the menus
		m_clickRow = 0;
		UI_Execute( "widgetcommand " + Name() + " loadgame\n" );
		return;
	}
	m_clickTime = ui.realtime;
	m_clickRow = row;
	m_clickX = x;
	m_clickY = y;
}

void UILoadGame::MouseDragged( float x, float y )
{
	if ( m_sizeColumn >= 0 && m_sizeColumn < (int)m_columns.size() )
	{
		float width = x - m_sizeLeft;
		m_columns[m_sizeColumn].width = width < 0.0f ? 0.0f : width > MAX_COLUMN_WIDTH ? MAX_COLUMN_WIDTH : width;
		return;
	}
	m_scroll.MouseDragged( x, y );
}

void UILoadGame::MouseReleased( float x, float y, bool inside )
{
	if ( !IsList() )
	{
		UIWidget::MouseReleased( x, y, inside );
		return;
	}
	m_sizeColumn = -1;
	m_scroll.MouseReleased(); // no stuffcommand: the list is not a button
}

bool UILoadGame::KeyEvent( int key )
{
	if ( !IsList() )
	{
		return UIWidget::KeyEvent( key );
	}

	if ( key == K_DEL || key == K_KP_DEL || key == K_BACKSPACE ) // the gamepad's X is Backspace
	{
		RemoveGame( true );
		return true;
	}
	m_deleteRow = 0;

	PlaceScroll();
	int top = m_scroll.Top();
	int page = m_scroll.PageItems();
	int row = m_current;

	// up and down move in the list, left and right (not used here) move the
	// menu's selection to the buttons, Enter (the gamepad's A) loads the save
	switch ( key )
	{
	case K_UPARROW:
	case K_KP_UPARROW:
		row--;
		break;
	case K_DOWNARROW:
	case K_KP_DOWNARROW:
		row++;
		break;
	case K_ENTER:
	case K_KP_ENTER:
		// as a double click: the load closes the menus
		if ( m_current > 0 && m_current <= (int)m_saves.size() )
		{
			UI_Execute( "widgetcommand " + Name() + " loadgame\n" );
		}
		return true;
	case K_PGDN:
	case K_KP_PGDN:
		// to the last row in view, then a page on
		row = row != top + page ? top + page : row + page;
		break;
	case K_PGUP:
	case K_KP_PGUP:
		row = row != top + 1 ? top + 1 : row - page;
		break;
	case K_HOME:
	case K_KP_HOME:
		row = 1;
		break;
	case K_END:
	case K_KP_END:
		row = (int)m_saves.size();
		break;
	case K_MWHEELUP:
		m_scroll.ScrollTo( top - WHEEL_ROWS );
		return true;
	case K_MWHEELDOWN:
		m_scroll.ScrollTo( top + WHEEL_ROWS );
		return true;
	default:
		return false;
	}
	if ( !m_saves.empty() )
	{
		SelectRow( row );
	}
	return true;
}

void UILoadGame::Draw( float alpha )
{
	if ( !IsList() )
	{
		UIWidget::Draw( alpha );
		return;
	}

	InitColumns();
	PlaceScroll();

	fontheader_t *font = ListFont();
	float rowHeight = RowHeight();
	float header = HeaderHeight();
	float right = m_rect.x + m_rect.w - UIVertScroll::WIDTH; // the columns end under the scrollbar
	UIRect list = { m_rect.x, m_rect.y, right - m_rect.x, m_rect.h };

	// a cell's text, clipped to the cell
	auto cellText = [&]( const char *text, float left, float width, float y, float height, float textX, float textY,
	                     const UIColor &color, float textAlpha ) {
		float w = left + width < right ? width : right - left;
		if ( w <= 0.0f || !text[0] )
		{
			return;
		}
		UI_ClipToRect( { left, y, w, height } );
		UI_DrawString( font, text, textX, textY, m_fontScale, 0.0f, 0.0f, 0.0f, color, textAlpha );
		UI_ClipToRect( list );
	};

	UI_ClipToRect( list );

	// the header: a grey box with a white border per column, and one to the end
	auto headerBox = [&]( float left, float width ) {
		UI_FillRect( { left, m_rect.y, width, header }, COLOR_WHITE, alpha );
		UI_FillRect( { left + 1.0f, m_rect.y + 1.0f, width - 2.0f, header - 2.0f }, COLOR_HEADER, alpha );
	};
	float left = m_rect.x;
	for ( const Column &c : m_columns )
	{
		headerBox( left, c.width );
		cellText( c.title, left, c.width, m_rect.y, header, left + 2.0f, m_rect.y + 2.0f, COLOR_WHITE, alpha );
		left += c.width;
	}
	if ( left < right )
	{
		headerBox( left, right - left );
	}

	// the rows; the selected one black on white, one marked for deletion
	// white on red with the prompt across it
	float y = m_rect.y + header;
	bool marked = DeleteMarked();
	for ( int i = m_scroll.Top(); i < (int)m_saves.size() && y < m_rect.y + m_rect.h; i++, y += rowHeight )
	{
		bool selected = i + 1 == m_current;
		if ( selected && marked )
		{
			UI_FillRect( { m_rect.x, y, right - m_rect.x, rowHeight }, COLOR_DELETE, alpha );
			cellText( m_deletePrompt.c_str(), m_rect.x, right - m_rect.x, y, rowHeight, m_rect.x + 2.0f, y,
			          COLOR_WHITE, alpha );
			continue;
		}
		const UIColor &bg = selected ? COLOR_WHITE : m_bgColor;
		const UIColor &fg = selected ? COLOR_BLACK : m_fgColor;
		float bgAlpha = bg.a * alpha;
		float fgAlpha = fg.a * alpha;

		left = m_rect.x;
		for ( int column = 0; column < (int)m_columns.size(); column++ )
		{
			float width = m_columns[column].width;
			UI_FillRect( { left, y, width, rowHeight }, bg, bgAlpha );
			std::string text = CellText( m_saves[i], column );
			cellText( text.c_str(), left, width, y, rowHeight, left, y, fg, fgAlpha );
			left += width;
		}
		if ( left < right )
		{
			UI_FillRect( { left, y, right - left, rowHeight }, bg, bgAlpha );
		}
	}
	UI_ClipToVirtualScreen( true );

	m_scroll.Draw( m_bgColor, m_fgColor, alpha );

	// the list has no hovershader: while the menu's selection is on it (the
	// mouse over it, or the keys and the gamepad stepped to it) a frame around
	// it shows that up and down move in it
	if ( m_hovered )
	{
		const float w = FOCUS_WIDTH;
		UI_FillRect( { m_rect.x - w, m_rect.y - w, m_rect.w + 2.0f * w, w }, COLOR_FOCUS, alpha );
		UI_FillRect( { m_rect.x - w, m_rect.y + m_rect.h, m_rect.w + 2.0f * w, w }, COLOR_FOCUS, alpha );
		UI_FillRect( { m_rect.x - w, m_rect.y, w, m_rect.h }, COLOR_FOCUS, alpha );
		UI_FillRect( { m_rect.x + m_rect.w, m_rect.y, w, m_rect.h }, COLOR_FOCUS, alpha );
	}
}
