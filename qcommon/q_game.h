/*
=============================================================================
This file is part of hazardkdrive, based on the Quake III Arena and openmohaa
source code which were released under the GNU General Public License,
version 2 or later (see COPYING.txt).
=============================================================================
*/

/*
 * q_game.h -- which game the engine runs
 *
 * Chosen once at startup by com_game (fakk or alice) and fixed after that;
 * Com_TargetGame() gives it to the engine, and uilib's Init gets it as an
 * argument. Plain C with no other includes, so uilib can use it without the
 * engine's headers.
 */
#ifndef Q_GAME_H
#define Q_GAME_H

typedef enum
{
	GAME_NONE,  /* only before startup has read com_game */
	GAME_FAKK,  /* Heavy Metal: FAKK2 */
	GAME_ALICE  /* American McGee's Alice */
} gameType_t;

#endif /* Q_GAME_H */
