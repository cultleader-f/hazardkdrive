/*
 * ui_bindlist.cpp -- FakkBindList, the key bindings list of the controls menu
 *
 * Alice's UIFakkBindList reads its rows from the script its "filename"
 * keyword names (bind_pc.scr, keybind_pc_<language>.scr): sizes
 * (bind_commandwidth, bind_commandheight, bind_fillwidth,
 * bind_primarykeywidth), colors for the inactive, highlighted and active
 * rows, sounds, and one "binditem <name> <command> ..." per row (the extra
 * arguments pick Alice's animation in the 3D view, phase 5).
 *
 * FAKK2's bind.scr also names a title row ("header <column> <title>
 * [shader]"), a shader for the fill column and an alternate key column;
 * that column is shown when it fits in the rect (FAKK2's 320 wide list; not
 * Alice's, whose width holds only the primary key). The rows' background
 * then spans the rect. FAKK2 draws the rows' names and keys as pictures (textures/bind/);
 * here they are text.
 *
 * A row shows its name and the keys bound to its command. A click or Enter
 * makes the row wait for a key (UIWindowManager::BindKeyToCommand): the key
 * is bound to the command, Escape cancels, Backspace or Delete clears the
 * row's keys. The list scrolls with the wheel, the arrows and Page Up/Down.
 *
 * With the alternate column (FAKK2) each row keeps a primary and an
 * alternate key, and either cell can be chosen: the mouse over it, or left
 * and right (past the edge they go on to the menu's other widgets). The key
 * pressed then goes into that column only, replacing its old key; a key the
 * row has as its alternate, bound as primary, moves there; bound as
 * alternate when it is the primary it stays (UIWindowManager::
 * BindKeyToCommand, ref: 86f51bb2). Backspace or Delete clears the chosen
 * cell. Keys bound elsewhere (the console) fill the free slots in key order.
 */
#include "ui_local.h"
#include "ui_widget.h"
#include "ui_script.h"
#include "../qcommon/keycodes.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static const int MAX_BIND_KEYS = 256;
static const float SCROLLBAR_STRIP = 4.0f; // the scrollbar at the list's right edge, 3 in from it

static float ArgNum( const std::vector<std::string> &args, size_t i, float defaultValue )
{
	return i < args.size() ? (float)atof( args[i].c_str() ) : defaultValue;
}

static UIColor ArgRGBA( const std::vector<std::string> &args )
{
	UIColor color;
	color.r = ArgNum( args, 0, 0.0f );
	color.g = ArgNum( args, 1, 0.0f );
	color.b = ArgNum( args, 2, 0.0f );
	color.a = ArgNum( args, 3, 1.0f );
	return color;
}

bool UIBindList::Command( const std::string &keyword, const UIArgs &args )
{
	if ( !_stricmp( keyword.c_str(), "filename" ) )
	{
		LoadFile( args.empty() ? "" : args[0] );
		return true;
	}
	return UIWidget::Command( keyword, args );
}

