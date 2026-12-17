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

// direction: Alice's numbering (UIWidget +0x150)
enum
{
	UI_MOTION_NONE   = 0,
	UI_MOTION_LEFT   = 1,
	UI_MOTION_RIGHT  = 2,
	UI_MOTION_BOTTOM = 3,
	UI_MOTION_TOP    = 4,
	UI_MOTION_POINT  = 5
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

// FAKK2's UIVertScroll (ref: 92262db6): the scrollbar down a box's right
// edge, 16 wide, a 16-high arrow box at each end (marlett "5" and "6"), the
// thumb grey with a black border, at least 6 high, sized to the visible part.
// The arrows step an item, the track a page, the thumb drags; a held arrow or
// track repeats. Not a widget: the box that owns it places it each frame and
// passes it the mouse (MultiLineEdit, the FAKK2 load list)
class UIVertScroll
{
public:
	static constexpr float WIDTH = 16.0f;

	// the bar's rect, the items and how many fit; the top is kept in range
	void Place( const UIRect &rect, int numItems, int pageItems );
	int  Top( void ) const { return m_top; }
	void ScrollTo( int top );
	int  PageItems( void ) const { return m_page; }
	bool Scrolls( void ) const { return m_count > m_page; }
	const UIRect &Rect( void ) const { return m_rect; }

	void MousePressed( float x, float y ); // a press on the bar
	void MouseDragged( float x, float y );
	void MouseReleased( void ) { m_pressed = PRESS_NONE; }
	bool Dragging( void ) const { return m_pressed == PRESS_THUMB; }

	// the bar in the owner's colours; also repeats a held arrow or track
	void Draw( const UIColor &bg, const UIColor &fg, float alpha );

private:
	enum
	{
		PRESS_NONE,
		PRESS_UP,        // the arrows
		PRESS_DOWN,
		PRESS_PAGE_UP,   // the track above or below the thumb
		PRESS_PAGE_DOWN,
		PRESS_THUMB
	};

	void  Step( void );              // one step of the pressed arrow or track
	float TrackHeight( void ) const; // between the arrows
	UIRect ThumbRect( void ) const;
	void  DrawArrow( float y, const char *glyph, bool pressed, const UIColor &bg, const UIColor &fg, float alpha );

	UIRect m_rect;
	int   m_count = 0;
	int   m_page = 1;
	int   m_top = 0;
	int   m_pressed = PRESS_NONE;
	int   m_nextRepeat = 0;        // realtime of the pressed part's next step
	float m_dragOffset = 0.0f;     // the cursor below the thumb's top
	fontheader_t *m_marlett = nullptr; // the arrows' symbol font
	bool  m_marlettTried = false;
};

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
	// the arrows, Tab and the gamepad step through these
	virtual bool IsNavigable( void ) const { return IsInteractive(); }

	// shown and enabled now (showcvar, showifalive, enable/disable, hide)
	bool IsShown( void ) const;

	void SetHovered( bool hovered, bool notify = true ); // notify: sound and mouseEnterCmd/mouseExitCmd
	virtual void Activate( void ); // a click or Enter: clicksound and stuffcommand

	// input, in the menu's virtual coordinates; the widget under the cursor
	// when mouse1 went down gets the drag and the release
	virtual void MousePressed( float x, float y ) { (void)x; (void)y; }
	virtual void MouseDragged( float x, float y ) { (void)x; (void)y; }
	virtual void MouseReleased( float x, float y, bool inside );
	// the selected widget sees keys and characters before the menu
	virtual bool KeyEvent( int key ) { (void)key; return false; }
	virtual bool CharEvent( int ch ) { (void)ch; return false; }
	// while true, the selected widget gets every key first, Escape and the
	// mouse buttons included (the bind list waiting for a key)
	virtual bool CapturesKeys( void ) const { return false; }
	// while true, the pressed widget alone follows the cursor: the menu does
	// not hover the widgets under it (a pulldown's open popup)
	virtual bool CapturesMouse( void ) const { return false; }
	// drawn after every widget of the menu, over them (a pulldown's popup)
	virtual void DrawOverlay( void ) {}

