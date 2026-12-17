/*
 * ui_widget.cpp -- widget keywords and drawing (UIWidget, UILabel, UIButton)
 *
 * The drawing order follows Alice's UIWidget::Display (ref: 440d33ba): the
 * bgcolor box, the shader, the static shader and, while hovered, the hover
 * shader, all in white faded by the fgcolor's alpha; then the class's own
 * drawing (text), the children, and last the fadein overlay, a box of the
 * bgcolor whose alpha falls from 1 to 0.
 */
#include "ui_local.h"
#include "ui_widget.h"
#include "../qcommon/keycodes.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static float ArgFloat( const UIArgs &args, size_t i, float defaultValue )
{
	return i < args.size() ? (float)atof( args[i].c_str() ) : defaultValue;
}

static int ArgInt( const UIArgs &args, size_t i, int defaultValue )
{
	return i < args.size() ? atoi( args[i].c_str() ) : defaultValue;
}

static std::string ArgString( const UIArgs &args, size_t i )
{
	return i < args.size() ? args[i] : std::string();
}

// the arguments from i on, joined by spaces: titles and commands may be unquoted
static std::string ArgsFrom( const UIArgs &args, size_t i )
{
	std::string text;

	for ( ; i < args.size(); i++ )
	{
		if ( !text.empty() )
		{
			text += ' ';
		}
		text += args[i];
	}
	return text;
}

// a menu may have several showcommand and hidecommand lines: all of them run
static void AppendCommand( std::string &commands, const std::string &command )
{
	if ( command.empty() )
	{
		return;
	}
	commands += command;
	if ( command.back() != '\n' )
	{
		commands += '\n';
	}
}

static bool ArgBool( const UIArgs &args, size_t i, bool defaultValue )
{
	if ( i >= args.size() )
	{
		return defaultValue;
	}
	const char *s = args[i].c_str();
	return !_stricmp( s, "true" ) || !_stricmp( s, "yes" ) || atoi( s ) != 0;
}

static UIColor ArgColor( const UIArgs &args )
{
	UIColor color;

	color.r = ArgFloat( args, 0, 0.0f );
	color.g = ArgFloat( args, 1, 0.0f );
	color.b = ArgFloat( args, 2, 0.0f );
	color.a = ArgFloat( args, 3, 1.0f );
	return color;
}

static int JustifyValue( const std::string &word )
{
	const char *s = word.c_str();

	if ( !_stricmp( s, "left" ) || !_stricmp( s, "top" ) )
	{
		return UI_JUSTIFY_LEFT;
	}
	if ( !_stricmp( s, "right" ) || !_stricmp( s, "bottom" ) )
	{
		return UI_JUSTIFY_RIGHT;
	}
	return UI_JUSTIFY_CENTER;
}

// direction words, of widgets and of menu headers
static int MotionDirection( const std::string &word )
{
	const char *dir = word.c_str();
	return !_stricmp( dir, "from_left" ) ? UI_MOTION_LEFT
	     : !_stricmp( dir, "from_right" ) ? UI_MOTION_RIGHT
	     : !_stricmp( dir, "from_bottom" ) ? UI_MOTION_BOTTOM
	     : !_stricmp( dir, "from_top" ) ? UI_MOTION_TOP
	     : !_stricmp( dir, "from_point" ) ? UI_MOTION_POINT
	     : UI_MOTION_NONE;
}

// UIWidget keywords that are read but not used yet
static const char *const s_ignoredKeywords[] =
{
	"borderstyle", "bordercolor", "forcescissor", "stopsound",
	"stretch", "align", "noparentclip", "noparentadjust",
	"norescale", "size_changed", "allowactivate", "vidmode", "updatecvar",
};

static bool IsIgnoredKeyword( const std::string &keyword )
{
	for ( const char *name : s_ignoredKeywords )
	{
		if ( !_stricmp( keyword.c_str(), name ) )
		{
			return true;
		}
	}
	return false;
}

/*
==============================================================================
UIWidget
==============================================================================
*/

// The SDL build's gamepad takes the controls menu's Joystick checkbox and
// threshold slider (in_joystick, joy_threshold: the Win32 build's winmm
// joystick, which the SDL build does not have): on/off is in_gamepad, the
// threshold the sticks' dead zone, in_padDeadzone. Only when the engine has
// registered those: in the Win32 build they exist only from a config's seta.
static std::string UI_LinkCvarName( const std::string &name )
{
	static const struct
	{
		const char *from;
		const char *to;
	} redirects[] = {
		{ "in_joystick", "in_gamepad" },
		{ "joy_threshold", "in_padDeadzone" },
	};

	for ( const auto &r : redirects )
	{
		if ( !_stricmp( name.c_str(), r.from ) )
		{
			char value[32];
			int flags = 0;
			uii.Cvar_GetPending( r.to, value, sizeof( value ), &flags );
			if ( flags && !( flags & UILIB_CVAR_USER_CREATED ) )
			{
				return r.to;
			}
		}
	}
	return name;
}