void UIBindList::LoadFile( const std::string &filename )
{
	UIScript script;

	m_items.clear();
	m_headers.clear();
	if ( filename.empty() || ( !script.Load( filename.c_str() ) && !script.Load( ( "ui/" + filename ).c_str() ) ) )
	{
		UI_Warning( "FakkBindList: couldn't load %s\n", filename.c_str() );
		return;
	}

	std::string keyword;
	std::vector<std::string> args;
	while ( script.GetToken( true, keyword ) )
	{
		args.clear();
		script.GetLineArgs( args );
		const char *k = keyword.c_str();

		if ( !_stricmp( k, "binditem" ) && args.size() >= 2 )
		{
			Item item;
			item.name = args[0];
			item.command = args[1];
			item.anim = args.size() > 2 ? args[2] : "";
			item.loop = args.size() > 3 && !_stricmp( args[3].c_str(), "true" );
			item.rotation = ArgNum( args, 4, 0.0f );
			m_items.push_back( item );
		}
		else if ( !_stricmp( k, "bind_commandwidth" ) )        m_commandWidth = ArgNum( args, 0, m_commandWidth );
		else if ( !_stricmp( k, "bind_commandheight" ) )       m_rowHeight = ArgNum( args, 0, m_rowHeight );
		else if ( !_stricmp( k, "bind_fillwidth" ) )
		{
			m_fillWidth = ArgNum( args, 0, m_fillWidth );
			m_fillShader = args.size() > 1 ? UI_RegisterShader( args[1] ) : 0;
		}
		else if ( !_stricmp( k, "bind_primarykeywidth" ) )     m_keyWidth = ArgNum( args, 0, m_keyWidth );
		else if ( !_stricmp( k, "bind_alternatekeywidth" ) )   m_altKeyWidth = ArgNum( args, 0, m_altKeyWidth );
		else if ( !_stricmp( k, "header" ) && args.size() >= 2 )
		{
			int column = atoi( args[0].c_str() );
			if ( column >= 1 && column <= 3 )
			{
				if ( (int)m_headers.size() < column )
				{
					m_headers.resize( column );
				}
				m_headers[column - 1].title = args[1];
				m_headers[column - 1].shader = args.size() > 2 ? UI_RegisterShader( args[2] ) : 0;
			}
		}
		else if ( !_stricmp( k, "titleforegroundcolor" ) )     m_titleFg = ArgRGBA( args );
		else if ( !_stricmp( k, "titlebackgroundcolor" ) )     m_titleBg = ArgRGBA( args );
		else if ( !_stricmp( k, "inactiveforegroundcolor" ) )  m_inactiveFg = ArgRGBA( args );
		else if ( !_stricmp( k, "inactivebackgroundcolor" ) )  m_inactiveBg = ArgRGBA( args );
		else if ( !_stricmp( k, "highlightforegroundcolor" ) ) m_highlightFg = ArgRGBA( args );
		else if ( !_stricmp( k, "highlightbackgroundcolor" ) ) m_highlightBg = ArgRGBA( args );
		else if ( !_stricmp( k, "activeforegroundcolor" ) )    m_activeFg = ArgRGBA( args );
		else if ( !_stricmp( k, "activebackgroundcolor" ) )    m_activeBg = ArgRGBA( args );
		else if ( !_stricmp( k, "activebordercolor" ) )        m_activeBorder = ArgRGBA( args );
		else if ( !_stricmp( k, "changesound" ) )              m_changeSound = args.empty() ? "" : args[0];
		else if ( !_stricmp( k, "activesound" ) )              m_activeSound = args.empty() ? "" : args[0];
		else if ( !_stricmp( k, "entersound" ) )               m_enterSound = args.empty() ? "" : args[0];
		// bind_width/height (the rect gives them), the heights of the key
		// columns, align and the select colors are not used
	}
	m_highlight = m_items.empty() ? -1 : 0;
	m_top = 0;
}

float UIBindList::HeaderHeight( void ) const
{
	return m_headers.empty() ? 0.0f : m_rowHeight;
}

bool UIBindList::AlternateShown( void ) const
{
	return m_altKeyWidth > 0.0f && m_commandWidth + m_fillWidth + m_keyWidth + m_altKeyWidth <= m_rect.w;
}

int UIBindList::VisibleRows( void ) const
{
	int rows = m_rowHeight > 0.0f ? (int)( ( m_rect.h - HeaderHeight() ) / m_rowHeight ) : 0;
	return rows > 0 ? rows : 1;
}

int UIBindList::RowAt( float x, float y ) const
{
	if ( !m_rect.Contains( x, y ) )
	{
		return -1;
	}
	float top = m_rect.y + HeaderHeight();
	if ( y < top )
	{
		return -1;
	}
	int row = m_top + (int)( ( y - top ) / m_rowHeight );
	return row < (int)m_items.size() && row - m_top < VisibleRows() ? row : -1;
}

void UIBindList::Scroll( int rows )
{
	int maxTop = (int)m_items.size() - VisibleRows();
	m_top += rows;
	if ( m_top > maxTop )
	{
		m_top = maxTop;
	}
	if ( m_top < 0 )
	{
		m_top = 0;
	}
}

