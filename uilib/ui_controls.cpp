/*
 * ui_controls.cpp -- the settings widgets: CheckBox, Slider, List, Field
 *
 * All of them show and change their linkcvar at once. The settings menu
 * keeps the values from when it was shown (UIWidget::SaveCvar); Cancel runs
 * ui_restorecvars and Apply ui_setcvars, which restarts the video or sound
 * system when a latched cvar changed (UIMenu::SetCvars).
 */
#include "ui_local.h"
#include "ui_widget.h"
#include "../qcommon/keycodes.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static std::string ArgString( const UIArgs &args, size_t i )
{
	return i < args.size() ? args[i] : std::string();
}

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

static float ArgFloat( const UIArgs &args, size_t i, float defaultValue )
{
	return i < args.size() ? (float)atof( args[i].c_str() ) : defaultValue;
}

static bool IsLeftKey( int key )
{
	return key == K_LEFTARROW || key == K_KP_LEFTARROW;
}

static bool IsRightKey( int key )
{
	return key == K_RIGHTARROW || key == K_KP_RIGHTARROW;
}

/*
==============================================================================
UICheckBox
==============================================================================
*/

bool UICheckBox::Command( const std::string &keyword, const UIArgs &args )
{
	const char *k = keyword.c_str();

	if ( !_stricmp( k, "checked_shader" ) )
	{
		m_checkedShader = UI_RegisterShader( ArgString( args, 0 ) );
	}
	else if ( !_stricmp( k, "unchecked_shader" ) )
	{
		m_uncheckedShader = UI_RegisterShader( ArgString( args, 0 ) );
	}
	else if ( !_stricmp( k, "checked_command" ) )
	{
		m_checkedCommand = ArgsFrom( args, 0 );
	}
	else if ( !_stricmp( k, "unchecked_command" ) )
	{
		m_uncheckedCommand = ArgsFrom( args, 0 );
	}
	else
	{
		return UIWidget::Command( keyword, args );
	}
	return true;
}

bool UICheckBox::IsChecked( void ) const
{
	if ( m_linkCvar.empty() )
	{
		return m_checked;
	}
	return atof( UI_CvarValue( m_linkCvar ).c_str() ) != 0.0;
}

void UICheckBox::Activate( void )
{
	if ( !IsShown() )
	{
		return;
	}

	bool checked = !IsChecked();
	m_checked = checked;
	if ( !m_linkCvar.empty() )
	{
		UI_SetCvar( m_linkCvar, checked ? "1" : "0" );
	}

	UIWidget::Activate(); // clicksound, stuffcommand
	UI_Execute( checked ? m_checkedCommand : m_uncheckedCommand );
}

// UICheckBox::Draw (ref: 27fc0edc): a 16x16 box at the left edge, centred
// vertically, and the title to its right whatever the fontjustify. Alice
// draws its "highlight" shader over the box while hovered; that shader is in
// none of the paks, so nothing is drawn for it here. FAKK2's box is 16 in
// from the left edge and its title 16 past the box (ref: d706ec6e)
void UICheckBox::Draw( float alpha )
{
	const float boxSize = 16.0f;
	const float inset = ui.game == GAME_FAKK ? 16.0f : 0.0f;
	UIRect box;

	box.x = m_rect.x + inset;
	box.y = m_rect.y + 0.5f * ( m_rect.h - boxSize );
	box.w = boxSize;
	box.h = boxSize;
	UI_DrawPic( box, IsChecked() ? m_checkedShader : m_uncheckedShader, false, m_fgColor.a * alpha );

	fontheader_t *font = m_font ? m_font : UI_DefaultFont();
	if ( font && !m_title.empty() )
	{
		float y = m_rect.y + 0.5f * ( m_rect.h - UI_FontHeight( font ) * m_fontScale ) - 1.0f;
		UI_DrawString( font, m_title.c_str(), m_rect.x + 2.0f * inset + boxSize, y, m_fontScale, 0.0f, 0.0f, 0.0f, m_fgColor,
		               m_fgColor.a * alpha );
	}
}

/*
==============================================================================
UISlider
==============================================================================
*/

// Alice's UISlider constructor (ref: 9197c7e5): 12-wide arrows and thumb;
// FAKK2's UISlider (ref: 0d341bd9): 15-wide arrows and a 10-wide thumb
#define SLIDER_ARROW_WIDTH ( ui.game == GAME_FAKK ? 15.0f : 12.0f )
#define SLIDER_THUMB_WIDTH ( ui.game == GAME_FAKK ? 10.0f : 12.0f )

