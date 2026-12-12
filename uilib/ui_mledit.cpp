/*
 * ui_mledit.cpp -- FAKK2's MultiLineEdit
 *
 * A box of text lines with a vertical scrollbar (ref: 92262db6). FAKK2 uses
 * it once: ui/gfxinfo.urc (Options, Advanced, System Info) shows the driver
 * details from the cvar r_gfxinfo, which the renderer fills at startup and
 * the "gfxinfo" command (the menu's Refresh button) fills again.
 *
 *   linkcvar <cvar>   the text shown
 *   updatecvar        reads it in; base engine keeps following it, so Refresh
 *                     shows the new text
 *   edit <0|1>        FAKK2 lets the user type when 1; base engine shows the text
 *                     only (no menu of FAKK2's edits text)
 *
 * The look is the original's: the lines from the box's left edge, one font
 * height apart, in the foreground colour; the scrollbar (UIVertScroll,
 * ui_vertscroll.cpp) down the right edge. Keys: up, down, page up and down,
 * home, end, and the wheel.
 */

#include "ui_local.h"
#include "ui_widget.h"
#include "../qcommon/keycodes.h"

#include <stdlib.h>

static const int WHEEL_LINES = 3;

bool UIMultiLineEdit::Command( const std::string &keyword, const UIArgs &args )
{
	const char *k = keyword.c_str();

	if ( !_stricmp( k, "edit" ) )
	{
		m_edit = !args.empty() && atoi( args[0].c_str() ) != 0;
		return true;
	}
	if ( !_stricmp( k, "updatecvar" ) )
	{
		return true; // Draw follows the cvar
	}
	return UIWidget::Command( keyword, args );
}

void UIMultiLineEdit::SetData( const std::string &data )
{
	m_data = data;
	m_lines.clear();

	std::string line;
	for ( char c : data )
	{
		if ( c == '\n' )
		{
			m_lines.push_back( line );
			line.clear();
		}
		else if ( c != '\r' )
		{
			line += c;
		}
	}
	m_lines.push_back( line );
	PlaceScroll(); // the top kept where it was, as far as the new text goes
}

fontheader_t *UIMultiLineEdit::Font( void ) const
{
	return m_font ? m_font : UI_DefaultFont();
}

float UIMultiLineEdit::LineHeight( void ) const
{
	float height = UI_FontHeight( Font() ) * m_fontScale;
	return height > 0.0f ? height : 12.0f;
}

int UIMultiLineEdit::PageLines( void ) const
{
	int lines = (int)( m_rect.h / LineHeight() );
	return lines > 0 ? lines : 1;
}

void UIMultiLineEdit::PlaceScroll( void )
{
	m_scroll.Place( { m_rect.x + m_rect.w - UIVertScroll::WIDTH, m_rect.y, UIVertScroll::WIDTH, m_rect.h },
	                (int)m_lines.size(), PageLines() );
}

void UIMultiLineEdit::MousePressed( float x, float y )
{
	PlaceScroll();
	if ( x < m_scroll.Rect().x )
	{
		return; // the text: FAKK2 places the caret there, Q3 has none
	}
	m_scroll.MousePressed( x, y );
}

void UIMultiLineEdit::MouseDragged( float x, float y )
{
	m_scroll.MouseDragged( x, y );
}

void UIMultiLineEdit::MouseReleased( float x, float y, bool inside )
{
	(void)x;
	(void)y;
	(void)inside;
	m_scroll.MouseReleased(); // no stuffcommand: the box is not a button
}

bool UIMultiLineEdit::KeyEvent( int key )
{
	PlaceScroll();
	int top = m_scroll.Top();
	switch ( key )
	{
	case K_UPARROW:
	case K_KP_UPARROW:
		top -= 1;
		break;
	case K_DOWNARROW:
	case K_KP_DOWNARROW:
		top += 1;
		break;
	case K_PGUP:
	case K_KP_PGUP:
		top -= PageLines();
		break;
	case K_PGDN:
	case K_KP_PGDN:
		top += PageLines();
		break;
	case K_HOME:
	case K_KP_HOME:
		top = 0;
		break;
	case K_END:
	case K_KP_END:
		top = (int)m_lines.size();
		break;
	case K_MWHEELUP:
		top -= WHEEL_LINES;
		break;
	case K_MWHEELDOWN:
		top += WHEEL_LINES;
		break;
	default:
		return false;
	}
	m_scroll.ScrollTo( top );
	return true;
}

void UIMultiLineEdit::Draw( float alpha )
{
	// the linked cvar, read again when it changes (the Refresh button). Read
	// whole: UI_CvarValue's buffer is for short values, and r_gfxinfo runs to
	// the renderer's 4096 characters
	if ( !m_linkCvar.empty() )
	{
		static char value[16384];
		uii.Cvar_GetString( m_linkCvar.c_str(), value, sizeof( value ) );
		if ( m_data != value || m_lines.empty() )
		{
			SetData( value );
		}
	}
	PlaceScroll();

	// the lines, clipped to the box
	fontheader_t *font = Font();
	float lineHeight = LineHeight();
	UI_ClipToRect( { m_rect.x, m_rect.y, m_rect.w - UIVertScroll::WIDTH, m_rect.h } );
	float y = 0.0f;
	for ( int i = m_scroll.Top(); i < (int)m_lines.size() && y < m_rect.h; i++, y += lineHeight )
	{
		UI_DrawString( font, m_lines[i].c_str(), m_rect.x, m_rect.y + y, m_fontScale, 0.0f, 0.0f, 0.0f,
		               m_fgColor, m_fgColor.a * alpha );
	}
	UI_ClipToVirtualScreen( true );

	m_scroll.Draw( m_bgColor, m_fgColor, alpha );
}