bool UIWidget::Command( const std::string &keyword, const UIArgs &args )
{
	const char *k = keyword.c_str();

	if ( !_stricmp( k, "name" ) )
	{
		m_name = ArgString( args, 0 );
	}
	else if ( !_stricmp( k, "title" ) )
	{
		m_title = ArgsFrom( args, 0 );
	}
	else if ( !_stricmp( k, "rect" ) )
	{
		m_rect.x = ArgFloat( args, 0, 0.0f );
		m_rect.y = ArgFloat( args, 1, 0.0f );
		m_rect.w = ArgFloat( args, 2, 0.0f );
		m_rect.h = ArgFloat( args, 3, 0.0f );
		m_homeX = m_rect.x;
		m_homeY = m_rect.y;
	}
	else if ( !_stricmp( k, "size" ) )
	{
		if ( args.size() >= 4 )
		{
			m_rect.x = ArgFloat( args, 0, 0.0f );
			m_rect.y = ArgFloat( args, 1, 0.0f );
			m_rect.w = ArgFloat( args, 2, 0.0f );
			m_rect.h = ArgFloat( args, 3, 0.0f );
			m_homeX = m_rect.x;
			m_homeY = m_rect.y;
		}
		else
		{
			m_rect.w = ArgFloat( args, 0, m_rect.w );
			m_rect.h = ArgFloat( args, 1, m_rect.h );
		}
	}
	else if ( !_stricmp( k, "fgcolor" ) )
	{
		m_fgColor = ArgColor( args );
	}
	else if ( !_stricmp( k, "bgcolor" ) )
	{
		m_bgColor = ArgColor( args );
	}
	else if ( !_stricmp( k, "alpha" ) )
	{
		m_alpha = ArgFloat( args, 0, 1.0f );
	}
	else if ( !_stricmp( k, "font" ) )
	{
		m_font = uii.Rend_LoadFont( ArgString( args, 0 ).c_str() );
		if ( !m_font )
		{
			UI_Warning( "widget %s: no font %s\n", m_name.c_str(), ArgString( args, 0 ).c_str() );
		}
	}
	else if ( !_stricmp( k, "fontjustify" ) )
	{
		m_justifyH = JustifyValue( ArgString( args, 0 ) );
		m_justifyV = JustifyValue( ArgString( args, 1 ) );
	}
	else if ( !_stricmp( k, "fontangle" ) )
	{
		m_fontAngle = ArgFloat( args, 0, 0.0f );
	}
	else if ( !_stricmp( k, "fontscale" ) )
	{
		m_fontScale = ArgFloat( args, 0, 1.0f );
	}
	else if ( !_stricmp( k, "fontspacing" ) )
	{
		m_fontSpacingX = (float)ArgInt( args, 0, 0 );
		m_fontSpacingY = (float)ArgInt( args, 1, 0 );
	}
	else if ( !_stricmp( k, "fontpos" ) )
	{
		m_fontPosX = ArgFloat( args, 0, -1.0f );
		m_fontPosY = ArgFloat( args, 1, -1.0f );
	}
	else if ( !_stricmp( k, "dropshadow" ) )
	{
		m_dropShadow = ArgBool( args, 0, true );
	}
	else if ( !_stricmp( k, "shader" ) )
	{
		m_shader = UI_RegisterShader( ArgString( args, 0 ) );
		m_tileShader = false;
	}
	else if ( !_stricmp( k, "tileshader" ) )
	{
		m_shader = UI_RegisterShader( ArgString( args, 0 ) );
		m_tileShader = true;
	}
	else if ( !_stricmp( k, "hovershader" ) )
	{
		m_hoverShader = UI_RegisterShader( ArgString( args, 0 ) );
	}
	else if ( !_stricmp( k, "staticshader" ) )
	{
		// Alice swaps the image into one of 20 shared <staticN> shaders
		// (UI_GetStaticMap) to bound memory; an ordinary shader draws the same
		m_staticShader = UI_RegisterShader( ArgString( args, 1 ) );
		m_staticSlot = atoi( ArgString( args, 0 ).c_str() );
	}
	else if ( !_stricmp( k, "hide" ) )
	{
		m_hidden = ArgBool( args, 0, true );
	}
	else if ( !_stricmp( k, "neverdraw" ) )
	{
		m_neverDraw = true;
	}
	else if ( !_stricmp( k, "noinput" ) )
	{
		m_noInput = true;
	}
	else if ( !_stricmp( k, "showcvar" ) )
	{
		m_showCvar = ArgString( args, 0 );
	}
	else if ( !_stricmp( k, "showifalive" ) )
	{
		m_showIfAlive = true;
	}
	else if ( !_stricmp( k, "enable" ) )
	{
		m_enabled = true;
	}
	else if ( !_stricmp( k, "disable" ) )
	{
		m_enabled = false;
	}
	else if ( !_stricmp( k, "inversealpha" ) )
	{
		m_inverseAlpha = true;
	}
	else if ( !_stricmp( k, "direction" ) )
	{
		// direction <from_*> [time] [x y] (ref: 54fcc298)
		m_direction = MotionDirection( ArgString( args, 0 ) );
		if ( args.size() > 1 )
		{
			m_motionTime = ArgFloat( args, 1, 0.0f );
		}
		if ( args.size() > 3 )
		{
			m_pointX = ArgFloat( args, 2, 0.0f );
			m_pointY = ArgFloat( args, 3, 0.0f );
		}
	}
	else if ( !_stricmp( k, "motiondelay" ) )
	{
		m_motionDelay = ArgFloat( args, 0, 0.0f );
	}
	else if ( !_stricmp( k, "resetmotion" ) )
	{
		// with no argument it does nothing (ref: 11c1fb35)
		const std::string howArg = ArgString( args, 0 );
		const char *how = howArg.c_str();
		if ( !_stricmp( how, "in" ) || !_stricmp( how, "out" ) )
		{
			ResetMotion( !_stricmp( how, "out" ) );
		}
		else if ( !_stricmp( how, "inout" ) || !_stricmp( how, "outin" ) )
		{
			ResetMotion( !_stricmp( how, "outin" ) );
			m_motionChain = true;
		}
		else if ( !_stricmp( how, "none" ) )
		{
			m_motionTime = 0.0f;
		}
	}
	else if ( !_stricmp( k, "fadein" ) )
	{
		// also the slide's time, if it has none (ref: 1c70e557)
		m_fadeIn = ArgFloat( args, 0, 0.0f );
		if ( m_motionTime == 0.0f )
		{
			m_motionTime = m_fadeIn;
		}
	}
	else if ( !_stricmp( k, "fadeoverlay" ) )
	{
		m_fadeOverlay = ArgFloat( args, 0, 0.0f ); // ref: 2e8c96cb
	}
	else if ( !_stricmp( k, "clicksound" ) )
	{
		m_clickSound = ArgString( args, 0 );
	}
	else if ( !_stricmp( k, "hoversound" ) )
	{
		m_hoverSound = ArgString( args, 0 );
	}
	else if ( !_stricmp( k, "aliascache" ) )
	{
		// alias, file, then the alias parameters (ref: 5f0c2a7e)
		uii.Snd_AliasAdd( ArgString( args, 0 ).c_str(), ArgString( args, 1 ).c_str(),
		                  ArgsFrom( args, 2 ).c_str() );
	}
	else if ( !_stricmp( k, "stuffcommand" ) )
	{
		m_stuffCommand = ArgsFrom( args, 0 );
	}
	else if ( !_stricmp( k, "mouseEnterCmd" ) )
	{
		m_mouseEnterCmd = ArgsFrom( args, 0 );
	}
	else if ( !_stricmp( k, "mouseExitCmd" ) )
	{
		m_mouseExitCmd = ArgsFrom( args, 0 );
	}
	else if ( !_stricmp( k, "waitcommand" ) )
	{
		UIWaitCommand wait;
		wait.command = ArgString( args, 0 );
		wait.delay = ArgInt( args, 1, 0 );
		m_waitCommands.push_back( wait );
	}
	else if ( !_stricmp( k, "triggerwait" ) )
	{
		TriggerWait();
	}
	else if ( !_stricmp( k, "keycommand" ) )
	{
		std::string keyName = ArgString( args, 0 );
		int key = keyName.size() == 1 ? tolower( (unsigned char)keyName[0] ) : uii.Key_StringToKeynum( keyName.c_str() );

		if ( key <= 0 )
		{
			UI_Warning( "widget %s: unknown key %s\n", m_name.c_str(), keyName.c_str() );
		}
		else
		{
			m_keyCommands.push_back( { key, ArgsFrom( args, 1 ) } );
		}
	}
	else if ( !_stricmp( k, "linkcvar" ) )
	{
		m_linkCvar = UI_LinkCvarName( ArgString( args, 0 ) );
	}
	else if ( !_stricmp( k, "initdata" ) )
	{
		// as OpenMOHAA: sets the linkcvar when the menu loads (only Alice's tool menus use it)
		if ( !m_linkCvar.empty() )
		{
			UI_SetCvar( m_linkCvar, ArgString( args, 0 ) );
		}
	}
	else if ( !_stricmp( k, "linkstring" ) )
	{
		m_linkStrings.push_back( { ArgString( args, 0 ), ArgsFrom( args, 1 ) } );
	}
	else if ( !_stricmp( k, "ordernumber" ) )
	{
		m_orderNumber = ArgInt( args, 0, 0 );
	}
	else if ( !_stricmp( k, "groupid" ) )
	{
		m_groupId = ArgString( args, 0 );
	}
	else if ( !_stricmp( k, "activategroup" ) )
	{
		if ( m_menu )
		{
			m_menu->ActivateGroup( ArgString( args, 0 ) );
		}
	}
	else if ( !_stricmp( k, "enablegroup" ) || !_stricmp( k, "disablegroup" ) )
	{
		if ( m_menu )
		{
			m_menu->EnableGroup( ArgString( args, 0 ), !_stricmp( k, "enablegroup" ) );
		}
	}
	else if ( !_stricmp( k, "highlighttextwidget" ) )
	{
		m_highlightTextWidget = ArgString( args, 0 );
	}
	else
	{
		return m_acceptAll || IsIgnoredKeyword( keyword );
	}
	return true;
}