void UIBindList::SetHighlight( int row )
{
	bool changed = row != m_highlight;
	m_highlight = row;
	if ( !changed || row < 0 || row >= (int)m_items.size() || m_items[row].anim.empty() )
	{
		return;
	}
	UIAlice3D *alice = dynamic_cast<UIAlice3D *>( UI_FindWidget( "alice3d" ) );
	if ( alice )
	{
		const Item &item = m_items[row];
		alice->SetAnim( item.anim, item.loop, item.rotation );
	}
}

void UIBindList::MoveHighlight( int direction )
{
	int count = (int)m_items.size();
	if ( !count )
	{
		return;
	}
	int row = m_highlight < 0 ? 0 : m_highlight + direction;
	row = row < 0 ? 0 : row >= count ? count - 1 : row;
	if ( row != m_highlight )
	{
		SetHighlight( row );
		PlaySound( m_changeSound );
	}
	if ( m_highlight < m_top )
	{
		m_top = m_highlight;
	}
	else if ( m_highlight >= m_top + VisibleRows() )
	{
		m_top = m_highlight - VisibleRows() + 1;
	}
}

void UIBindList::PlaySound( const std::string &name )
{
	if ( !name.empty() )
	{
		UI_PlaySound( name );
	}
}

// the first two keys bound to the command, -1 for none
void UIBindList::KeysFor( const std::string &command, int keys[2] ) const
{
	keys[0] = keys[1] = -1;
	for ( int key = 0, found = 0; key < MAX_BIND_KEYS && found < 2; key++ )
	{
		const char *binding = uii.Key_GetBinding( key );
		if ( binding && !_stricmp( binding, command.c_str() ) )
		{
			keys[found++] = key;
		}
	}
}

void UIBindList::SyncKeys( Item &item ) const
{
	// a slot whose key no longer runs the command empties
	for ( int &key : item.keys )
	{
		const char *binding = key >= 0 ? uii.Key_GetBinding( key ) : nullptr;
		if ( key >= 0 && ( !binding || _stricmp( binding, item.command.c_str() ) ) )
		{
			key = -1;
		}
	}
	// the command's other keys, in key order, into the empty slots
	for ( int key = 0; key < MAX_BIND_KEYS && ( item.keys[0] < 0 || item.keys[1] < 0 ); key++ )
	{
		if ( key == item.keys[0] || key == item.keys[1] )
		{
			continue;
		}
		const char *binding = uii.Key_GetBinding( key );
		if ( binding && !_stricmp( binding, item.command.c_str() ) )
		{
			item.keys[item.keys[0] < 0 ? 0 : 1] = key;
		}
	}
}

void UIBindList::KeyColumns( float *keyX, float *keyW, float *altX, float *altW ) const
{
	*keyW = m_keyWidth;
	*altW = m_altKeyWidth;
	if ( AlternateShown() )
	{
		// FAKK2's bind.scr gives its columns 272 of the list's 320, and names
		// like MWHEELDOWN or PAD_RIGHT are wider than its 64 key columns: the
		// two key columns share the rest, short of the scrollbar's strip
		float spare = m_rect.w - SCROLLBAR_STRIP - ( m_commandWidth + m_fillWidth + m_keyWidth + m_altKeyWidth );
		if ( spare > 0.0f )
		{
			*keyW += 0.5f * spare;
			*altW += 0.5f * spare;
		}
	}
	*keyX = m_rect.x + m_commandWidth + m_fillWidth;
	*altX = *keyX + *keyW;
}

int UIBindList::ColumnAt( float x ) const
{
	float keyX, keyW, altX, altW;
	KeyColumns( &keyX, &keyW, &altX, &altW );
	return AlternateShown() && x >= altX ? 1 : 0;
}