	// linkcvar: the value saved when the menu is shown or ui_setcvars runs
	const std::string &LinkCvar( void ) const { return m_linkCvar; }
	void SaveCvar( void );
	void RestoreCvar( void );   // ui_restorecvars
	void ResetCvar( void );     // ui_resetcvars: the cvar's default
	void SetHighlighted( bool highlighted ) { m_highlighted = highlighted; }
	// a new image for a staticshader widget, put into its <staticN> slot as
	// Alice does, so a changed file is read again (the load menu's shots)
	void SetStaticImage( const std::string &image );

	bool KeyCommand( int key );   // runs a keycommand bound to key
	void TriggerWait( void );     // starts the waitcommand timers
	void RunWaitCommands( int now );
	virtual void OnMenuShown( int now );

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
	int         m_staticSlot = -1;  // its slot number, for SetStaticImage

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
	bool        m_highlighted = false; // another widget's highlighttextwidget, while it is selected
	bool        m_acceptAll = false; // a resource type uilib does not draw yet: keywords are kept quiet
	float       m_alpha = 1.0f;
	float       m_fadeIn = 0.0f;    // seconds
	bool        m_inverseAlpha = false; // fades out instead of in
	float       m_fadeOverlay = 0.0f;   // seconds: "fadeoverlay", a cover in the background colour fading out

	// motion (Alice's UIWidget +0x14C..+0x174): a slide in from a screen
	// edge or a point, and the fadein fade, both from m_motionStart
	int         m_direction = 0;        // UI_MOTION_*: "direction"
	int         m_motion = 0;           // the slide under way, or 0
	bool        m_motionOutward = false; // sliding (and fading) out
	bool        m_motionChain = false;  // resetmotion inout/outin: the other way after
	float       m_motionTime = 0.0f;    // seconds
	float       m_motionDelay = 0.0f;   // seconds: "motiondelay"
	float       m_motionStart = 0.0f;   // seconds of realtime
	float       m_fadeFrac = 1.0f;      // the fade's alpha
	float       m_pointX = 0.0f;        // from_point: the offset from home
	float       m_pointY = 0.0f;
	float       m_homeX = 0.0f;         // the rect's place, where a slide in ends
	float       m_homeY = 0.0f;
	void ResetMotion( bool outward );
	void UpdateMotion( int now );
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
	std::string m_savedValue;
	bool        m_hasSavedValue = false;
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
	// FAKK2's menus use buttons without a command as bars and frames
	// (loadsave.urc has four): the mouse may press them, the keys skip them
	bool IsNavigable( void ) const override { return UIWidget::IsInteractive(); }

protected:
	void Draw( float alpha ) override;
};

// FAKK2's UIFakkLabel (ref: 6b3e91d4): a label that shows the player's state.
//   playerstat <n>: stats[n] as text, or as a bar with statbar
//   maxplayerstat <n>: the bar's full value is stats[n] (else statbar's max - min)
//   statbar <horizontal|vertical> [min max], statbar_shader, statbar_tileshader,
//   and their _flash shaders, drawn over the bar fading out 750 ms after a change
//   itemstat <n>: the name of the item in activeItems[n]
//   invmodelrender <n>: the HUD model of the item in activeItems[n]
// (ui_fakklabel.cpp)
class UIFakkLabel : public UILabel
{
public:
	bool Command( const std::string &keyword, const UIArgs &args ) override;

protected:
	void Draw( float alpha ) override;

private:
	void DrawStatbar( float frac, float alpha );
	void DrawItemModel( void );

	enum { STATBAR_NONE, STATBAR_HORIZONTAL, STATBAR_VERTICAL };

	int   m_playerStat = -1;
	int   m_maxPlayerStat = -1;
	int   m_itemStat = -1;
	int   m_itemModelHand = -1;
	int   m_orientation = STATBAR_NONE;
	float m_min = -1.0f;
	float m_max = -1.0f;
	float m_lastFrac = 0.0f;
	int   m_changeTime = 0;
	int   m_barShader = 0;
	int   m_flashShader = 0;
	bool  m_barTile = false;
};

class UIMenu : public UIWidget
{
public:
	// direction: the header's slide (from_left, ..., or NONE), over motionTime seconds
	UIMenu( const std::string &name, float width, float height, const std::string &direction, float motionTime );

	bool Command( const std::string &keyword, const UIArgs &args ) override;
	void Display( float parentAlpha ) override;
	bool IsInteractive( void ) const override { return false; }
	void DrawChildren( float alpha ) override;

