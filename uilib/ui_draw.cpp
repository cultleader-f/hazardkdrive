/*
 * ui_draw.cpp -- drawing in the 640x480 virtual screen
 *
 * Alice stretches the virtual screen over the whole window. uilib keeps
 * its 4:3 shape instead: one scale for both axes (the larger that fits) and
 * the rest of the screen left to the menu's bgfill, black by default, like
 * VorpalFix's pillarboxes.
 */
#include "ui_local.h"
#include "ui_widget.h"

#include <map>

static float s_scale = 1.0f;   // virtual to screen pixels
static float s_drawScale = 1.0f;
static float s_offsetX = 0.0f; // the virtual screen's corner on the real screen
static float s_offsetY = 0.0f;
static float s_originX = 0.0f; // the menu being drawn
static float s_originY = 0.0f;

static int s_cursorShader = -1;
static fontheader_t *s_defaultFont = nullptr;
static bool s_defaultFontTried = false;

static void UI_UpdateScale( void )
{
	float sx = ui.vidWidth / 640.0f;
	float sy = ui.vidHeight / 480.0f;

	s_scale = ( sx < sy ? sx : sy ) * s_drawScale;
	s_offsetX = ( ui.vidWidth - 640.0f * s_scale ) * 0.5f;
	s_offsetY = ( ui.vidHeight - 480.0f * s_scale ) * 0.5f;
}

void UI_SetDrawScale( float mult )
{
	s_drawScale = ( mult > 0.0f ) ? mult : 1.0f;
}

void UI_ScreenTransform( float *scale, float *offsetX, float *offsetY )
{
	UI_UpdateScale();
	*scale = s_scale;
	*offsetX = s_offsetX;
	*offsetY = s_offsetY;
}

// clips drawing to the 640x480 virtual screen: in widescreen nothing of a
// menu shows in the side bars (a widget slid out of view, as at 4:3)
void UI_ClipToVirtualScreen( bool clip )
{
	if ( !uii.Rend_Scissor )
	{
		return;
	}
	if ( !clip )
	{
		uii.Rend_Scissor( 0, 0, ui.vidWidth, ui.vidHeight );
		return;
	}
	UI_UpdateScale();
	int x = (int)( s_offsetX + 0.5f );
	int y = (int)( s_offsetY + 0.5f ); // centred, so the same from the bottom
	uii.Rend_Scissor( x, y, ui.vidWidth - 2 * x, ui.vidHeight - 2 * y );
}

void UI_ClipToRect( const UIRect &rect )
{
	if ( !uii.Rend_Scissor )
	{
		return;
	}
	float left = s_offsetX + ( s_originX + rect.x ) * s_scale;
	float top = s_offsetY + ( s_originY + rect.y ) * s_scale;
	float bottom = top + rect.h * s_scale;
	int x = (int)( left + 0.5f );
	int y = (int)( ui.vidHeight - bottom + 0.5f ); // GL counts from the bottom
	int w = (int)( left + rect.w * s_scale + 0.5f ) - x;
	int h = (int)( ui.vidHeight - top + 0.5f ) - y;
	uii.Rend_Scissor( x, y, w > 0 ? w : 0, h > 0 ? h : 0 );
}

void UI_BeginFrame( void )
{
	UI_UpdateScale();
	s_originX = 0.0f;
	s_originY = 0.0f;
	uii.Rend_SetFull2DWindow();
}

void UI_SetOrigin( float x, float y )
{
	s_originX = x;
	s_originY = y;
}

static void UI_SetColor( float r, float g, float b, float a )
{
	float rgba[4] = { r, g, b, a };
	uii.Rend_SetColor( rgba );
}

void UI_FillScreen( const UIColor &color )
{
	if ( color.a <= 0.0f )
	{
		return;
	}
	UI_SetColor( color.r, color.g, color.b, color.a );
	uii.Rend_DrawBox( 0.0f, 0.0f, (float)ui.vidWidth, (float)ui.vidHeight );
	uii.Rend_SetColor( nullptr );
}

void UI_FillRect( const UIRect &rect, const UIColor &color, float alpha )
{
	if ( alpha <= 0.0f )
	{
		return;
	}
	UI_SetColor( color.r, color.g, color.b, alpha );
	uii.Rend_DrawBox( s_offsetX + ( s_originX + rect.x ) * s_scale, s_offsetY + ( s_originY + rect.y ) * s_scale,
	                  rect.w * s_scale, rect.h * s_scale );
	uii.Rend_SetColor( nullptr );
}

// Alice draws widget shaders in white, faded by the fgcolor's alpha
void UI_DrawPic( const UIRect &rect, int shader, bool tile, float alpha )
{
	static const UIColor white;
	UI_DrawPicColor( rect, shader, tile, white, alpha );
}

// in a color (a shader's rgbGen global and alphaGen global), faded by alpha
void UI_DrawPicColor( const UIRect &rect, int shader, bool tile, const UIColor &color, float alpha )
{
	if ( !shader || alpha <= 0.0f )
	{
		return;
	}

	float x = s_offsetX + ( s_originX + rect.x ) * s_scale;
	float y = s_offsetY + ( s_originY + rect.y ) * s_scale;

	float imageW = (float)uii.Rend_GetShaderWidth( shader );
	float imageH = (float)uii.Rend_GetShaderHeight( shader );

	UI_SetColor( color.r, color.g, color.b, alpha );
	if ( tile )
	{
		// a texel per virtual pixel, scaled like the rest of the menu: the
		// games drew their 640x480 menus unscaled, and a tile at the real
		// screen's pixels comes out smaller than the stretched pieces beside
		// it (the FAKK2 settings frames' edges against their corners)
		float s2 = imageW > 0.0f ? rect.w / imageW : 1.0f;
		float t2 = imageH > 0.0f ? rect.h / imageH : 1.0f;
		uii.Rend_DrawStretchPic( x, y, rect.w * s_scale, rect.h * s_scale, 0.0f, 0.0f, s2, t2, shader );
	}
	else
	{
		// half a texel in from each edge: a shader that repeats ("map", not
		// "clampmap") would otherwise blend its opposite edge into the first
		// row and column once the virtual screen is scaled up (the seams at
		// the FAKK2 weapon HUD's left and bottom edges)
		float s = imageW > 0.0f ? 0.5f / imageW : 0.0f;
		float t = imageH > 0.0f ? 0.5f / imageH : 0.0f;
		uii.Rend_DrawStretchPic( x, y, rect.w * s_scale, rect.h * s_scale, s, t, 1.0f - s, 1.0f - t, shader );
	}
	uii.Rend_SetColor( nullptr );
}