// FAKK2's UIWindowManager::BindKeyToCommand (ref: 86f51bb2) for the waiting
// cell: the key goes into the chosen column only
void UIBindList::BindColumn( int key )
{
	Item &item = m_items[m_highlight];
	int column = m_column ? 1 : 0;
	int other = 1 - column;

	SyncKeys( item );
	if ( key == K_BACKSPACE || key == K_DEL )
	{
		if ( item.keys[column] >= 0 )
		{
			uii.Key_SetBinding( item.keys[column], "" );
			item.keys[column] = -1;
		}
		PlaySound( m_enterSound );
		return;
	}
	if ( item.keys[column] == key )
	{
		return;
	}
	if ( item.keys[other] == key )
	{
		// the alternate key bound as primary moves there; the primary bound
		// as alternate stays the primary
		if ( column == 0 )
		{
			if ( item.keys[0] >= 0 )
			{
				uii.Key_SetBinding( item.keys[0], "" );
			}
			item.keys[0] = key;
			item.keys[1] = -1;
		}
		PlaySound( m_enterSound );
		return;
	}
	if ( item.keys[column] >= 0 )
	{
		uii.Key_SetBinding( item.keys[column], "" );
	}
	item.keys[column] = key;
	uii.Key_SetBinding( key, item.command.c_str() );
	PlaySound( m_enterSound );
}

// a key for the waiting row: Escape cancels, Backspace and Delete clear,
// anything else is bound. A command keeps at most two keys, as in Q3's
// controls menu: a third one replaces both
void UIBindList::Bind( int key )
{
	m_waiting = false;
	if ( key == K_ESCAPE || m_highlight < 0 || m_highlight >= (int)m_items.size() )
	{
		return;
	}
	if ( AlternateShown() )
	{
		BindColumn( key );
		return;
	}

	const std::string &command = m_items[m_highlight].command;
	int keys[2];
	KeysFor( command, keys );

	if ( key == K_BACKSPACE || key == K_DEL || ( keys[0] >= 0 && keys[1] >= 0 && key != keys[0] && key != keys[1] ) )
	{
		for ( int bound : keys )
		{
			if ( bound >= 0 )
			{
				uii.Key_SetBinding( bound, "" );
			}
		}
		if ( key == K_BACKSPACE || key == K_DEL )
		{
			PlaySound( m_enterSound );
			return;
		}
	}
	uii.Key_SetBinding( key, command.c_str() );
	PlaySound( m_enterSound );
}

void UIBindList::MouseReleased( float x, float y, bool inside )
{
	int row = inside ? RowAt( x, y ) : -1;
	if ( row < 0 )
	{
		return;
	}
	SetHighlight( row );
	m_column = ColumnAt( x );
	m_waiting = true;
	PlaySound( m_activeSound );
}

bool UIBindList::KeyEvent( int key )
{
	if ( m_waiting )
	{
		Bind( key );
		return true;
	}

	switch ( key )
	{
	case K_UPARROW:
	case K_KP_UPARROW:
		MoveHighlight( -1 );
		return true;
	case K_DOWNARROW:
	case K_KP_DOWNARROW:
		MoveHighlight( 1 );
		return true;
	case K_PGUP:
	case K_KP_PGUP:
		MoveHighlight( -VisibleRows() );
		return true;
	case K_PGDN:
	case K_KP_PGDN:
		MoveHighlight( VisibleRows() );
		return true;
	case K_MWHEELUP:
		Scroll( -1 );
		return true;
	case K_MWHEELDOWN:
		Scroll( 1 );
		return true;
	// between the key columns; past them, to the menu's other widgets
	case K_LEFTARROW:
	case K_KP_LEFTARROW:
		if ( AlternateShown() && m_column == 1 )
		{
			m_column = 0;
			PlaySound( m_changeSound );
			return true;
		}
		return false;
	case K_RIGHTARROW:
	case K_KP_RIGHTARROW:
		if ( AlternateShown() && m_column == 0 )
		{
			m_column = 1;
			PlaySound( m_changeSound );
			return true;
		}
		return false;
	case K_ENTER:
	case K_KP_ENTER:
		if ( m_highlight >= 0 )
		{
			m_waiting = true;
			PlaySound( m_activeSound );
		}
		return true;
	case K_BACKSPACE:
	case K_DEL:
		if ( m_highlight >= 0 )
		{
			m_waiting = true;
			Bind( key );
		}
		return true;
	default:
		return false;
	}
}