bool UIWidget::IsInteractive( void ) const
{
	if ( m_noInput )
	{
		return false;
	}
	return !m_stuffCommand.empty() || m_hoverShader || !m_mouseEnterCmd.empty() || !m_mouseExitCmd.empty();
}

bool UIWidget::IsShown( void ) const
{
	if ( !m_enabled || m_hidden )
	{
		return false;
	}
	if ( !m_showCvar.empty() && uii.Cvar_GetValue( m_showCvar.c_str() ) == 0.0f )
	{
		return false;
	}
	if ( m_showIfAlive && !( uii.Client_IsActive() && uii.Client_GetHealth() > 0 ) )
	{
		return false;
	}
	return true;
}

void UIWidget::SetHovered( bool hovered, bool notify )
{
	if ( m_hovered == hovered )
	{
		return;
	}
	m_hovered = hovered;

	if ( !m_highlightTextWidget.empty() && m_menu )
	{
		if ( UIWidget *text = m_menu->FindWidget( m_highlightTextWidget ) )
		{
			text->SetHighlighted( hovered );
		}
	}

	if ( !notify )
	{
		return;
	}
	if ( hovered )
	{
		if ( !m_hoverSound.empty() && uii.Cvar_GetValue( "ui_hoversounds" ) != 0.0f )
		{
			UI_PlaySound( m_hoverSound );
		}
		if ( !m_mouseEnterCmd.empty() )
		{
			UI_Execute( m_mouseEnterCmd );
		}
	}
	else if ( !m_mouseExitCmd.empty() )
	{
		UI_Execute( m_mouseExitCmd );
	}
}

void UIWidget::SetStaticImage( const std::string &image )
{
	if ( m_staticSlot >= 0 && m_staticSlot < 20 )
	{
		char name[16];
		snprintf( name, sizeof( name ), "<static%d>", m_staticSlot );
		m_staticShader = uii.Rend_RefreshStaticShaderNoMip( name, image.c_str() );
	}
	else
	{
		m_staticShader = UI_RegisterShader( image );
	}
}

void UIWidget::Activate( void )
{
	if ( !IsShown() )
	{
		return;
	}
	if ( !m_clickSound.empty() )
	{
		UI_PlaySound( m_clickSound );
	}
	if ( !m_stuffCommand.empty() )
	{
		UI_Execute( m_stuffCommand );
	}
}

void UIWidget::MouseReleased( float x, float y, bool inside )
{
	(void)x;
	(void)y;
	if ( inside )
	{
		Activate();
	}
}