UISlider::UISlider()
	: UIWidget( "Slider" )
{
	if ( ui.game == GAME_FAKK )
	{
		// FAKK2's slider has no bar of its own: the track is the widget's
		// shader (textures/menu/slider in the options menus)
		m_leftShader = UI_RegisterShader( "textures/menu/arrow_left" );
		m_leftPressedShader = UI_RegisterShader( "textures/menu/arrow_left_sel" );
		m_rightShader = UI_RegisterShader( "textures/menu/arrow_right" );
		m_rightPressedShader = UI_RegisterShader( "textures/menu/arrow_right_sel" );
		m_thumbShader = UI_RegisterShader( "textures/menu/slider_thumb" );
		m_thumbPressedShader = UI_RegisterShader( "textures/menu/slider_thumb_sel" );
		m_barShader = 0;
		return;
	}
	m_leftShader = UI_RegisterShader( "ui/control/hslider_prev" );
	m_leftPressedShader = UI_RegisterShader( "ui/control/hslider_prev_pressed" );
	m_rightShader = UI_RegisterShader( "ui/control/hslider_next" );
	m_rightPressedShader = UI_RegisterShader( "ui/control/hslider_next_pressed" );
	m_thumbShader = UI_RegisterShader( "ui/control/hslider_indicator" );
	m_thumbPressedShader = m_thumbShader;
	m_barShader = UI_RegisterShader( "ui/control/hslider_bar" );
}

bool UISlider::Command( const std::string &keyword, const UIArgs &args )
{
	const char *k = keyword.c_str();

	if ( !_stricmp( k, "setrange" ) )
	{
		m_min = ArgFloat( args, 0, 0.0f );
		m_max = ArgFloat( args, 1, 100.0f );
	}
	else if ( !_stricmp( k, "stepsize" ) )
	{
		m_step = ArgFloat( args, 0, 1.0f );
	}
	else if ( !_stricmp( k, "slidertype" ) )
	{
		m_integer = !_stricmp( ArgString( args, 0 ).c_str(), "integer" );
	}
	else if ( !_stricmp( k, "thumbshader" ) || !_stricmp( k, "leftshader" ) || !_stricmp( k, "rightshader" ) )
	{
		int shader = UI_RegisterShader( ArgString( args, 0 ) );
		int pressed = args.size() > 1 ? UI_RegisterShader( args[1] ) : shader;

		if ( k[0] == 't' || k[0] == 'T' )
		{
			m_thumbShader = shader;
			m_thumbPressedShader = pressed;
		}
		else if ( k[0] == 'l' || k[0] == 'L' )
		{
			m_leftShader = shader;
			m_leftPressedShader = pressed;
		}
		else
		{
			m_rightShader = shader;
			m_rightPressedShader = pressed;
		}
	}
	else if ( !_stricmp( k, "autoinc" ) || !_stricmp( k, "autodec" ) )
	{
		SetValue( Value() + ( k[4] == 'i' || k[4] == 'I' ? m_step : -m_step ) );
	}
	else
	{
		return UIWidget::Command( keyword, args );
	}
	return true;
}

float UISlider::Value( void ) const
{
	if ( m_linkCvar.empty() )
	{
		return m_value;
	}
	return (float)atof( UI_CvarValue( m_linkCvar ).c_str() );
}

void UISlider::SetValue( float value )
{
	float low = m_min < m_max ? m_min : m_max;
	float high = m_min < m_max ? m_max : m_min;

	if ( m_step > 0.0f )
	{
		value = m_min + floorf( ( value - m_min ) / m_step + 0.5f ) * m_step;
	}
	if ( value < low )  value = low;
	if ( value > high ) value = high;

	m_value = value;
	if ( m_linkCvar.empty() )
	{
		return;
	}

	char text[64];
	if ( m_integer )
	{
		snprintf( text, sizeof( text ), "%d", (int)floorf( value + 0.5f ) );
	}
	else
	{
		snprintf( text, sizeof( text ), "%g", value );
	}
	if ( UI_CvarValue( m_linkCvar ) != text )
	{
		UI_SetCvar( m_linkCvar, text );
	}
}

// x: the cursor in the menu's coordinates; the thumb's middle follows it
void UISlider::SetValueAt( float x )
{
	float track = m_rect.w - 2.0f * SLIDER_ARROW_WIDTH - SLIDER_THUMB_WIDTH;
	if ( track <= 0.0f )
	{
		return;
	}

	float frac = ( x - m_rect.x - SLIDER_ARROW_WIDTH - SLIDER_THUMB_WIDTH * 0.5f ) / track;
	if ( frac < 0.0f ) frac = 0.0f;
	if ( frac > 1.0f ) frac = 1.0f;
	SetValue( m_min + ( m_max - m_min ) * frac );
}

