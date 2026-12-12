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
 * The look is fakk2.exe's: the lines from the box's left edge, one font
 * height apart, in the foreground colour; the scrollbar 16 wide down the
 * right edge, a 16-high arrow box at each end (marlett "5" and "6"), the
 * thumb grey with a black border, at least 6 high, sized to the visible part.
 * Mouse: the arrows step a line, the track a page, the thumb drags; holding
 * an arrow or the track repeats. Keys: up, down, page up and down, home,
 * end, and the wheel.
 */

#include "ui_local.h"
#include "ui_widget.h"
#include "../qcommon/keycodes.h"

#include <stdlib.h>

static const float SCROLL_WIDTH = 16.0f;  // the bar, and the height of an arrow
static const float THUMB_MIN = 6.0f;
static const int   REPEAT_DELAY = 400;    // msec before a held arrow repeats
static const int   REPEAT_INTERVAL = 50;
static const int   WHEEL_LINES = 3;

static const UIColor COLOR_BLACK = { 0.0f, 0.0f, 0.0f, 1.0f };
static const UIColor COLOR_THUMB = { 0.5f, 0.5f, 0.5f, 1.0f };
static const UIColor COLOR_LIGHT = { 0.75f, 0.75f, 0.75f, 1.0f }; // the thumb's raised edges
static const UIColor COLOR_DARK = { 0.25f, 0.25f, 0.25f, 1.0f };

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
	ScrollTo( m_top ); // kept where it was, as far as the new text goes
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

bool UIMultiLineEdit::Scrolls( void ) const
{
	return (int)m_lines.size() > PageLines();
}

void UIMultiLineEdit::ScrollTo( int top )
{
	int maxTop = (int)m_lines.size() - PageLines();
	if ( top > maxTop )
	{
		top = maxTop;
	}
	m_top = top > 0 ? top : 0;
}

float UIMultiLineEdit::TrackHeight( void ) const
{
	float track = m_rect.h - 2.0f * SCROLL_WIDTH;
	return track > 0.0f ? track : 0.0f;
}

UIRect UIMultiLineEdit::ThumbRect( void ) const
{
	float track = TrackHeight();
	float count = (float)m_lines.size();
	float height = PageLines() * track / count;
	if ( height < THUMB_MIN )
	{
		height = THUMB_MIN;
	}
	float y = m_top * track / count;
	if ( y + height > track )
	{
		y = track - height;
	}
	return { m_rect.x + m_rect.w - SCROLL_WIDTH, m_rect.y + SCROLL_WIDTH + y, SCROLL_WIDTH, height };
}

void UIMultiLineEdit::ScrollStep( void )
{
	switch ( m_pressed )
	{
	case PRESS_UP:        ScrollTo( m_top - 1 ); break;
	case PRESS_DOWN:      ScrollTo( m_top + 1 ); break;
	case PRESS_PAGE_UP:   ScrollTo( m_top - PageLines() ); break;
	case PRESS_PAGE_DOWN: ScrollTo( m_top + PageLines() ); break;
	default: break;
	}
}

void UIMultiLineEdit::MousePressed( float x, float y )
{
	m_pressed = PRESS_NONE;
	if ( !Scrolls() || x < m_rect.x + m_rect.w - SCROLL_WIDTH )
	{
		return; // the text: FAKK2 places the caret there, Q3 has none
	}

	float local = y - m_rect.y;
	UIRect thumb = ThumbRect();
	if ( local < SCROLL_WIDTH )
	{
		m_pressed = PRESS_UP;
	}
	else if ( local >= m_rect.h - SCROLL_WIDTH )
	{
		m_pressed = PRESS_DOWN;
	}
	else if ( y < thumb.y )
	{
		m_pressed = PRESS_PAGE_UP;
	}
	else if ( y >= thumb.y + thumb.h )
	{
		m_pressed = PRESS_PAGE_DOWN;
	}
	else
	{
		m_pressed = PRESS_THUMB;
		m_dragOffset = y - thumb.y;
		return;
	}

	ScrollStep();
	m_nextRepeat = ui.realtime + REPEAT_DELAY;
}

void UIMultiLineEdit::MouseDragged( float x, float y )
{
	(void)x;
	if ( m_pressed != PRESS_THUMB )
	{
		return;
	}
	float track = TrackHeight();
	if ( track <= 0.0f )
	{
		return;
	}
	float thumbY = y - m_dragOffset - ( m_rect.y + SCROLL_WIDTH );
	ScrollTo( (int)( thumbY * m_lines.size() / track + 0.5f ) );
}

void UIMultiLineEdit::MouseReleased( float x, float y, bool inside )
{
	(void)x;
	(void)y;
	(void)inside;
	m_pressed = PRESS_NONE; // no stuffcommand: the box is not a button
}