	void Show( void );   // slides in if the header gives a direction
	void Hide( void );

	// the HUD's menus: slides out (Hide follows when IsSlidOut), and keeps the
	// align sides on the real screen's edges instead of the 4:3 area's
	void SlideOut( void );
	bool IsSlidOut( void ) const { return m_slideOutward && !m_sliding; }
	void SetScreenAnchored( bool anchored ) { m_screenAnchored = anchored; }

	UIWidget *AddWidget( std::unique_ptr<UIWidget> widget );
	UIWidget *FindWidget( const std::string &name );

	// input: the cursor in virtual coordinates
	void MouseMoved( float x, float y );
	bool KeyDown( int key );
	void KeyUp( int key );

	void MouseButton( bool down );  // mouse1
	bool CharEvent( int ch ) override;

	// groups: groupid widgets
	void EnableGroup( const std::string &group, bool enable );
	void ActivateGroup( const std::string &group );
	const std::string &ActiveGroup( void ) const { return m_activeGroup; }

	// ui_setcvars, ui_restorecvars, ui_resetcvars: the linkcvar widgets of a
	// group, or of the whole menu if group is empty
	void SetCvars( const std::string &group );
	void RestoreCvars( const std::string &group );
	void ResetCvars( const std::string &group );
	// the restarts the linkcvar widgets' latched changes wait for
	void PendingRestarts( bool *video, bool *sound );

	bool IsFullscreen( void ) const { return m_fullscreen; }
	const UIColor &BgFill( void ) const { return m_bgFill; }
	bool HasBgFill( void ) const { return m_hasBgFill; }
	UIWidget *Selected( void ) const { return m_selected; }
	UIWidget *Pressed( void ) const { return m_pressed; } // while mouse1 is down
	bool SelectedCapturesKeys( void ) const { return m_selected && m_selected->CapturesKeys(); }
	void LocalCursor( float *x, float *y ); // the cursor in the menu's coordinates

private:
	void Select( UIWidget *widget );
	void StepSelection( int direction );
	UIWidget *WidgetAt( float x, float y );

	std::vector<std::unique_ptr<UIWidget>> m_widgets;
	bool        m_fullscreen = false;
	bool        m_hasBgFill = false;
	UIColor     m_bgFill = { 0.0f, 0.0f, 0.0f, 1.0f };
	std::string m_showCommand;
	std::string m_hideCommand;
	UIWidget   *m_selected = nullptr; // hovered or chosen with the keyboard
	UIWidget   *m_pressed = nullptr;  // under the cursor when mouse1 went down
	bool        m_keyboardSelect = false; // m_selected was chosen with the keys, not the cursor
	bool        m_mouseDown = false;
	std::string m_activeGroup;        // the last activategroup
	float       m_posX = 0.0f;        // align: the menu's corner in the virtual screen
	float       m_posY = 0.0f;

	// where the menu is drawn: the align corner, the real screen's edges if
	// anchored, plus the slide's offset
	void Origin( float *x, float *y );
	void StartSlide( bool outward );

	int         m_alignX = -1;        // -1 none, else UI_JUSTIFY_*
	int         m_alignY = -1;
	bool        m_screenAnchored = false;
	int         m_slideDir = UI_MOTION_NONE; // the header's direction
	float       m_slideTime = 0.0f;   // seconds
	float       m_slideStart = 0.0f;  // seconds of realtime
	bool        m_sliding = false;
	bool        m_slideOutward = false;
};

// CheckBox: linkcvar 0 or 1, checked_shader / unchecked_shader, checked_command / unchecked_command
// Alice's UIAutoScroll (ref: 88dfeae1): the credits' text and
// pictures, scrolling up
class UIAutoScroll : public UIWidget
{
public:
	UIAutoScroll() : UIWidget( "AutoScroll" ) {}
	bool Command( const std::string &keyword, const UIArgs &args ) override;

protected:
	void Draw( float alpha ) override;

private:
	struct Image
	{
		std::string shader;
		float x = 0.0f, line = 0.0f, w = 0.0f, h = 0.0f; // line: in lines from the top
		bool  fade = false; // faded at the rect's edges like the lines (not before the first line)
	};

	float LineHeight( void );