void UIWidget::SaveCvar( void )
{
	if ( !m_linkCvar.empty() )
	{
		m_savedValue = UI_CvarValue( m_linkCvar );
		m_hasSavedValue = true;
	}
}

void UIWidget::RestoreCvar( void )
{
	if ( !m_linkCvar.empty() && m_hasSavedValue && UI_CvarValue( m_linkCvar ) != m_savedValue )
	{
		UI_SetCvar( m_linkCvar, m_savedValue );
	}
}

void UIWidget::ResetCvar( void )
{
	if ( !m_linkCvar.empty() )
	{
		uii.Cvar_Reset( m_linkCvar.c_str() );
	}
}

bool UIWidget::KeyCommand( int key )
{
	for ( const UIKeyCommand &command : m_keyCommands )
	{
		if ( command.key == key )
		{
			UI_Execute( command.command );
			return true;
		}
	}
	return false;
}

void UIWidget::TriggerWait( void )
{
	for ( UIWaitCommand &wait : m_waitCommands )
	{
		wait.fireTime = ui.realtime + wait.delay;
	}
}

void UIWidget::RunWaitCommands( int now )
{
	for ( UIWaitCommand &wait : m_waitCommands )
	{
		if ( wait.fireTime != -1 && now >= wait.fireTime )
		{
			wait.fireTime = -1;
			UI_Execute( wait.command );
		}
	}
}

void UIWidget::OnMenuShown( int now )
{
	(void)now;
	ResetMotion( false ); // as in Alice, each widget slides and fades in (ref: 44c40e22)
	m_hovered = false;
}

/*
==============================================================================
Motion: Alice's ResetMotion and its step (ref: 1f53462e)

uilib's rects are in the 640x480 virtual screen; the slides start beyond
the real screen's edges, so they come from out of view in widescreen too.
==============================================================================
*/

static void UI_ScreenEdges( float *left, float *top, float *right, float *bottom )
{
	float scale, offsetX, offsetY;
	UI_ScreenTransform( &scale, &offsetX, &offsetY );
	*left = -offsetX / scale;
	*top = -offsetY / scale;
	*right = ( ui.vidWidth - offsetX ) / scale;
	*bottom = ( ui.vidHeight - offsetY ) / scale;
}

void UIWidget::ResetMotion( bool outward )
{
	m_motion = m_direction;
	m_motionOutward = outward;
	if ( !outward )
	{
		float left, top, right, bottom;
		UI_ScreenEdges( &left, &top, &right, &bottom );
		switch ( m_direction )
		{
		case UI_MOTION_LEFT:   m_rect.x = left - m_rect.w; break;
		case UI_MOTION_RIGHT:  m_rect.x = right; break;
		case UI_MOTION_BOTTOM: m_rect.y = bottom; break;
		case UI_MOTION_TOP:    m_rect.y = top - m_rect.h; break;
		default: break; // from_point starts on the first step
		}
	}
	m_motionStart = ui.realtime / 1000.0f + m_motionDelay;
}

void UIWidget::UpdateMotion( int now )
{
	float t = now / 1000.0f;
	if ( t < m_motionStart )
	{
		return;
	}

	if ( m_fadeIn != 0.0f )
	{
		float frac = ( t - m_motionStart ) / m_fadeIn;
		if ( frac > 1.0f )
		{
			frac = 1.0f;
		}
		if ( m_motionOutward )
		{
			frac = 1.0f - frac;
		}
		if ( m_inverseAlpha )
		{
			frac = 1.0f - frac;
		}
		m_fadeFrac = frac;
	}

	if ( m_motion == UI_MOTION_NONE )
	{
		return;
	}

	// Alice divides by a time of 0 as well; here the slide just ends
	float f = m_motionTime > 0.0f ? ( t - m_motionStart ) / m_motionTime : 1.0f;
	float left, top, right, bottom;
	UI_ScreenEdges( &left, &top, &right, &bottom );
	float startX = m_rect.x, startY = m_rect.y;
	switch ( m_motion )
	{
	case UI_MOTION_LEFT:   startX = left - m_rect.w; break;
	case UI_MOTION_RIGHT:  startX = right; break;
	case UI_MOTION_BOTTOM: startY = bottom; break;
	case UI_MOTION_TOP:    startY = top - m_rect.h; break;
	case UI_MOTION_POINT:  startX = m_homeX + m_pointX; startY = m_homeY + m_pointY; break;
	default: break;
	}

	if ( m_motionOutward )
	{
		f = 1.0f - f;
		if ( f <= 0.0f )
		{
			// out of view (or at the point)
			m_rect.x = startX;
			m_rect.y = startY;
			m_motion = UI_MOTION_NONE;
			if ( m_motionChain )
			{
				m_motionChain = false;
				ResetMotion( false );
			}
			return;
		}
	}
	else if ( f >= 1.0f )
	{
		m_rect.x = m_homeX;
		m_rect.y = m_homeY;
		m_motion = UI_MOTION_NONE;
		if ( m_motionChain )
		{
			m_motionChain = false;
			ResetMotion( true );
		}
		return;
	}

	switch ( m_motion )
	{
	case UI_MOTION_LEFT:
	case UI_MOTION_RIGHT:
		m_rect.x = startX + ( m_homeX - startX ) * f;
		break;
	case UI_MOTION_BOTTOM:
	case UI_MOTION_TOP:
		m_rect.y = startY + ( m_homeY - startY ) * f;
		break;
	case UI_MOTION_POINT:
		m_rect.x = startX + ( m_homeX - startX ) * f;
		m_rect.y = startY + ( m_homeY - startY ) * f;
		break;
	default:
		break;
	}
}

