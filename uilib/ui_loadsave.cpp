/*
 * ui_loadsave.cpp -- FakkLoadGameClass, the controller of ui/loadsave.urc
 *
 * Alice's UIFAKKLoadGameClass (ref: 2346a78c) keeps a list of the
 * saves and shows them six to a page in widgets the menu file places:
 * LoadSaveShot1..6 (the thumbnails), LoadButton1..6 (lit for the selected
 * one), BigSaveShot, MapName, DateTime and PageNum. The menu's buttons send
 * it selecttab, nextpage, prevpage, loadgame, savegame and removegame.
 *
 * engine keeps a save in a folder, save/<name>/ (meta.txt: map, server
 * time, date, difficulty; level.sav; portals.dat; shot.tga), where the originals
 * have save/<name>.ssv, .sav, .spv and .tga. quicksave is not listed (Alice
 * skips it too).
 */
#include "ui_local.h"
#include "ui_widget.h"

#include <algorithm>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const int SAVES_PER_PAGE = 6;
static const char DEFAULT_SHOT[] = "ui/load/bigDefault.tga";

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

// every save folder with a meta.txt, oldest first (ref: 10ab8880)
void UILoadGame::Refresh( void )
{
	m_saves.clear();

	int count = 0;
	char **folders = uii.FS_ListFiles( "save", "/", &count );
	for ( int i = 0; i < count; i++ )
	{
		const char *name = folders[i];
		if ( !name[0] || !strcmp( name, "." ) || !strcmp( name, ".." ) || !_stricmp( name, "quicksave" ) )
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