	std::vector<std::string> m_lines;
	std::vector<Image>       m_images;
	float m_scroll = 0.0f;   // the first line's y in the rect (+0x1EC)
	float m_speed = 0.2f;    // lines per second (+0x1F0)
	bool  m_forceScissor = false;
	int   m_lastTime = -1;
};

class UICheckBox : public UIWidget
{
public:
	UICheckBox() : UIWidget( "CheckBox" ) {}
	bool Command( const std::string &keyword, const UIArgs &args ) override;
	bool IsInteractive( void ) const override { return !m_noInput; }
	void Activate( void ) override;

protected:
	void Draw( float alpha ) override;

private:
	bool IsChecked( void ) const;

	bool        m_checked = false; // without a linkcvar
	int         m_checkedShader = 0;
	int         m_uncheckedShader = 0;
	std::string m_checkedCommand;
	std::string m_uncheckedCommand;
};

// Slider: arrows at both ends, a bar and a thumb, Alice's layout (ref: 00c3e50d)
class UISlider : public UIWidget
{
public:
	UISlider();
	bool Command( const std::string &keyword, const UIArgs &args ) override;
	bool IsInteractive( void ) const override { return !m_noInput; }
	void Activate( void ) override {}
	void MousePressed( float x, float y ) override;
	void MouseDragged( float x, float y ) override;
	void MouseReleased( float x, float y, bool inside ) override;
	bool KeyEvent( int key ) override;

protected:
	void Draw( float alpha ) override;

private:
	enum part_t { PART_NONE, PART_LEFT, PART_RIGHT, PART_THUMB };

	float Value( void ) const;
	void SetValue( float value );
	void SetValueAt( float x );

	float  m_min = 0.0f;
	float  m_max = 100.0f;
	float  m_step = 1.0f;
	bool   m_integer = false;
	float  m_value = 0.0f; // without a linkcvar
	part_t m_part = PART_NONE;

	int m_leftShader, m_leftPressedShader;
	int m_rightShader, m_rightPressedShader;
	int m_thumbShader, m_thumbPressedShader;
	int m_barShader;
};

// menu fixes: for a cvar whose items the original menus list for
// the original engine, the items we have (value, text); nullptr for the
// others. s_milesdriver: the originals list Miles providers (FAKK2: Software,
// EAX, EAX2, A3D; Alice: miles, dolby, a3d, a3d2, eax, eax2); we have
// software and openal.
const std::vector<std::pair<std::string, std::string>> *UI_LNDItems( const std::string &cvar );

// List (Alice's UIListBox): one row showing the linkcvar's item; the
// arrows, a click on either half or Enter step through the items. r_mode
// lists the display's resolutions when the menu gives no items.
class UIListBox : public UIWidget
{
public:
	UIListBox();
	bool Command( const std::string &keyword, const UIArgs &args ) override;
	bool IsInteractive( void ) const override { return !m_noInput; }
	void Activate( void ) override;
	void MouseReleased( float x, float y, bool inside ) override;
	bool KeyEvent( int key ) override;

protected:
	void Draw( float alpha ) override;

private:
	const std::vector<std::pair<std::string, std::string>> &Items( void );
	int CurrentItem( void );
	void Step( int direction );

	std::vector<std::pair<std::string, std::string>> m_items; // value, text
	std::vector<std::pair<std::string, std::string>> m_modes; // r_mode's resolutions
	int m_prevShader, m_nextShader;
};

// Field: a line of text for its linkcvar; Enter starts and ends editing
class UIField : public UIWidget
{
public:
	UIField() : UIWidget( "Field" ) {}
	bool IsInteractive( void ) const override { return !m_noInput; }
	void Activate( void ) override;
	bool KeyEvent( int key ) override;
	bool CharEvent( int ch ) override;

protected:
	void Draw( float alpha ) override;

private:
	bool        m_editing = false;
	std::string m_buffer;
};

// FAKK2's PulldownMenuContainer (ref: c204bcd6): named menus on a bar, each
// with a popup of entries that opens while mouse1 is held on it; releasing
// over an entry runs its command (ui_pulldown.cpp)
class UIPulldownMenuContainer : public UIWidget
{
public:
	UIPulldownMenuContainer();
	bool Command( const std::string &keyword, const UIArgs &args ) override;
	bool IsInteractive( void ) const override { return !m_noInput; }
	void Activate( void ) override {}
	void MousePressed( float x, float y ) override;
	void MouseDragged( float x, float y ) override;
	void MouseReleased( float x, float y, bool inside ) override;
	bool KeyEvent( int key ) override;
	bool CapturesMouse( void ) const override { return m_open >= 0; }
	void DrawOverlay( void ) override;

protected:
	void Draw( float alpha ) override;

private:
	enum { ENTRY_NONE, ENTRY_COMMAND, ENTRY_SEPARATOR };