std::string UIWidget::DisplayText( void ) const
{
	if ( m_linkCvar.empty() )
	{
		return m_title;
	}

	// FAKK2's options menu names ui_newvidmode's values with its own mode
	// numbers; we number the modes from the display, so the field shows
	// r_mode's resolution, a change waiting for the restart included, as its
	// pulldown lists them (ref: c204bcd6)
	if ( ui.game == GAME_FAKK && !_stricmp( m_linkCvar.c_str(), "ui_newvidmode" ) )
	{
		int width, height;
		int mode = atoi( UI_CvarValue( "r_mode" ).c_str() );
		if ( uii.Vid_GetModeInfo( mode, &width, &height ) )
		{
			// r_mode -1 is r_customwidth x r_customheight
			char text[48];
			snprintf( text, sizeof( text ), mode < 0 ? "%d x %d (custom)" : "%d x %d", width, height );
			return text;
		}
	}

	std::string value = UI_CvarValue( m_linkCvar );

	for ( const auto &link : m_linkStrings )
	{
		if ( !_stricmp( link.first.c_str(), value.c_str() ) || ( !value.empty() && atof( link.first.c_str() ) == atof( value.c_str() ) ) )
		{
			return link.second;
		}
	}
	return value;
}

void UIWidget::DrawText( const std::string &text, const UIColor &color, float alpha, float offsetX, float offsetY )
{
	fontheader_t *font = m_font ? m_font : UI_DefaultFont();

	if ( !font || text.empty() || alpha <= 0.0f )
	{
		return;
	}

	float scale = m_fontScale;
	float x, y;

	if ( m_fontPosX == -1.0f )
	{
		// UIFont::PrintJustified (ref: 7cbd794d)
		int lines = 1;
		for ( char c : text )
		{
			lines += c == '\n';
		}
		float width = UI_TextWidth( font, text.c_str() ) * scale;
		float height = UI_FontHeight( font ) * scale * lines + m_fontSpacingY * ( lines - 1 );

		switch ( m_justifyH )
		{
		case UI_JUSTIFY_LEFT:  x = m_rect.x; break;
		case UI_JUSTIFY_RIGHT: x = m_rect.x + m_rect.w - width; break;
		default:               x = m_rect.x + 0.5f * ( m_rect.w - width ); break;
		}
		switch ( m_justifyV )
		{
		case UI_JUSTIFY_LEFT:  y = m_rect.y; break;
		case UI_JUSTIFY_RIGHT: y = m_rect.y + m_rect.h - height; break;
		default:               y = m_rect.y + 0.5f * ( m_rect.h - height ); break;
		}
	}
	else
	{
		x = m_rect.x + m_fontPosX;
		y = m_rect.y + m_fontPosY;
	}

	x += offsetX;
	y += offsetY;

	if ( m_dropShadow )
	{
		static const UIColor black = { 0.0f, 0.0f, 0.0f, 1.0f };
		UI_DrawString( font, text.c_str(), x + scale, y + scale, scale, m_fontAngle, m_fontSpacingX, m_fontSpacingY, black, alpha );
	}
	UI_DrawString( font, text.c_str(), x, y, scale, m_fontAngle, m_fontSpacingX, m_fontSpacingY, color, alpha );
}

void UIWidget::Draw( float alpha )
{
	(void)alpha;
}

void UIWidget::Display( float parentAlpha )
{
	if ( !IsShown() || m_neverDraw )
	{
		return;
	}

	// Alice's UIWidget::Display (ref: 440d33ba): the slide steps and the fade scales the alpha
	// (inversealpha: the black cover over the load menu's big picture fades out)
	if ( m_motion != UI_MOTION_NONE || m_fadeIn != 0.0f )
	{
		UpdateMotion( ui.realtime );
	}
	float alpha = parentAlpha * m_alpha * m_fadeFrac;
	if ( alpha <= 0.0f )
	{
		return;
	}
	float picAlpha = m_fgColor.a * alpha;

	if ( m_bgColor.a * alpha > 0.0f )
	{
		UI_FillRect( m_rect, m_bgColor, m_bgColor.a * alpha );
	}
	// Alice draws the widget's shaders in white; FAKK2's UIWidget::Display
	// (ref: 7eed9b9f) in the fgcolor, so a shader with rgbGen global takes it
	// (common.inc's clouds, fgcolor 0.2: a faint mist)
	static const UIColor white;
	const UIColor &picColor = ui.game == GAME_FAKK ? m_fgColor : white;
	UI_DrawPicColor( m_rect, m_shader, m_tileShader, picColor, picAlpha );
	UI_DrawPicColor( m_rect, m_staticShader, false, picColor, picAlpha );
	if ( m_hovered )
	{
		UI_DrawPicColor( m_rect, m_hoverShader, false, picColor, picAlpha );
	}

	Draw( alpha );
	DrawChildren( alpha );

	// Alice's UIWidget::Display (ref: 440d33ba): fadeoverlay covers the widget
	// and its children with its background colour, at full alpha whatever the
	// colour's, fading out over that many seconds from the motion's start; not
	// when sliding out
	if ( m_fadeOverlay != 0.0f && !m_motionOutward )
	{
		float cover = 1.0f - ( ui.realtime / 1000.0f - m_motionStart ) / m_fadeOverlay;
		if ( cover > 1.0f )
		{
			cover = 1.0f; // before a motiondelay ends
		}
		if ( cover > 0.0f )
		{
			UI_FillRect( m_rect, m_bgColor, cover );
		}
	}
}

/*
==============================================================================
UILabel and UIButton
==============================================================================
*/

bool UILabel::Command( const std::string &keyword, const UIArgs &args )
{
	return UIWidget::Command( keyword, args );
}

void UILabel::Draw( float alpha )
{
	UIColor color = m_fgColor;

	// the label named by a selected control's highlighttextwidget: Alice keeps
	// the name (ref: 32fac6c7) but its look is not known; uilib lightens the text
	if ( m_highlighted )
	{
		color.r += ( 1.0f - color.r ) * 0.5f;
		color.g += ( 1.0f - color.g ) * 0.5f;
		color.b += ( 1.0f - color.b ) * 0.5f;
	}
	DrawText( DisplayText(), color, color.a * alpha, 0.0f, 0.0f );
}

bool UIButton::IsInteractive( void ) const
{
	return !m_noInput;
}

