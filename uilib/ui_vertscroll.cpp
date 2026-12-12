/*
 * ui_vertscroll.cpp -- FAKK2's UIVertScroll
 *
 * The scrollbar of FAKK2's boxes that scroll (ref: 92262db6): MultiLineEdit
 * and the UIListCtrl of the load list. 16 wide down the box's right edge, a
 * 16-high arrow box at each end (marlett "5" and "6"), the thumb grey with a
 * black border, at least 6 high, sized to the visible part. The arrows step
 * an item, the track a page, the thumb drags; holding an arrow or the track
 * repeats (after 400 ms, every 50 ms).
 */

#include "ui_local.h"
#include "ui_widget.h"

static const float THUMB_MIN = 6.0f;
static const int   REPEAT_DELAY = 400;    // msec before a held arrow repeats
static const int   REPEAT_INTERVAL = 50;

static const UIColor COLOR_BLACK = { 0.0f, 0.0f, 0.0f, 1.0f };
static const UIColor COLOR_THUMB = { 0.5f, 0.5f, 0.5f, 1.0f };
static const UIColor COLOR_LIGHT = { 0.75f, 0.75f, 0.75f, 1.0f }; // the thumb's raised edges
static const UIColor COLOR_DARK = { 0.25f, 0.25f, 0.25f, 1.0f };

// a box with a one-unit black border
static void UI_DrawBorderedBox( const UIRect &rect, const UIColor &inside, float alpha )
{
	UI_FillRect( rect, COLOR_BLACK, alpha );
	UI_FillRect( { rect.x + 1.0f, rect.y + 1.0f, rect.w - 2.0f, rect.h - 2.0f }, inside, inside.a * alpha );
}

void UIVertScroll::Place( const UIRect &rect, int numItems, int pageItems )
{
	m_rect = rect;
	m_count = numItems > 0 ? numItems : 0;
	m_page = pageItems > 0 ? pageItems : 1;
	ScrollTo( m_top ); // kept where it was, as far as the items go
}

void UIVertScroll::ScrollTo( int top )
{
	int maxTop = m_count - m_page;
	if ( top > maxTop )
	{
		top = maxTop;
	}
	m_top = top > 0 ? top : 0;
}

float UIVertScroll::TrackHeight( void ) const
{
	float track = m_rect.h - 2.0f * WIDTH;
	return track > 0.0f ? track : 0.0f;
}

UIRect UIVertScroll::ThumbRect( void ) const
{
	float track = TrackHeight();
	float count = (float)( m_count > 0 ? m_count : 1 );
	float height = m_page * track / count;
	if ( height < THUMB_MIN )
	{
		height = THUMB_MIN;
	}
	float y = m_top * track / count;
	if ( y + height > track )
	{
		y = track - height;
	}
	return { m_rect.x, m_rect.y + WIDTH + y, WIDTH, height };
}

void UIVertScroll::Step( void )
{
	switch ( m_pressed )
	{
	case PRESS_UP:        ScrollTo( m_top - 1 ); break;
	case PRESS_DOWN:      ScrollTo( m_top + 1 ); break;
	case PRESS_PAGE_UP:   ScrollTo( m_top - m_page ); break;
	case PRESS_PAGE_DOWN: ScrollTo( m_top + m_page ); break;
	default: break;
	}
}

void UIVertScroll::MousePressed( float x, float y )
{
	(void)x;
	m_pressed = PRESS_NONE;
	if ( !Scrolls() )
	{
		return;
	}

	float local = y - m_rect.y;
	UIRect thumb = ThumbRect();
	if ( local < WIDTH )
	{
		m_pressed = PRESS_UP;
	}
	else if ( local >= m_rect.h - WIDTH )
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

	Step();
	m_nextRepeat = ui.realtime + REPEAT_DELAY;
}

void UIVertScroll::MouseDragged( float x, float y )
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
	float thumbY = y - m_dragOffset - ( m_rect.y + WIDTH );
	ScrollTo( (int)( thumbY * m_count / track + 0.5f ) );
}

void UIVertScroll::DrawArrow( float y, const char *glyph, bool pressed, const UIColor &bg, const UIColor &fg, float alpha )
{
	UIRect box = { m_rect.x, y, WIDTH, WIDTH };
	UI_DrawBorderedBox( box, pressed ? COLOR_THUMB : bg, alpha );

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
		               1.0f, 0.0f, 0.0f, 0.0f, fg, fg.a * alpha );
	}
}

void UIVertScroll::Draw( const UIColor &bg, const UIColor &fg, float alpha )
{
	if ( m_pressed != PRESS_NONE && m_pressed != PRESS_THUMB && ui.realtime >= m_nextRepeat )
	{
		Step();
		m_nextRepeat = ui.realtime + REPEAT_INTERVAL;
	}

	UI_DrawBorderedBox( m_rect, bg, alpha );
	DrawArrow( m_rect.y, "5", m_pressed == PRESS_UP, bg, fg, alpha );
	DrawArrow( m_rect.y + m_rect.h - WIDTH, "6", m_pressed == PRESS_DOWN, bg, fg, alpha );
	if ( Scrolls() )
	{
		UIRect thumb = ThumbRect();
		UI_DrawBorderedBox( thumb, COLOR_THUMB, alpha );
		const UIColor &topLeft = m_pressed == PRESS_THUMB ? COLOR_DARK : COLOR_LIGHT;
		const UIColor &bottomRight = m_pressed == PRESS_THUMB ? COLOR_LIGHT : COLOR_DARK;
		UI_FillRect( { thumb.x + 1.0f, thumb.y + 1.0f, thumb.w - 2.0f, 1.0f }, topLeft, alpha );
		UI_FillRect( { thumb.x + 1.0f, thumb.y + 1.0f, 1.0f, thumb.h - 2.0f }, topLeft, alpha );
		UI_FillRect( { thumb.x + 1.0f, thumb.y + thumb.h - 2.0f, thumb.w - 2.0f, 1.0f }, bottomRight, alpha );
		UI_FillRect( { thumb.x + thumb.w - 2.0f, thumb.y + 1.0f, 1.0f, thumb.h - 2.0f }, bottomRight, alpha );
	}
}