	struct Entry
	{
		std::string title;
		int type = ENTRY_NONE;
		std::string data; // the command
		int mode = -1;    // a resolution entry's r_mode
	};

	struct Pulldown
	{
		std::string title;
		int shader = 0;
		int selShader = 0;
		bool modeList = false; // its entries set r_mode: listed from the display instead
		bool driverList = false; // its entries set s_milesdriver: our drivers instead
		std::vector<Entry> entries;
		UIColor fg, bg, highlightFg, highlightBg; // the popup's
	};

	Pulldown *FindPulldown( const std::string &title, bool create );
	fontheader_t *PopupFont( void );
	fontheader_t *BarFont( void );
	void  ItemSize( const Pulldown &pulldown, float *w, float *h );
	float BarHeight( void );
	int   PulldownAt( float x, float y, float *itemX, float *itemW ); // the menu under a point, or -1
	float EntryHeight( const Entry &entry );
	int   EntryAt( float x, float y ); // the open popup's entry under a point, or -1
	void  OpenPopup( int index, float itemX, float itemW );
	void  ClosePopup( void );
	void  ListModes( Pulldown &pulldown );
	float ListTop( void ) const;     // the entries' area in the popup, inside the arrows
	float ListBottom( void ) const;
	int   VisibleEnd( void );        // one past the last entry shown
	int   MaxScroll( void );
	void  ScrollBy( int steps );
	void  AutoScroll( void );        // steps while the cursor is on an arrow

	std::vector<Pulldown> m_pulldowns;
	int    m_open = -1;          // the menu whose popup is open
	int    m_selectedEntry = -1; // its entry under the cursor
	int    m_scroll = 0;         // the first entry shown
	bool   m_scrolls = false;    // cut to the screen's height: arrows and scrolling
	int    m_lastScrollTime = 0;
	UIRect m_popup;              // the popup, in the menu's coordinates
	float  m_drawAlpha = 0.0f;   // the alpha the bar was last drawn with
	UIColor m_barHighlightFg = { 1.0f, 1.0f, 1.0f, 1.0f };
	UIColor m_barHighlightBg = { 0.0f, 0.0f, 0.0f, 1.0f };
	fontheader_t *m_popupFont = nullptr;
	bool   m_popupFontTried = false;
};

// MultiLineEdit (FAKK2's UIMultiLineEdit with its UIVertScroll; ref: 92262db6):
// a box of text lines with a scrollbar on the right. FAKK2 uses it once, read
// only ("edit 0"), for ui/gfxinfo.urc's driver details (linkcvar r_gfxinfo).
// It shows the linked cvar and follows it as it changes (ui_mledit.cpp)
class UIMultiLineEdit : public UIWidget
{
public:
	UIMultiLineEdit() : UIWidget( "MultiLineEdit" ) {}
	bool Command( const std::string &keyword, const UIArgs &args ) override;
	bool IsInteractive( void ) const override { return !m_noInput; }
	void Activate( void ) override {}
	void MousePressed( float x, float y ) override;
	void MouseDragged( float x, float y ) override;
	void MouseReleased( float x, float y, bool inside ) override;
	bool KeyEvent( int key ) override;
	bool CapturesMouse( void ) const override { return m_scroll.Dragging(); }

protected:
	void Draw( float alpha ) override;

private:
	void  SetData( const std::string &data ); // the lines of a text
	fontheader_t *Font( void ) const;
	float LineHeight( void ) const;
	int   PageLines( void ) const;   // the whole lines that fit
	void  PlaceScroll( void );       // the bar on the right edge, for the lines

	std::vector<std::string> m_lines;
	std::string m_data;            // the text the lines came from
	UIVertScroll m_scroll;         // its top is the first line shown
	bool  m_edit = true;           // "edit": we show text only either way
};