// part of a shader: texture coordinates from s1,t1 to s2,t2, in the color
void UI_DrawSubPic( const UIRect &rect, int shader, float s1, float t1, float s2, float t2, const UIColor &color )
{
	if ( !shader || color.a <= 0.0f || rect.w <= 0.0f || rect.h <= 0.0f )
	{
		return;
	}
	UI_SetColor( color.r, color.g, color.b, color.a );
	uii.Rend_DrawStretchPic( s_offsetX + ( s_originX + rect.x ) * s_scale, s_offsetY + ( s_originY + rect.y ) * s_scale,
	                         rect.w * s_scale, rect.h * s_scale, s1, t1, s2, t2, shader );
	uii.Rend_SetColor( nullptr );
}

void UI_RectToScreen( const UIRect &rect, float *x, float *y, float *w, float *h )
{
	*x = s_offsetX + ( s_originX + rect.x ) * s_scale;
	*y = s_offsetY + ( s_originY + rect.y ) * s_scale;
	*w = rect.w * s_scale;
	*h = rect.h * s_scale;
}

void UI_DrawString( fontheader_t *font, const char *text, float x, float y, float scale, float angle,
                    float spacingX, float spacingY, const UIColor &color, float alpha )
{
	if ( !font || !text || !text[0] || alpha <= 0.0f )
	{
		return;
	}

	UI_SetColor( color.r, color.g, color.b, alpha );
	uii.Rend_DrawString( font, text, s_offsetX + ( s_originX + x ) * s_scale, s_offsetY + ( s_originY + y ) * s_scale,
	                     angle, spacingX * s_scale, spacingY * s_scale, scale * s_scale, scale * s_scale, -1 );
	uii.Rend_SetColor( nullptr );
}

float UI_TextWidth( fontheader_t *font, const char *text )
{
	return font && text ? uii.Rend_GetFontStringWidth( font, text ) : 0.0f;
}

float UI_FontHeight( fontheader_t *font )
{
	return font ? uii.Rend_GetFontHeight( font ) : 0.0f;
}

fontheader_t *UI_DefaultFont( void )
{
	static const char *const names[] = { "verdana-12", "verdana-14", "courier-10" };

	if ( !s_defaultFontTried )
	{
		s_defaultFontTried = true;
		for ( const char *name : names )
		{
			s_defaultFont = uii.Rend_LoadFont( name );
			if ( s_defaultFont )
			{
				break;
			}
		}
	}
	return s_defaultFont;
}

void UI_SetCursorPosition( float x, float y )
{
	UI_UpdateScale();
	ui.mouseX = (int)( s_offsetX + x * s_scale );
	ui.mouseY = (int)( s_offsetY + y * s_scale );
}

void UI_CursorPosition( float *x, float *y )
{
	UI_UpdateScale();
	*x = ( ui.mouseX - s_offsetX ) / s_scale;
	*y = ( ui.mouseY - s_offsetY ) / s_scale;
}

void UI_DrawCursor( void )
{
	if ( s_cursorShader < 0 )
	{
		s_cursorShader = uii.Rend_RegisterShaderNoMip( "gfx/2d/mouse_arrow" );
	}
	if ( !s_cursorShader )
	{
		return;
	}

	float w = (float)uii.Rend_GetShaderWidth( s_cursorShader );
	float h = (float)uii.Rend_GetShaderHeight( s_cursorShader );
	if ( w <= 0.0f || h <= 0.0f )
	{
		w = h = 32.0f;
	}

	uii.Rend_SetColor( nullptr );
	uii.Rend_DrawStretchPic( (float)ui.mouseX, (float)ui.mouseY, w * s_scale, h * s_scale, 0.0f, 0.0f, 1.0f, 1.0f,
	                         s_cursorShader );
}

/*
==============================================================================
Registration caches
==============================================================================
*/

static std::map<std::string, int> s_shaders;
static std::map<std::string, int> s_sounds;

int UI_RegisterShader( const std::string &name )
{
	auto it = s_shaders.find( name );
	if ( it != s_shaders.end() )
	{
		return it->second;
	}

	int handle = uii.Rend_RegisterShaderNoMip( name.c_str() );
	s_shaders[name] = handle;
	return handle;
}

int UI_RegisterSound( const std::string &name )
{
	auto it = s_sounds.find( name );
	if ( it != s_sounds.end() )
	{
		return it->second;
	}

	int handle = uii.Snd_RegisterSound( name.c_str() );
	s_sounds[name] = handle;
	return handle;
}

void UI_PlaySound( const std::string &name )
{
	if ( !name.empty() )
	{
		uii.Snd_PlayLocalSound( name.c_str() );
	}
}

void UI_ClearDrawCache( void )
{
	s_shaders.clear();
	s_sounds.clear();
	s_cursorShader = -1;
	s_defaultFont = nullptr;
	s_defaultFontTried = false;
}
