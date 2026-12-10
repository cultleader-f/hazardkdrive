/*
 * ui_widget.h -- the widgets that .urc menus are built from
 *
 * Every .urc keyword is a command on a widget: a resource's lines while the
 * file is loaded, `widgetcommand <name> <keyword> <args>` while the game runs.
 * UIWidget::Command takes the keywords of Alice's UIWidget response table
 * (uilib/alice_ui_events.txt lists every class's table); UILabel, UIButton and
 * UIMenu add their own. Any other resource type is loaded as a plain UIWidget, which
 * draws its colors and shaders but no text.
 *
 * Coordinates are in the 640x480 virtual screen; ui_draw.cpp maps them to the
 * real screen.
 */
#pragma once

#include <memory>
#include <string>
#include <vector>

typedef std::vector<std::string> UIArgs;

struct UIColor
{
	float r = 1.0f, g = 1.0f, b = 1.0f, a = 1.0f;
};

struct UIRect
{
	float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;

	bool Contains( float px, float py ) const
	{
		return px >= x && px < x + w && py >= y && py < y + h;
	}
};

// fontjustify: Alice's numbering
enum
{
	UI_JUSTIFY_CENTER = 0,
	UI_JUSTIFY_LEFT   = 1, // or top
	UI_JUSTIFY_RIGHT  = 2  // or bottom
};

struct UIWaitCommand
{
	std::string command;
	int delay = 0;      // msec after triggerwait
	int fireTime = -1;  // realtime to run at, -1 when not triggered
};

struct UIKeyCommand
{
	int key;
	std::string command;
};

struct fontheader_t;
class UIMenu;

class UIWidget
{
public:
	explicit UIWidget( const char *className ) : m_className( className ) {}
	virtual ~UIWidget() = default;

	// runs one keyword; false if this class does not know it
	virtual bool Command( const std::string &keyword, const UIArgs &args );

	// draws the widget; parentAlpha is the menu's fade
	virtual void Display( float parentAlpha );

	// can be hovered, clicked or selected with the keyboard
	virtual bool IsInteractive( void ) const;

	// shown and enabled now (showcvar, showifalive, enable/disable, hide)
	bool IsShown( void ) const;

	void SetHovered( bool hovered, bool notify = true ); // notify: sound and mouseEnterCmd/mouseExitCmd
	void Activate( void );        // a click or Enter
	bool KeyCommand( int key );   // runs a keycommand bound to key
	void TriggerWait( void );     // starts the waitcommand timers
	void RunWaitCommands( int now );
	void OnMenuShown( int now );

	const std::string &ClassName( void ) const { return m_className; }
	const std::string &Name( void ) const { return m_name; }
	const std::string &GroupId( void ) const { return m_groupId; }
	int OrderNumber( void ) const { return m_orderNumber; }
	const UIRect &Rect( void ) const { return m_rect; }
	bool IsHovered( void ) const { return m_hovered; }
	void SetEnabled( bool enabled ) { m_enabled = enabled; }
	void SetAcceptAll( bool acceptAll ) { m_acceptAll = acceptAll; }

	UIMenu *m_menu = nullptr;

protected:
	// the widget's text: linkcvar's value (through linkstring) or the title
	std::string DisplayText( void ) const;
	// draws text inside m_rect (fontjustify) or at fontpos, with the shadow
	void DrawText( const std::string &text, const UIColor &color, float alpha, float offsetX, float offsetY );
	// the class part of Display: text for labels and buttons
	virtual void Draw( float alpha );
	// the menu's widgets, drawn over the menu's own background
	virtual void DrawChildren( float alpha ) { (void)alpha; }

	std::string m_className;
	std::string m_name;
	std::string m_title;
	UIRect      m_rect;
	UIColor     m_fgColor;
	UIColor     m_bgColor = { 0.0f, 0.0f, 0.0f, 0.0f };

	// shaders
	int         m_shader = 0;
	bool        m_tileShader = false;
	int         m_hoverShader = 0;
	int         m_staticShader = 0; // staticshader: drawn as an ordinary shader for now

