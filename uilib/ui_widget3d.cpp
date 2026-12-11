/*
 * ui_widget3d.cpp -- UIAlice3D, the Alice in the controls menu's mirror
 *
 * Alice's UIAlice3D (ref: 0b80d055) is a UIWidget3D the bind list sets up:
 * models/alice.tik, half-size, idle_base_01.
 * Hovering a bind row plays the row's animation, turned by its rotation
 * (binditem "Name" command anim loop rotation). A finished animation that does
 * not loop goes back to idle_stand_rocktoes, looping.
 *
 * Alice looks at the cursor (a controller on "Bip01 Head"), blinks (the
 * "material1" surface hidden 4 frames in 100), and is lit by a slow pulsing
 * light and a lightning light that rolls thunder when it flashes.
 */
#include "ui_local.h"
#include "ui_widget.h"

#include <math.h>
#include <string.h>

static const char *const ALICE3D_IDLE = "idle_stand_rocktoes"; // Alice's idle table has one entry (ref: 140b5e78)

bool UIAlice3D::Command( const std::string &keyword, const UIArgs &args )
{
	if ( !_stricmp( keyword.c_str(), "setanim" ) )
	{
		// the event starts it once, unturned (ref: 7d7e510a)
		if ( !args.empty() )
		{
			SetAnim( args[0], false, 0.0f );
		}
		return true;
	}
	if ( !_stricmp( keyword.c_str(), "settitlebar" ) )
	{
		return true; // a shader for the title bar, which Alice's menus do not draw
	}
	return UIWidget::Command( keyword, args );
}

/* UIAlice3D::SetAnim (ref: cc5ed759) */
void UIAlice3D::SetAnim( const std::string &anim, bool loop, float rotation )
{
	m_anim = anim;
	m_loop = loop;
	m_frame = 0.0f;
	m_numFrames = -1;
	m_oldRotation = m_rotation;
	m_rotation = rotation;
	m_blend = 0.0f;
}

void UIAlice3D::Draw( float alpha )
{
	(void)alpha;

	int now = ui.realtime;
	int frametime = m_lastTime < 0 ? 0 : now - m_lastTime;
	m_lastTime = now;
	if ( frametime < 0 || frametime > 200 )
	{
		frametime = 0;
	}

	if ( !m_model )
	{
		m_model = UI_RegisterModel( "models/alice.tik" );
		if ( !m_model )
		{
			return;
		}
	}
	if ( m_numFrames < 0 )
	{
		m_numFrames = uii.Model_AnimFrames( m_model, m_anim.c_str() );
	}

	// frames run at 20 a second
	m_frame += frametime / 1000.0f * 20.0f;
	if ( m_frame >= (float)m_numFrames )
	{
		if ( m_loop )
		{
			m_frame = 0.0f;
		}
		else
		{
			SetAnim( ALICE3D_IDLE, true, m_rotation );
			m_numFrames = uii.Model_AnimFrames( m_model, m_anim.c_str() );
		}
	}

	uiModelDraw_t draw;
	UI_ModelView( 0.0f, 0.0f, 0, &draw );
	float center[3];
	UI_ModelCenter( m_model, 0.5f, center );

	float yaw = m_blend * m_rotation + 180.0f + ( 1.0f - m_blend ) * m_oldRotation;
	draw.angles[1] = yaw;

	// Alice's engine adds (0, -29, -43) in view space: she stands right of centre, in the mirror
	draw.origin[0] = center[0];
	draw.origin[1] = center[1] - 29.0f;
	draw.origin[2] = center[2] - 43.0f;

	draw.model = m_model;
	draw.anim = m_anim.c_str();
	int whole = (int)m_frame;
	draw.frame = whole;
	draw.oldFrame = whole - 1 < 1 ? 0 : whole - 1;
	draw.backlerp = 1.0f - ( m_frame - whole );

	// the head turns toward the cursor
	draw.boneName = "Bip01 Head";
	draw.boneAngles[0] = ( ( 1.0f - (float)ui.mouseY / ui.vidHeight ) - 0.5f ) * -45.0f;
	draw.boneAngles[1] = ( ( 1.0f - (float)ui.mouseX / ui.vidWidth ) - 0.2f ) * -45.0f;

	// blinks
	if ( ++m_blinkCounter > 100 )
	{
		m_blinkCounter = 0;
	}
	if ( m_blinkCounter % 100 < 4 )
	{
		draw.hiddenSurface = "material1";
	}

	// a light pulsing every 2 seconds, and lightning
	const float color[3] = { 0.972f, 0.972f, 0.824f };
	uiLight_t &steady = draw.lights[0];
	steady.origin[0] = center[0] + 250.0f;
	steady.origin[1] = center[1] - 300.0f;
	steady.origin[2] = center[2] - 200.0f;
	steady.intensity = sinf( now * 6.28318f / 1000.0f * 0.5f ) * 300.0f + 1000.0f;
	memcpy( steady.color, color, sizeof( color ) );

	float flash = uii.Rend_Noise( 0.0f, 0.0f, 0.0f, now / 1000.0f * 3.0f ) * 4000.0f;
	if ( flash > 2000.0f && m_thunderCooldown < 1 )
	{
		int sound = UI_RegisterSound( "sound/ui/thunder_" + std::to_string( m_thunderIndex + 1 ) + ".wav" );
		if ( sound )
		{
			uii.Snd_StartLocalSound( sound );
		}
		m_thunderCooldown = 5000;
		m_thunderIndex = ( m_thunderIndex + 1 ) % 3;
	}
	m_thunderCooldown -= frametime;

	uiLight_t &lightning = draw.lights[1];
	lightning.origin[0] = center[0] - 250.0f;
	lightning.origin[1] = center[1] + 300.0f;
	lightning.origin[2] = center[2] - 200.0f;
	lightning.intensity = flash > 0.0f ? flash : 0.0f; // Alice passed the negative half too
	memcpy( lightning.color, color, sizeof( color ) );
	draw.numLights = 2;

	uii.Model_Draw( &draw );
	UI_ClipToVirtualScreen( true ); // the scene reset the 2D window

	// a new rotation turns in over 250 ms
	if ( m_blend < 1.0f )
	{
		m_blend += frametime / 1000.0f * 20.0f * 0.2f;
		if ( m_blend > 1.0f )
		{
			m_blend = 1.0f;
		}
	}
}