static std::string KeyName( int key )
{
	std::string name = uii.Key_KeynumToString( key );
	for ( char &c : name )
	{
		c = (char)toupper( (unsigned char)c );
	}
	return name;
}

void UIBindList::Draw( float alpha )
{
	fontheader_t *font = m_font ? m_font : UI_DefaultFont();
	if ( !font )
	{
		return;
	}

	// the cell under the cursor is highlighted when the mouse moves, unless
	// one waits for a key; the keys and the gamepad move it in between
	float x = 0.0f, y = 0.0f;
	if ( m_menu )
	{
		m_menu->LocalCursor( &x, &y );
	}
	bool moved = x != m_cursorX || y != m_cursorY;
	m_cursorX = x;
	m_cursorY = y;
	if ( m_hovered && !m_waiting && m_menu && moved )
	{
		int row = RowAt( x, y );
		int column = ColumnAt( x );
		if ( row >= 0 && ( row != m_highlight || column != m_column ) )
		{
			SetHighlight( row );
			m_column = column;
			PlaySound( m_changeSound );
		}
	}

	float fontHeight = UI_FontHeight( font );
	float scale = m_fontScale;
	if ( fontHeight * scale > m_rowHeight - 2.0f && fontHeight > 0.0f )
	{
		scale = ( m_rowHeight - 2.0f ) / fontHeight;
	}

	bool alternate = AlternateShown();
	float rowWidth = alternate ? m_rect.w : m_commandWidth + m_fillWidth + m_keyWidth;
	float keyX, keyWidth, altX, altWidth;
	KeyColumns( &keyX, &keyWidth, &altX, &altWidth );

	// a key's name, centred in its cell, smaller if it is still too wide
	auto keyText = [&]( const std::string &text, float cellX, float cellW, float rowY, const UIColor &color ) {
		float textScale = scale;
		float width = UI_TextWidth( font, text.c_str() ) * textScale;
		if ( width > cellW - 2.0f && width > 0.0f )
		{
			textScale *= ( cellW - 2.0f ) / width;
			width = cellW - 2.0f;
		}
		UI_DrawString( font, text.c_str(), cellX + 0.5f * ( cellW - width ),
		               rowY + 0.5f * ( m_rowHeight - fontHeight * textScale ), textScale, 0.0f, 0.0f, 0.0f, color,
		               color.a * alpha );
	};

	float headerHeight = HeaderHeight();
	if ( headerHeight > 0.0f )
	{
		UIRect header = { m_rect.x, m_rect.y, rowWidth, headerHeight };
		if ( m_titleBg.a > 0.0f )
		{
			UI_FillRect( header, m_titleBg, m_titleBg.a * alpha );
		}
		if ( m_fillShader && m_fillWidth > 0.0f )
		{
			UI_DrawPic( { m_rect.x + m_commandWidth, m_rect.y, m_fillWidth, headerHeight }, m_fillShader, true, alpha );
		}
		const UIRect cells[3] = { { m_rect.x, m_rect.y, m_commandWidth, headerHeight },
		                          { keyX, m_rect.y, keyWidth, headerHeight },
		                          { altX, m_rect.y, altWidth, headerHeight } };
		const float picWidths[3] = { m_commandWidth, m_keyWidth, m_altKeyWidth }; // the script's widths
		for ( size_t c = 0; c < m_headers.size() && c < ( alternate ? 3u : 2u ); c++ )
		{
			if ( m_headers[c].shader )
			{
				// at the script's width, centred in a widened column: not stretched
				UIRect pic = cells[c];
				if ( picWidths[c] > 0.0f && picWidths[c] < pic.w )
				{
					pic.x += 0.5f * ( pic.w - picWidths[c] );
					pic.w = picWidths[c];
				}
				UI_DrawPic( pic, m_headers[c].shader, false, alpha );
			}
			else if ( !m_headers[c].title.empty() )
			{
				float width = UI_TextWidth( font, m_headers[c].title.c_str() ) * scale;
				UI_DrawString( font, m_headers[c].title.c_str(), cells[c].x + 0.5f * ( cells[c].w - width ),
				               cells[c].y + 0.5f * ( headerHeight - fontHeight * scale ), scale, 0.0f, 0.0f, 0.0f,
				               m_titleFg, m_titleFg.a * alpha );
			}
		}
	}

	int rows = VisibleRows();
	for ( int i = 0; i < rows && m_top + i < (int)m_items.size(); i++ )
	{
		int index = m_top + i;
		Item &item = m_items[index];
		bool active = m_waiting && index == m_highlight;
		bool highlighted = !m_waiting && index == m_highlight && ( m_hovered || m_menu->Selected() == this );
		const UIColor &fg = active ? m_activeFg : highlighted ? m_highlightFg : m_inactiveFg;
		const UIColor &bg = active ? m_activeBg : highlighted ? m_highlightBg : m_inactiveBg;

		UIRect row = { m_rect.x, m_rect.y + headerHeight + i * m_rowHeight, rowWidth, m_rowHeight };
		if ( bg.a > 0.0f )
		{
			UI_FillRect( row, bg, bg.a * alpha );
		}
		if ( m_fillShader && m_fillWidth > 0.0f )
		{
			UI_DrawPic( { row.x + m_commandWidth, row.y, m_fillWidth, m_rowHeight }, m_fillShader, true, alpha );
		}

		float textY = row.y + 0.5f * ( m_rowHeight - fontHeight * scale );
		UI_DrawString( font, item.name.c_str(), row.x + 2.0f, textY, scale, 0.0f, 0.0f, 0.0f, fg, fg.a * alpha );

		std::string keys, altKeys;
		if ( alternate )
		{
			SyncKeys( item );
			keys = item.keys[0] >= 0 ? KeyName( item.keys[0] ) : "";
			altKeys = item.keys[1] >= 0 ? KeyName( item.keys[1] ) : "";
			if ( active )
			{
				( m_column ? altKeys : keys ) = "?";
			}
		}
		else if ( active )
		{
			keys = "?";
		}
		else
		{
			int bound[2];
			KeysFor( item.command, bound );
			if ( bound[0] >= 0 )
			{
				keys = KeyName( bound[0] );
				if ( bound[1] >= 0 )
				{
					std::string both = keys + ", " + KeyName( bound[1] );
					if ( UI_TextWidth( font, both.c_str() ) * scale <= keyWidth )
					{
						keys = both;
					}
				}
			}
		}

		// the chosen cell: red while it waits; with two columns, framed in the
		// highlight colour while highlighted
		const UIColor *frame = active && m_activeBorder.a > 0.0f ? &m_activeBorder
		                       : highlighted && alternate ? &m_highlightFg : nullptr;
		if ( frame )
		{
			const float b = 1.0f;
			float cellX = alternate && m_column ? altX : keyX;
			float cellW = alternate && m_column ? altWidth : keyWidth;
			UI_FillRect( { cellX, row.y, cellW, b }, *frame, frame->a * alpha );
			UI_FillRect( { cellX, row.y + m_rowHeight - b, cellW, b }, *frame, frame->a * alpha );
			UI_FillRect( { cellX, row.y, b, m_rowHeight }, *frame, frame->a * alpha );
			UI_FillRect( { cellX + cellW - b, row.y, b, m_rowHeight }, *frame, frame->a * alpha );
		}
		if ( !keys.empty() )
		{
			keyText( keys, keyX, keyWidth, row.y, fg );
		}
		if ( !altKeys.empty() )
		{
			keyText( altKeys, altX, altWidth, row.y, fg );
		}
	}

	// where the visible rows are in the list (Alice has a scrollbar)
	int count = (int)m_items.size();
	if ( count > rows )
	{
		float barX = m_rect.x + m_rect.w - 3.0f;
		float thumbH = m_rect.h * rows / count;
		float thumbY = m_rect.y + ( m_rect.h - thumbH ) * m_top / ( count - rows );
		UI_FillRect( { barX, m_rect.y, 2.0f, m_rect.h }, m_inactiveFg, 0.25f * alpha );
		UI_FillRect( { barX, thumbY, 2.0f, thumbH }, m_inactiveFg, 0.8f * alpha );
	}
}