void UISlider::MousePressed( float x, float y )
{
	(void)y;

	float local = x - m_rect.x;
	if ( local < SLIDER_ARROW_WIDTH )
	{
		m_part = PART_LEFT;
		SetValue( Value() - m_step );
	}
	else if ( local >= m_rect.w - SLIDER_ARROW_WIDTH )
	{
		m_part = PART_RIGHT;
		SetValue( Value() + m_step );
	}
	else
	{
		m_part = PART_THUMB;
		SetValueAt( x );
	}
}

void UISlider::MouseDragged( float x, float y )
{
	(void)y;
	if ( m_part == PART_THUMB )
	{
		SetValueAt( x );
	}
}

void UISlider::MouseReleased( float x, float y, bool inside )
{
	(void)x;
	(void)y;
	(void)inside;
	m_part = PART_NONE;
}

bool UISlider::KeyEvent( int key )
{
	if ( IsLeftKey( key ) )
	{
		SetValue( Value() - m_step );
		return true;
	}
	if ( IsRightKey( key ) )
	{
		SetValue( Value() + m_step );
		return true;
	}
	return false;
}

void UISlider::Draw( float alpha )
{
	float picAlpha = m_fgColor.a * alpha;
	float range = m_max - m_min;
	float frac = range != 0.0f ? ( Value() - m_min ) / range : 0.0f;
	if ( frac < 0.0f ) frac = 0.0f;
	if ( frac > 1.0f ) frac = 1.0f;

	float track = m_rect.w - 2.0f * SLIDER_ARROW_WIDTH - SLIDER_THUMB_WIDTH;
	if ( track < 0.0f )
	{
		track = 0.0f;
	}

	UIRect bar = { m_rect.x + SLIDER_ARROW_WIDTH, m_rect.y, m_rect.w - 2.0f * SLIDER_ARROW_WIDTH, m_rect.h };
	UIRect thumb = { m_rect.x + SLIDER_ARROW_WIDTH + track * frac, m_rect.y, SLIDER_THUMB_WIDTH, m_rect.h };
	UIRect left = { m_rect.x, m_rect.y, SLIDER_ARROW_WIDTH, m_rect.h };
	UIRect right = { m_rect.x + m_rect.w - SLIDER_ARROW_WIDTH, m_rect.y, SLIDER_ARROW_WIDTH, m_rect.h };

	if ( m_barShader )
	{
		UI_DrawPic( bar, m_barShader, false, picAlpha );
	}
	UI_DrawPic( thumb, m_part == PART_THUMB ? m_thumbPressedShader : m_thumbShader, false, picAlpha );
	UI_DrawPic( left, m_part == PART_LEFT ? m_leftPressedShader : m_leftShader, false, picAlpha );
	UI_DrawPic( right, m_part == PART_RIGHT ? m_rightPressedShader : m_rightShader, false, picAlpha );
}

/*
==============================================================================
UIListBox
==============================================================================
*/

UIListBox::UIListBox()
	: UIWidget( "List" )
{
	m_prevShader = UI_RegisterShader( "ui/control/hslider_prev" );
	m_nextShader = UI_RegisterShader( "ui/control/hslider_next" );
}

bool UIListBox::Command( const std::string &keyword, const UIArgs &args )
{
	if ( !_stricmp( keyword.c_str(), "additem" ) )
	{
		// additem <value> [text]: without a text the value is shown
		if ( !args.empty() )
		{
			m_items.push_back( { args[0], args.size() > 1 ? ArgsFrom( args, 1 ) : args[0] } );
		}
		return true;
	}
	return UIWidget::Command( keyword, args );
}

const std::vector<std::pair<std::string, std::string>> *UI_LNDItems( const std::string &cvar )
{
	static const std::vector<std::pair<std::string, std::string>> drivers =
	{
		{ "software", "Software" },
		{ "openal", "OpenAL" },
	};

	if ( !_stricmp( cvar.c_str(), "s_milesdriver" ) )
	{
		return &drivers;
	}
	return nullptr;
}

const std::vector<std::pair<std::string, std::string>> &UIListBox::Items( void )
{
	const std::vector<std::pair<std::string, std::string>> *lnditems = UI_LNDItems( m_linkCvar );
	if ( lnditems )
	{
		return *lnditems;
	}

	// the menus' additem lines for r_mode carry Alice's mode numbers;
	// engine numbers its modes from the display's own list
	if ( _stricmp( m_linkCvar.c_str(), "r_mode" ) )
	{
		return m_items;
	}

	if ( m_modes.empty() )
	{
		int width, height;
		for ( int mode = 0; uii.Vid_GetModeInfo( mode, &width, &height ); mode++ )
		{
			if ( !uii.Vid_ModeListed( mode ) )
			{
				continue; // another refresh rate's only
			}
			char text[32];
			snprintf( text, sizeof( text ), "%d x %d", width, height );
			m_modes.push_back( { std::to_string( mode ), text } );
		}
	}
	return m_modes;
}