// FakkLoadGameClass, ui/loadsave.urc's save list (ui_loadsave.cpp). The two
// games' classes share the name and nothing else:
// - Alice's UIFAKKLoadGameClass (ref: 2346a78c) is an invisible controller.
//   It lists the saves six to a page and fills the menu's LoadSaveShotN,
//   LoadButtonN, BigSaveShot, MapName, DateTime and PageNum widgets.
// - FAKK2's (ref: 7c3e91a2) is the list itself, a UIListCtrl: the columns
//   Location, Elapsed Time and Date & Time, a row per save, the newest first,
//   and the selected save's screenshot in the menu's LoadSaveShot.
// loadgame, savegame and removegame act on the selected save in both.
class UILoadGame : public UIWidget
{
public:
	UILoadGame() : UIWidget( "FakkLoadGameClass" ) {}
	bool Command( const std::string &keyword, const UIArgs &args ) override;
	bool IsInteractive( void ) const override;
	void OnMenuShown( int now ) override;
	void MousePressed( float x, float y ) override;
	void MouseDragged( float x, float y ) override;
	void MouseReleased( float x, float y, bool inside ) override;
	bool KeyEvent( int key ) override;
	bool CapturesMouse( void ) const override { return m_scroll.Dragging() || m_sizeColumn >= 0; }

protected:
	void Draw( float alpha ) override;

private:
	struct Save
	{
		std::string name;  // the save/ folder
		std::string map;
		std::string date;  // meta.txt's third line, empty for older saves
		std::string shot;  // save/<name>/shot.tga, or empty
		std::string level; // the level's name, the fifth line; the map for older saves
		int elapsed = 0;   // the server time of the save, in seconds
		long long time = 0; // when it was saved: the sixth line, or the date
	};

	// Alice
	void Refresh( bool quicksave = false ); // reads the save folder (ref: 10ab8880)
	void SelectNewest( void ); // the last page and item (ref: a66dee75)
	void Update( void );      // fills the menu's widgets (ref: b5df32a8)
	int  Selected( void ) const; // index into m_saves, or -1
	void SetWidget( const char *name, const char *keyword, const UIArgs &args );

	// FAKK2's list
	struct Column
	{
		const char *title;
		float width;
		bool numeric;
		bool reverse;
	};
	bool IsList( void ) const;
	bool ListCommand( const std::string &keyword, const UIArgs &args );
	void RefreshList( void );        // reads the saves, newest first, the first selected
	void SortList( int column );
	void SelectRow( int row );       // 1-based, as in the original; shows its shot
	void ShowRow( int row );         // scrolls it into view
	void UpdateShot( void );         // the selected save's shot in LoadSaveShot
	std::string CellText( const Save &save, int column ) const;
	fontheader_t *ListFont( void ) const;
	float RowHeight( void ) const;
	float HeaderHeight( void ) const;
	void PlaceScroll( void );
	void InitColumns( void );

	std::vector<Save> m_saves;
	int m_page = 0;
	int m_tab = 0; // 0..5 on the page

	std::vector<Column> m_columns;
	int   m_current = 0;       // the selected row, 1-based; 0 for none
	int   m_sortColumn = 2;
	int   m_sizeColumn = -1;   // the column whose right edge is dragged
	float m_sizeLeft = 0.0f;   // that column's left edge
	int   m_clickTime = 0;     // the last row click, for a double click
	int   m_clickRow = 0;
	float m_clickX = 0.0f, m_clickY = 0.0f;
	UIVertScroll m_scroll;

	// a delete asks to be confirmed: the first marks the row, a second on it
	// within DELETE_CONFIRM_TIME removes the save
	void RemoveGame( bool fromKey );
	bool DeleteMarked( void ) const;
	int  m_deleteRow = 0;      // the row marked, 1-based; 0 for none
	int  m_deleteTime = 0;
	std::string m_deletePrompt;
};

// FakkBindList (Alice's UIFakkBindList; ref: 8fa05144): the
// key bindings from the "filename" script (bind_pc.scr): binditem rows of a
// name and a command with the keys bound to it. A click or Enter waits for a
// key; Escape cancels, Backspace or Delete clears the row's keys
// (ui_bindlist.cpp)
class UIBindList : public UIWidget
{
public:
	UIBindList() : UIWidget( "FakkBindList" ) {}
	bool Command( const std::string &keyword, const UIArgs &args ) override;
	bool IsInteractive( void ) const override { return !m_noInput; }
	void MouseReleased( float x, float y, bool inside ) override;
	bool KeyEvent( int key ) override;
	bool CapturesKeys( void ) const override { return m_waiting; }

protected:
	void Draw( float alpha ) override;

private:
	struct Item
	{
		std::string name;
		std::string command;
		std::string anim;     // played by the mirror's alice3d while highlighted
		bool loop = false;
		float rotation = 0.0f;
		int keys[2] = { -1, -1 }; // the primary and alternate keys (FAKK2's columns), -1 for none
	};