bool UIMultiLineEdit::KeyEvent( int key )
{
	switch ( key )
	{
	case K_UPARROW:
	case K_KP_UPARROW:
		ScrollTo( m_top - 1 );
		return true;
	case K_DOWNARROW:
	case K_KP_DOWNARROW:
		ScrollTo( m_top + 1 );
		return true;
	case K_PGUP:
	case K_KP_PGUP:
		ScrollTo( m_top - PageLines() );
		return true;
	case K_PGDN:
	case K_KP_PGDN:
		ScrollTo( m_top + PageLines() );
		return true;
	case K_HOME:
	case K_KP_HOME:
		ScrollTo( 0 );
		return true;
	case K_END:
	case K_KP_END:
		ScrollTo( (int)m_lines.size() );
		return true;
	case K_MWHEELUP:
		ScrollTo( m_top - WHEEL_LINES );
		return true;
	case K_MWHEELDOWN:
		ScrollTo( m_top + WHEEL_LINES );
		return true;
	default:
		return false;
	}
}

// a box with a one-unit black border
void UIMultiLineEdit::DrawBox( const UIRect &rect, const UIColor &inside, float alpha )
{
	UI_FillRect( rect, COLOR_BLACK, alpha );
	UI_FillRect( { rect.x + 1.0f, rect.y + 1.0f, rect.w - 2.0f, rect.h - 2.0f }, inside, inside.a * alpha );
}

void UIMultiLineEdit::DrawArrow( float y, const char *glyph, bool pressed, float alpha )
{
	UIRect box = { m_rect.x + m_rect.w - SCROLL_WIDTH, y, SCROLL_WIDTH, SCROLL_WIDTH };
	DrawBox( box, pressed ? COLOR_THUMB : m_bgColor, alpha );

	if ( !m_marlettTried )
	{
		m_marlettTried = true;
		m_marlett = uii.Rend_LoadFont( "marlett" );
	}
	if ( m_marlett )
	{
		float width = UI_TextWidth( m_marlett, glyph );
		float height = UI_FontHeight( m_marlett );
		UI_DrawString( m_marlett, glyph, box.x + 0.5f * ( box.w - width ), box.y + 0.5f * ( box.h - height ),
		               1.0f, 0.0f, 0.0f, 0.0f, m_fgColor, m_fgColor.a * alpha );
	}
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

	if ( m_pressed != PRESS_NONE && m_pressed != PRESS_THUMB && ui.realtime >= m_nextRepeat )
	{
		ScrollStep();
		m_nextRepeat = ui.realtime + REPEAT_INTERVAL;
	}

	// the lines, clipped to the box
	fontheader_t *font = Font();
	float lineHeight = LineHeight();
	UI_ClipToRect( { m_rect.x, m_rect.y, m_rect.w - SCROLL_WIDTH, m_rect.h } );
	float y = 0.0f;
	for ( int i = m_top; i < (int)m_lines.size() && y < m_rect.h; i++, y += lineHeight )
	{
		UI_DrawString( font, m_lines[i].c_str(), m_rect.x, m_rect.y + y, m_fontScale, 0.0f, 0.0f, 0.0f,
		               m_fgColor, m_fgColor.a * alpha );
	}
	UI_ClipToVirtualScreen( true );

	// the scrollbar
	DrawBox( { m_rect.x + m_rect.w - SCROLL_WIDTH, m_rect.y, SCROLL_WIDTH, m_rect.h }, m_bgColor, alpha );
	DrawArrow( m_rect.y, "5", m_pressed == PRESS_UP, alpha );
	DrawArrow( m_rect.y + m_rect.h - SCROLL_WIDTH, "6", m_pressed == PRESS_DOWN, alpha );
	if ( Scrolls() )
	{
		UIRect thumb = ThumbRect();
		DrawBox( thumb, COLOR_THUMB, alpha );
		const UIColor &topLeft = m_pressed == PRESS_THUMB ? COLOR_DARK : COLOR_LIGHT;
		const UIColor &bottomRight = m_pressed == PRESS_THUMB ? COLOR_LIGHT : COLOR_DARK;
		UI_FillRect( { thumb.x + 1.0f, thumb.y + 1.0f, thumb.w - 2.0f, 1.0f }, topLeft, alpha );
		UI_FillRect( { thumb.x + 1.0f, thumb.y + 1.0f, 1.0f, thumb.h - 2.0f }, topLeft, alpha );
		UI_FillRect( { thumb.x + 1.0f, thumb.y + thumb.h - 2.0f, thumb.w - 2.0f, 1.0f }, bottomRight, alpha );
		UI_FillRect( { thumb.x + thumb.w - 2.0f, thumb.y + 1.0f, 1.0f, thumb.h - 2.0f }, bottomRight, alpha );
	}
}
