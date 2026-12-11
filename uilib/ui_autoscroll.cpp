/*
 * ui_autoscroll.cpp -- UIAutoScroll, the scrolling credits
 *
 * Alice's UIAutoScroll (ref: 88dfeae1):
 *
 *   addline <string>
 *   addimage <shader> <x> <line> <w> <h>    line is added to the number of
 *       lines so far; an image after the first line fades at the edges like
 *       the lines
 *   clearlist
 *   scrollspeed <lines per second>          default 0.2
 *   resetscroll [line]                      the line at the top
 *
 * Draw: a line is the font's height plus fontspacing's y. The list moves up
 * by speed lines a second; lines and images fade in over the top 40 pixels
 * of the rect and out over the bottom 40. Each line is justified in its own
 * row of the rect. forcescissor clips the widget to its rect.
 */
#include "ui_local.h"
#include "ui_widget.h"

#include <stdlib.h>

static const float AUTOSCROLL_FADE = 40.0f; // as in Alice (ref: cdc2a37a)

// the fade from the top edge, replaced by the one from the bottom edge
// where that is under 1 (ref: d95f3c77)
static float UI_ScrollFade( float top, float bottom, float height )
{
	float alpha = 1.0f;
	float f = top / AUTOSCROLL_FADE;
	if ( f < 0.0f )
	{
		alpha = 0.0f;
	}
	else if ( f < 1.0f )
	{
		alpha = f;
	}
	f = ( height - bottom ) / AUTOSCROLL_FADE;
	if ( f < 0.0f )
	{
		alpha = 0.0f;
	}
	else if ( f < 1.0f )
	{
		alpha = f;
	}
	return alpha;
}

float UIAutoScroll::LineHeight( void )
{
	fontheader_t *font = m_font ? m_font : UI_DefaultFont();
	return (float)(int)UI_FontHeight( font ) + m_fontSpacingY;
}

bool UIAutoScroll::Command( const std::string &keyword, const UIArgs &args )
{
	const char *k = keyword.c_str();

	if ( !_stricmp( k, "addline" ) )
	{
		m_lines.push_back( args.empty() ? std::string() : args[0] );
	}
	else if ( !_stricmp( k, "addimage" ) )
	{
		if ( args.size() < 5 )
		{
			return true; // Alice skips it too
		}
		Image image;
		image.shader = args[0];
		image.x = (float)atof( args[1].c_str() );
		image.line = (float)m_lines.size() + (float)atof( args[2].c_str() );
		image.w = (float)atof( args[3].c_str() );
		image.h = (float)atof( args[4].c_str() );
		image.fade = !m_lines.empty();
		m_images.push_back( image );
	}
	else if ( !_stricmp( k, "clearlist" ) )
	{
		m_lines.clear(); // Alice clears the lines only
	}
	else if ( !_stricmp( k, "scrollspeed" ) )
	{
		m_speed = args.empty() ? 0.0f : (float)atof( args[0].c_str() );
	}
	else if ( !_stricmp( k, "resetscroll" ) )
	{
		m_scroll = args.empty() ? 0.0f : -(float)atof( args[0].c_str() ) * LineHeight();
	}
	else if ( !_stricmp( k, "forcescissor" ) )
	{
		m_forceScissor = true;
	}
	else
	{
		return UIWidget::Command( keyword, args );
	}
	return true;
}

void UIAutoScroll::Draw( float alpha )
{
	int now = ui.realtime;
	int frametime = m_lastTime < 0 ? 0 : now - m_lastTime;
	if ( frametime < 0 || frametime > 1000 )
	{
		frametime = 0; // the menu was away: carry on where it was
	}
	m_lastTime = now;

	float lineHeight = LineHeight();
	m_scroll -= frametime / 1000.0f * m_speed * lineHeight;

	if ( m_forceScissor )
	{
		UI_ClipToRect( m_rect );
	}

	for ( const Image &image : m_images )
	{
		float y = image.line * lineHeight + m_scroll;
		float a = image.fade ? UI_ScrollFade( y, y + image.h, m_rect.h ) : 1.0f;
		UIRect rect;
		rect.x = m_rect.x + image.x;
		rect.y = m_rect.y + y;
		rect.w = image.w;
		rect.h = image.h;
		UI_DrawPic( rect, UI_RegisterShader( image.shader ), false, a * alpha );
	}

	const UIRect whole = m_rect;
	float y = m_scroll;
	for ( size_t i = 0; i < m_lines.size() && y < whole.h; i++, y += lineHeight )
	{
		if ( y < -lineHeight )
		{
			continue;
		}
		float a = UI_ScrollFade( y, y + lineHeight, whole.h );
		m_rect.y = whole.y + y; // justified in its own row
		m_rect.h = lineHeight;
		DrawText( m_lines[i], m_fgColor, m_fgColor.a * a * alpha, 0.0f, 0.0f );
	}
	m_rect = whole;

	if ( m_forceScissor )
	{
		UI_ClipToVirtualScreen( true );
	}
}