	void SetHighlight( int row ); // plays the row's animation on alice3d

	void LoadFile( const std::string &filename );
	int  RowAt( float x, float y ) const; // item index under a point, or -1
	int  VisibleRows( void ) const;
	float HeaderHeight( void ) const;   // the title row, when the script names headers
	bool AlternateShown( void ) const;  // the alternate key column fits in the rect
	void Scroll( int rows );
	void MoveHighlight( int direction );
	void KeysFor( const std::string &command, int keys[2] ) const;
	void SyncKeys( Item &item ) const; // the row's key slots after the bindings changed
	void KeyColumns( float *keyX, float *keyW, float *altX, float *altW ) const;
	int  ColumnAt( float x ) const;     // 0 primary, 1 alternate
	void Bind( int key );
	void BindColumn( int key );         // FAKK2's: into the chosen column
	void PlaySound( const std::string &name );

	std::vector<Item> m_items;
	int   m_highlight = -1; // the row under the cursor or chosen with the keys
	int   m_top = 0;        // the first visible row
	bool  m_waiting = false; // the highlighted row waits for a key
	int   m_column = 0;      // with the alternate column: 0 primary, 1 alternate
	float m_cursorX = -1.0f, m_cursorY = -1.0f; // where the mouse last chose the cell

	float m_commandWidth = 145.0f;
	float m_rowHeight = 22.0f;
	float m_fillWidth = 16.0f;
	float m_keyWidth = 68.0f;
	float m_altKeyWidth = 0.0f;
	int   m_fillShader = 0;
	struct Header
	{
		std::string title;
		int shader = 0;
	};
	std::vector<Header> m_headers; // the columns' titles: action, primary, alternate
	UIColor m_titleFg = { 1.0f, 1.0f, 1.0f, 1.0f }, m_titleBg = { 0.0f, 0.0f, 0.0f, 0.0f };

	UIColor m_inactiveFg = { 0.0f, 0.0f, 0.0f, 1.0f }, m_inactiveBg = { 0.0f, 0.0f, 0.0f, 0.0f };
	UIColor m_highlightFg = { 1.0f, 1.0f, 1.0f, 1.0f }, m_highlightBg = { 0.0f, 0.0f, 0.0f, 0.0f };
	UIColor m_activeFg = { 1.0f, 1.0f, 1.0f, 1.0f }, m_activeBg = { 0.0f, 0.0f, 0.0f, 0.0f };
	UIColor m_activeBorder = { 0.0f, 0.0f, 0.0f, 1.0f };
	std::string m_changeSound, m_activeSound, m_enterSound;
};

// Alice3D: the Alice in the controls menu's mirror (ui_widget3d.cpp)
class UIAlice3D : public UIWidget
{
public:
	UIAlice3D() : UIWidget( "Alice3D" ) {}
	bool Command( const std::string &keyword, const UIArgs &args ) override;
	bool IsInteractive( void ) const override { return false; }
	// plays an animation, once or looping, turned by rotation degrees
	void SetAnim( const std::string &anim, bool loop, float rotation );

protected:
	void Draw( float alpha ) override;

private:
	int   m_model = 0;
	std::string m_anim = "idle_base_01";
	bool  m_loop = false;
	int   m_numFrames = -1;     // -1: not looked up yet
	float m_frame = 0.0f;       // frames, 20 a second
	float m_rotation = 0.0f;
	float m_oldRotation = 0.0f;
	float m_blend = 1.0f;       // from the old rotation to the new
	int   m_lastTime = -1;
	int   m_thunderCooldown = 0; // msec
	int   m_thunderIndex = 0;
	int   m_blinkCounter = 0;
};

// makes the widget for a resource type; unknown types get a plain UIWidget
std::unique_ptr<UIWidget> UI_CreateWidget( const std::string &type );