void UIButton::Draw( float alpha )
{
	DrawText( DisplayText(), m_fgColor, m_fgColor.a * alpha, 0.0f, 0.0f );
}

/*
==============================================================================
UIMenu
==============================================================================
*/

UIMenu::UIMenu( const std::string &name, float width, float height, const std::string &direction, float motionTime )
	: UIWidget( "Menu" )
{
	// the header's slide: every Alice menu has NONE; FAKK2's bosshud slides in
	// from the left (ref: 6b3e91d4). from_point needs a point: not for menus
	m_slideDir = MotionDirection( direction );
	if ( m_slideDir == UI_MOTION_POINT )
	{
		m_slideDir = UI_MOTION_NONE;
	}
	m_slideTime = motionTime;
	m_name = name;
	m_rect.w = width;
	m_rect.h = height;
	m_bgColor = { 0.0f, 0.0f, 0.0f, 0.0f };
	m_menu = this;
}

bool UIMenu::Command( const std::string &keyword, const UIArgs &args )
{
	const char *k = keyword.c_str();

	if ( !_stricmp( k, "fullscreen" ) )
	{
		m_fullscreen = ArgBool( args, 0, true );
	}
	else if ( !_stricmp( k, "bgfill" ) )
	{
		m_bgFill = ArgColor( args );
		m_hasBgFill = true;
	}
	else if ( !_stricmp( k, "showcommand" ) )
	{
		AppendCommand( m_showCommand, ArgsFrom( args, 0 ) );
	}
	else if ( !_stricmp( k, "hidecommand" ) )
	{
		AppendCommand( m_hideCommand, ArgsFrom( args, 0 ) );
	}
	else if ( !_stricmp( k, "showmenu" ) )
	{
		UI_ShowMenu( m_name );
	}
	else if ( !_stricmp( k, "hidemenu" ) )
	{
		UI_HideMenu( m_name );
	}
	else if ( !_stricmp( k, "align" ) )
	{
		for ( const std::string &word : args )
		{
			const char *s = word.c_str();
			if ( !_stricmp( s, "left" ) )         { m_posX = 0.0f; m_alignX = UI_JUSTIFY_LEFT; }
			else if ( !_stricmp( s, "right" ) )   { m_posX = 640.0f - m_rect.w; m_alignX = UI_JUSTIFY_RIGHT; }
			else if ( !_stricmp( s, "top" ) )     { m_posY = 0.0f; m_alignY = UI_JUSTIFY_LEFT; }
			else if ( !_stricmp( s, "bottom" ) )  { m_posY = 480.0f - m_rect.h; m_alignY = UI_JUSTIFY_RIGHT; }
			else if ( !_stricmp( s, "centerx" ) ) { m_posX = ( 640.0f - m_rect.w ) * 0.5f; m_alignX = UI_JUSTIFY_CENTER; }
			else if ( !_stricmp( s, "centery" ) ) { m_posY = ( 480.0f - m_rect.h ) * 0.5f; m_alignY = UI_JUSTIFY_CENTER; }
		}
	}
	else if ( !_stricmp( k, "menushader" ) || !_stricmp( k, "selmenushader" ) || !_stricmp( k, "addpopup" ) )
	{
		// FAKK2 pull-down menus: phase 3
	}
	else
	{
		return UIWidget::Command( keyword, args );
	}
	return true;
}

UIWidget *UIMenu::AddWidget( std::unique_ptr<UIWidget> widget )
{
	widget->m_menu = this;
	m_widgets.push_back( std::move( widget ) );
	return m_widgets.back().get();
}

UIWidget *UIMenu::FindWidget( const std::string &name )
{
	for ( auto &widget : m_widgets )
	{
		if ( !_stricmp( widget->Name().c_str(), name.c_str() ) )
		{
			return widget.get();
		}
	}
	return nullptr;
}

void UIMenu::Show( void )
{
	OnMenuShown( ui.realtime );
	for ( auto &widget : m_widgets )
	{
		widget->OnMenuShown( ui.realtime );
		widget->SaveCvar();
		widget->SetHighlighted( false );
	}
	m_selected = nullptr;
	m_pressed = nullptr;
	m_keyboardSelect = false;
	m_mouseDown = false;
	StartSlide( false );

	if ( !m_showCommand.empty() )
	{
		UI_Execute( m_showCommand );
	}
}

void UIMenu::Hide( void )
{
	if ( m_selected )
	{
		m_selected->SetHovered( false, false );
	}
	m_selected = nullptr;
	m_pressed = nullptr;
	m_mouseDown = false;

	if ( !m_hideCommand.empty() )
	{
		UI_Execute( m_hideCommand );
	}
}

void UIMenu::Display( float parentAlpha )
{
	for ( auto &widget : m_widgets )
	{
		widget->RunWaitCommands( ui.realtime );
	}

	float x, y;
	Origin( &x, &y );
	UI_SetOrigin( x, y );
	UIWidget::Display( parentAlpha );
	UI_SetOrigin( 0.0f, 0.0f );
}

/*
 * The header's slide (FAKK2's menu motion, ref: 6b3e91d4): in from beyond the
 * real screen's edge to the align place, and out the same way, at an even
 * speed. Stack menus only slide in: they are not kept on screen after Hide.
 */
void UIMenu::StartSlide( bool outward )
{
	m_slideOutward = outward;
	m_sliding = m_slideDir != UI_MOTION_NONE && m_slideTime > 0.0f;
	m_slideStart = ui.realtime / 1000.0f;
}

void UIMenu::SlideOut( void )
{
	StartSlide( true );
}