	// font
	fontheader_t *m_font = nullptr;
	int         m_justifyH = UI_JUSTIFY_CENTER;
	int         m_justifyV = UI_JUSTIFY_CENTER;
	float       m_fontScale = 1.0f;
	float       m_fontAngle = 0.0f;
	float       m_fontSpacingX = 0.0f;
	float       m_fontSpacingY = 0.0f;
	float       m_fontPosX = -1.0f; // -1: justify inside the rect
	float       m_fontPosY = -1.0f;
	bool        m_dropShadow = false;

	// state
	bool        m_enabled = true;
	bool        m_hidden = false;
	bool        m_neverDraw = false;
	bool        m_noInput = false;
	bool        m_showIfAlive = false;
	bool        m_hovered = false;
	bool        m_acceptAll = false; // a resource type uilib does not draw yet: keywords are kept quiet
	float       m_alpha = 1.0f;
	float       m_fadeIn = 0.0f;    // seconds
	int         m_shownTime = 0;    // realtime when the menu was shown
	std::string m_showCvar;

	// commands and sounds
	std::string m_stuffCommand;
	std::string m_mouseEnterCmd;
	std::string m_mouseExitCmd;
	std::string m_clickSound;    // registered when first played
	std::string m_hoverSound;
	std::vector<UIWaitCommand> m_waitCommands;
	std::vector<UIKeyCommand>  m_keyCommands;

	// linkcvar and linkstring
	std::string m_linkCvar;
	std::vector<std::pair<std::string, std::string>> m_linkStrings; // value, text

	int         m_orderNumber = 0;
	std::string m_groupId;
	std::string m_highlightTextWidget;
};

class UILabel : public UIWidget
{
public:
	UILabel() : UIWidget( "Label" ) {}
	bool Command( const std::string &keyword, const UIArgs &args ) override;

protected:
	void Draw( float alpha ) override;
};

class UIButton : public UIWidget
{
public:
	UIButton() : UIWidget( "Button" ) {}
	bool IsInteractive( void ) const override;

protected:
	void Draw( float alpha ) override;
};

class UIMenu : public UIWidget
{
public:
	UIMenu( const std::string &name, float width, float height, float motionTime );

	bool Command( const std::string &keyword, const UIArgs &args ) override;
	void Display( float parentAlpha ) override;
	bool IsInteractive( void ) const override { return false; }
	void DrawChildren( float alpha ) override;

	void Show( void );
	void Hide( void );

	UIWidget *AddWidget( std::unique_ptr<UIWidget> widget );
	UIWidget *FindWidget( const std::string &name );

	// input: the cursor in virtual coordinates
	void MouseMoved( float x, float y );
	bool KeyDown( int key );
	void KeyUp( int key );

	// groups: groupid widgets
	void EnableGroup( const std::string &group, bool enable );
	void ActivateGroup( const std::string &group );

	bool IsFullscreen( void ) const { return m_fullscreen; }
	const UIColor &BgFill( void ) const { return m_bgFill; }
	bool HasBgFill( void ) const { return m_hasBgFill; }
	UIWidget *Selected( void ) const { return m_selected; }

private:
	void Select( UIWidget *widget );
	void StepSelection( int direction );
	UIWidget *WidgetAt( float x, float y );
	void LocalCursor( float *x, float *y );

	std::vector<std::unique_ptr<UIWidget>> m_widgets;
	bool        m_fullscreen = false;
	bool        m_hasBgFill = false;
	UIColor     m_bgFill = { 0.0f, 0.0f, 0.0f, 1.0f };
	std::string m_showCommand;
	std::string m_hideCommand;
	UIWidget   *m_selected = nullptr; // hovered or chosen with the keyboard
	UIWidget   *m_pressed = nullptr;  // under the cursor when mouse1 went down
	bool        m_keyboardSelect = false; // m_selected was chosen with the keys, not the cursor
	float       m_posX = 0.0f;        // align: the menu's corner in the virtual screen
	float       m_posY = 0.0f;
};

// makes the widget for a resource type; unknown types get a plain UIWidget
std::unique_ptr<UIWidget> UI_CreateWidget( const std::string &type );