int UIListBox::CurrentItem( void )
{
	const auto &items = Items();
	std::string value = UI_CvarValue( m_linkCvar );

	for ( size_t i = 0; i < items.size(); i++ )
	{
		if ( !_stricmp( items[i].first.c_str(), value.c_str() ) )
		{
			return (int)i;
		}
	}
	// "22" and "22.000000" are the same item
	for ( size_t i = 0; i < items.size(); i++ )
	{
		char *end;
		double itemValue = strtod( items[i].first.c_str(), &end );
		if ( *end == 0 && !value.empty() && itemValue == atof( value.c_str() ) )
		{
			return (int)i;
		}
	}
	// a cvar nothing has created yet (VorpalFix's vf_language) is at the
	// first item, as the game would have registered it
	if ( value.empty() && !items.empty() )
	{
		return 0;
	}
	return -1;
}

void UIListBox::Step( int direction )
{
	const auto &items = Items();
	int count = (int)items.size();

	if ( !count || m_linkCvar.empty() )
	{
		return;
	}

	int index = CurrentItem();
	index = index < 0 ? 0 : ( index + direction + count ) % count;
	UI_SetCvar( m_linkCvar, items[index].first );
	UIWidget::Activate(); // clicksound, stuffcommand
}

void UIListBox::Activate( void )
{
	Step( 1 );
}

void UIListBox::MouseReleased( float x, float y, bool inside )
{
	(void)y;
	if ( inside )
	{
		Step( x < m_rect.x + m_rect.w * 0.5f ? -1 : 1 );
	}
}

bool UIListBox::KeyEvent( int key )
{
	if ( IsLeftKey( key ) )
	{
		Step( -1 );
		return true;
	}
	if ( IsRightKey( key ) )
	{
		Step( 1 );
		return true;
	}
	return false;
}

void UIListBox::Draw( float alpha )
{
	const auto &items = Items();
	int index = CurrentItem();
	std::string text = index >= 0 ? items[index].second : UI_CvarValue( m_linkCvar );

	DrawText( text, m_fgColor, m_fgColor.a * alpha, 0.0f, 0.0f );

	// the arrows show that the value steps; Alice's multi-row list box
	// has a scrollbar instead
	if ( items.size() > 1 )
	{
		float size = m_rect.h < SLIDER_ARROW_WIDTH ? m_rect.h : SLIDER_ARROW_WIDTH;
		float y = m_rect.y + ( m_rect.h - size ) * 0.5f;
		UI_DrawPic( { m_rect.x, y, size, size }, m_prevShader, false, m_fgColor.a * alpha );
		UI_DrawPic( { m_rect.x + m_rect.w - size, y, size, size }, m_nextShader, false, m_fgColor.a * alpha );
	}
}

/*
==============================================================================
UIField
==============================================================================
*/

void UIField::Activate( void )
{
	if ( !IsShown() || m_linkCvar.empty() )
	{
		return;
	}
	m_editing = true;
	m_buffer = UI_CvarValue( m_linkCvar );
}

bool UIField::KeyEvent( int key )
{
	if ( !m_editing )
	{
		return false;
	}

	switch ( key )
	{
	case K_ENTER:
	case K_KP_ENTER:
		m_editing = false;
		UI_SetCvar( m_linkCvar, m_buffer );
		UIWidget::Activate();
		return true;

	case K_BACKSPACE:
		if ( !m_buffer.empty() )
		{
			m_buffer.pop_back();
		}
		return true;

	default:
		// printable keys come back as characters; keep them from keycommands
		return key >= 32 && key < 127;
	}
}

bool UIField::CharEvent( int ch )
{
	if ( !m_editing || ch < 32 || ch >= 127 )
	{
		return false;
	}
	if ( m_buffer.size() < 255 )
	{
		m_buffer += (char)ch;
	}
	return true;
}

void UIField::Draw( float alpha )
{
	if ( m_editing && !m_hovered )
	{
		m_editing = false; // the selection moved on: the edit is dropped
	}

	std::string text;
	if ( m_editing )
	{
		text = m_buffer;
		if ( ( ui.realtime / 250 ) & 1 )
		{
			text += '_';
		}
	}
	else
	{
		text = DisplayText();
	}
	DrawText( text, m_fgColor, m_fgColor.a * alpha, 0.0f, 0.0f );
}