void UIMenu::Origin( float *x, float *y )
{
	float left, top, right, bottom;
	UI_ScreenEdges( &left, &top, &right, &bottom );

	*x = m_posX;
	*y = m_posY;
	if ( m_screenAnchored )
	{
		if ( m_alignX == UI_JUSTIFY_LEFT )       *x = left;
		else if ( m_alignX == UI_JUSTIFY_RIGHT ) *x = right - m_rect.w;
		if ( m_alignY == UI_JUSTIFY_LEFT )       *y = top;
		else if ( m_alignY == UI_JUSTIFY_RIGHT ) *y = bottom - m_rect.h;
	}

	// f: 0 at home, 1 out of view
	float f = m_slideOutward ? 1.0f : 0.0f;
	if ( m_sliding )
	{
		f = ( ui.realtime / 1000.0f - m_slideStart ) / m_slideTime;
		if ( f >= 1.0f )
		{
			f = 1.0f;
			m_sliding = false;
		}
		else if ( f < 0.0f )
		{
			f = 0.0f;
		}
		if ( !m_slideOutward )
		{
			f = 1.0f - f;
		}
	}

	switch ( m_slideDir )
	{
	case UI_MOTION_LEFT:   *x += ( left - m_rect.w - *x ) * f; break;
	case UI_MOTION_RIGHT:  *x += ( right - *x ) * f; break;
	case UI_MOTION_TOP:    *y += ( top - m_rect.h - *y ) * f; break;
	case UI_MOTION_BOTTOM: *y += ( bottom - *y ) * f; break;
	default: break;
	}
}

void UIMenu::DrawChildren( float alpha )
{
	for ( auto &widget : m_widgets )
	{
		widget->Display( alpha );
	}
	for ( auto &widget : m_widgets )
	{
		if ( widget->IsShown() )
		{
			widget->DrawOverlay();
		}
	}
}

void UIMenu::LocalCursor( float *x, float *y )
{
	UI_CursorPosition( x, y );
	float originX, originY;
	Origin( &originX, &originY );
	*x -= originX;
	*y -= originY;
}

UIWidget *UIMenu::WidgetAt( float x, float y )
{
	for ( auto it = m_widgets.rbegin(); it != m_widgets.rend(); ++it )
	{
		UIWidget *widget = it->get();
		if ( widget->IsShown() && widget->IsInteractive() && widget->Rect().Contains( x, y ) )
		{
			return widget;
		}
	}
	return nullptr;
}

void UIMenu::Select( UIWidget *widget )
{
	if ( widget == m_selected )
	{
		return;
	}
	if ( m_selected )
	{
		m_selected->SetHovered( false );
	}
	m_selected = widget;
	if ( m_selected )
	{
		m_selected->SetHovered( true );
	}
}

void UIMenu::MouseMoved( float x, float y )
{
	if ( m_mouseDown && m_pressed )
	{
		m_pressed->MouseDragged( x, y );
		if ( m_pressed->CapturesMouse() )
		{
			return;
		}
	}

	if ( SelectedCapturesKeys() )
	{
		return; // the selection stays while it waits for a key
	}

	UIWidget *widget = WidgetAt( x, y );

	if ( widget )
	{
		Select( widget );
		m_keyboardSelect = false;
	}
	else if ( !m_keyboardSelect )
	{
		Select( nullptr );
	}
}

// arrows and tab: the widgets with an ordernumber in its order, else every
// interactive widget in the file's order
void UIMenu::StepSelection( int direction )
{
	std::vector<UIWidget *> list;

	for ( auto &widget : m_widgets )
	{
		if ( widget->OrderNumber() > 0 && widget->IsShown() && widget->IsNavigable() )
		{
			list.push_back( widget.get() );
		}
	}
	if ( list.empty() )
	{
		for ( auto &widget : m_widgets )
		{
			if ( widget->IsShown() && widget->IsNavigable() )
			{
				list.push_back( widget.get() );
			}
		}
	}
	else
	{
		for ( size_t i = 1; i < list.size(); i++ ) // stable insertion sort by ordernumber
		{
			UIWidget *w = list[i];
			size_t j = i;
			while ( j > 0 && list[j - 1]->OrderNumber() > w->OrderNumber() )
			{
				list[j] = list[j - 1];
				j--;
			}
			list[j] = w;
		}
	}
	if ( list.empty() )
	{
		return;
	}

	int count = (int)list.size();
	int index = -1;
	for ( int i = 0; i < count; i++ )
	{
		if ( list[i] == m_selected )
		{
			index = i;
		}
	}

	if ( index < 0 )
	{
		index = direction > 0 ? 0 : count - 1;
	}
	else
	{
		index = ( index + direction + count ) % count;
	}

	Select( list[index] );
	m_keyboardSelect = true;
}

bool UIMenu::KeyDown( int key )
{
	// a bind list waiting for a key takes any key, mouse buttons included
	if ( SelectedCapturesKeys() && m_selected->IsShown() )
	{
		m_selected->KeyEvent( key );
		return true;
	}

	if ( key == K_MOUSE1 )
	{
		MouseButton( true );
		return true;
	}

	// sliders, lists and fields take the arrows and Enter first
	if ( m_selected && m_selected->IsShown() && m_selected->KeyEvent( key ) )
	{
		return true;
	}

	switch ( key )
	{
	case K_UPARROW:
	case K_KP_UPARROW:
	case K_LEFTARROW:
	case K_KP_LEFTARROW:
		StepSelection( -1 );
		return true;

	case K_DOWNARROW:
	case K_KP_DOWNARROW:
	case K_RIGHTARROW:
	case K_KP_RIGHTARROW:
	case K_TAB:
		StepSelection( 1 );
		return true;

	case K_ENTER:
	case K_KP_ENTER:
		if ( m_selected && m_selected->IsShown() )
		{
			m_selected->Activate();
		}
		return true;

	default:
		break;
	}

	if ( m_selected && m_selected->IsShown() && m_selected->KeyCommand( key ) )
	{
		return true;
	}
	return KeyCommand( key );
}

void UIMenu::KeyUp( int key )
{
	if ( key == K_MOUSE1 )
	{
		MouseButton( false );
	}
}

void UIMenu::MouseButton( bool down )
{
	float x, y;
	LocalCursor( &x, &y );

	if ( down )
	{
		m_mouseDown = true;
		m_pressed = WidgetAt( x, y );
		if ( m_pressed )
		{
			Select( m_pressed );
			m_keyboardSelect = false;
			m_pressed->MousePressed( x, y );
		}
		return;
	}

	if ( !m_mouseDown )
	{
		return;
	}
	m_mouseDown = false;

	UIWidget *pressed = m_pressed;
	m_pressed = nullptr;
	if ( pressed )
	{
		pressed->MouseReleased( x, y, WidgetAt( x, y ) == pressed );
	}
}

bool UIMenu::CharEvent( int ch )
{
	return m_selected && m_selected->IsShown() && m_selected->CharEvent( ch );
}

void UIMenu::EnableGroup( const std::string &group, bool enable )
{
	for ( auto &widget : m_widgets )
	{
		if ( !_stricmp( widget->GroupId().c_str(), group.c_str() ) )
		{
			widget->SetEnabled( enable );
		}
	}
}

// shows one group and hides the menu's other groups
void UIMenu::ActivateGroup( const std::string &group )
{
	m_activeGroup = group;
	for ( auto &widget : m_widgets )
	{
		if ( !widget->GroupId().empty() )
		{
			widget->SetEnabled( !_stricmp( widget->GroupId().c_str(), group.c_str() ) );
		}
	}
}

static bool InGroup( UIWidget *widget, const std::string &group )
{
	return !widget->LinkCvar().empty() && ( group.empty() || !_stricmp( widget->GroupId().c_str(), group.c_str() ) );
}

// as Alice's MenuManager (ref: 63f46b88): latched changes anywhere in the menu
// restart the video or sound system; then the group's values are the saved ones
void UIMenu::SetCvars( const std::string &group )
{
	bool vidRestart = false;
	bool sndRestart = false;

	for ( auto &widget : m_widgets )
	{
		if ( widget->LinkCvar().empty() )
		{
			continue;
		}

		bool pending;
		int flags;
		UI_CvarValue( widget->LinkCvar(), &pending, &flags );
		if ( pending && ( flags & UILIB_CVAR_LATCH ) )
		{
			// Alice tells them apart by a sound flag we do not
			// have; Q3's latched sound cvars are the s_ ones
			if ( !_strnicmp( widget->LinkCvar().c_str(), "s_", 2 ) )
			{
				sndRestart = true;
			}
			else
			{
				vidRestart = true;
			}
		}
	}

	for ( auto &widget : m_widgets )
	{
		if ( InGroup( widget.get(), group ) )
		{
			widget->SaveCvar();
		}
	}

	// snd_restart restarts the video as well
	if ( sndRestart )
	{
		UI_Execute( "snd_restart; in_restart" );
	}
	else if ( vidRestart )
	{
		UI_Execute( "vid_restart; in_restart" );
	}
}

void UIMenu::RestoreCvars( const std::string &group )
{
	for ( auto &widget : m_widgets )
	{
		if ( InGroup( widget.get(), group ) )
		{
			widget->RestoreCvar();
		}
	}
}

void UIMenu::ResetCvars( const std::string &group )
{
	for ( auto &widget : m_widgets )
	{
		if ( InGroup( widget.get(), group ) )
		{
			widget->ResetCvar();
		}
	}
}

// Alice tells them apart by a sound-latch cvar flag we do not have:
// the sound system's latched cvars are the s_ ones
void UIMenu::PendingRestarts( bool *video, bool *sound )
{
	*video = false;
	*sound = false;
	for ( auto &widget : m_widgets )
	{
		const std::string &name = widget->LinkCvar();
		bool pending;
		if ( name.empty() || ( UI_CvarValue( name, &pending ), !pending ) )
		{
			continue;
		}
		if ( !_strnicmp( name.c_str(), "s_", 2 ) )
		{
			*sound = true;
		}
		else
		{
			*video = true;
		}
	}
}

/*
==============================================================================
Resource types
==============================================================================
*/

std::unique_ptr<UIWidget> UI_CreateWidget( const std::string &type )
{
	if ( !_stricmp( type.c_str(), "Label" ) )
	{
		// FAKK2's HUD Labels take UIFakkLabel's keywords (ref: 6b3e91d4)
		if ( ui.game == GAME_FAKK )
		{
			return std::make_unique<UIFakkLabel>();
		}
		return std::make_unique<UILabel>();
	}
	if ( !_stricmp( type.c_str(), "Button" ) )
	{
		return std::make_unique<UIButton>();
	}
	if ( !_stricmp( type.c_str(), "CheckBox" ) )
	{
		return std::make_unique<UICheckBox>();
	}
	if ( !_stricmp( type.c_str(), "Slider" ) )
	{
		return std::make_unique<UISlider>();
	}
	if ( !_stricmp( type.c_str(), "List" ) )
	{
		return std::make_unique<UIListBox>();
	}
	if ( !_stricmp( type.c_str(), "AutoScroll" ) )
	{
		return std::make_unique<UIAutoScroll>();
	}
	if ( !_stricmp( type.c_str(), "Alice3D" ) )
	{
		return std::make_unique<UIAlice3D>();
	}
	if ( !_stricmp( type.c_str(), "FakkBindList" ) )
	{
		return std::make_unique<UIBindList>();
	}
	if ( !_stricmp( type.c_str(), "FakkLoadGameClass" ) )
	{
		return std::make_unique<UILoadGame>();
	}
	if ( !_stricmp( type.c_str(), "Field" ) )
	{
		return std::make_unique<UIField>();
	}
	if ( !_stricmp( type.c_str(), "PulldownMenuContainer" ) )
	{
		return std::make_unique<UIPulldownMenuContainer>();
	}
	if ( !_stricmp( type.c_str(), "MultiLineEdit" ) )
	{
		return std::make_unique<UIMultiLineEdit>();
	}

	// Slider, CheckBox, Field, List, ...: drawn as their colors and shaders
	// until they get their own classes
	auto widget = std::make_unique<UIWidget>( type.c_str() );
	widget->SetAcceptAll( true );
	return widget;
}
