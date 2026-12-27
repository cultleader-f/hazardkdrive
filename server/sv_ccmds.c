/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.

This file is part of Quake III Arena source code.

Quake III Arena source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Quake III Arena source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Foobar; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/

#include "server.h"

/*
===============================================================================

OPERATOR CONSOLE ONLY COMMANDS

These commands can only be entered from stdin or by a remote operator datagram
===============================================================================
*/


/*
==================
SV_GetPlayerByName

Returns the player with name from Cmd_Argv(1)
==================
*/
static client_t *SV_GetPlayerByName( void )
{
	client_t *cl;
	int      i;
	char     *s;
	char     cleanName[64];

	// make sure server is running
	if( !com_sv_running->integer )
	{
		return NULL;
	}

	if( Cmd_Argc() < 2 )
	{
		Com_Printf( "No player specified.\n" );
		return NULL;
	}

	s = Cmd_Argv( 1 );

	// check for a name match
	for( i = 0, cl = svs.clients; i < sv_maxclients->integer; i++, cl++ )
	{
		if( !cl->state )
		{
			continue;
		}
		if( !Q_stricmp( cl->name, s ))
		{
			return cl;
		}

		Q_strncpyz( cleanName, cl->name, sizeof( cleanName ));
		Q_CleanStr( cleanName );
		if( !Q_stricmp( cleanName, s ))
		{
			return cl;
		}
	}

	Com_Printf( "Player %s is not on the server\n", s );

	return NULL;
}

/*
==================
SV_GetPlayerByNum

Returns the player with idnum from Cmd_Argv(1)
==================
*/
static client_t *SV_GetPlayerByNum( void )
{
	client_t *cl;
	int      i;
	int      idnum;
	char     *s;

	// make sure server is running
	if( !com_sv_running->integer )
	{
		return NULL;
	}

	if( Cmd_Argc() < 2 )
	{
		Com_Printf( "No player specified.\n" );
		return NULL;
	}

	s = Cmd_Argv( 1 );

	for( i = 0; s[i]; i++ )
	{
		if( s[i] < '0' || s[i] > '9' )
		{
			Com_Printf( "Bad slot number: %s\n", s );
			return NULL;
		}
	}
	idnum = atoi( s );
	if( idnum < 0 || idnum >= sv_maxclients->integer )
	{
		Com_Printf( "Bad client slot: %i\n", idnum );
		return NULL;
	}

	cl = &svs.clients[idnum];
	if( !cl->state )
	{
		Com_Printf( "Client %i is not active\n", idnum );
		return NULL;
	}
	return cl;

	return NULL;
}

// =========================================================


// what the player brought into the level: the inventory, the health and the game's
// variables. gamemap writes it, map removes it, each save keeps a copy and
// map_restart reads it again (ref: c81f5e37)
#define PERSISTANT_FILE "save/current/persistant.sav"

/*
==================
SV_CopyPersistant

Without a source file the old destination is removed, so it can't be read later
==================
*/
static void SV_CopyPersistant( const char *from, const char *to )
{
	void *data = NULL;
	int  length = FS_ReadFile( from, &data );

	if( length > 0 && data )
	{
		FS_WriteFile( to, data, length );
	}
	else
	{
		FS_HomeRemove( to );
	}
	if( data )
	{
		FS_FreeFile( data );
	}
}

/*
==================
SV_Map_f

Restart the server on a different map
==================
*/
static void SV_Map_f( void )
{
	char     *cmd;
	char     *map;
	qboolean killBots, cheat;
	char     expanded[MAX_QPATH];
	char     mapname[MAX_QPATH];
	char     bspname[MAX_QPATH];
	const char *spawnpos;

	map = Cmd_Argv( 1 );
	if( !map || !map[0] )
	{
		return;
	}

	/* FAKK2 gamemap/changelevel passes "mapname$spawnpoint"; strip $spawnpoint
	 * when checking maps/<bsp>.bsp on disk, but preserve it for SV_SpawnServer. */
	spawnpos = strchr( map, '$' );
	if ( spawnpos )
	{
		int len = (int)( spawnpos - map );
		if ( len >= (int)sizeof( bspname ) ) len = (int)sizeof( bspname ) - 1;
		Com_Memcpy( bspname, map, len );
		bspname[len] = '\0';
	}
	else
	{
		Q_strncpyz( bspname, map, sizeof( bspname ) );
	}

	// make sure the level exists before trying to change, so that
	// a typo at the server console won't end the game
	Com_sprintf( expanded, sizeof( expanded ), "maps/%s.bsp", bspname );
	if( FS_ReadFile( expanded, NULL ) == -1 )
	{
		Com_Printf( "Can't find map %s\n", expanded );
		return;
	}

	// force latched values to get set
	Cvar_Get( "g_gametype", "0", CVAR_SERVERINFO | CVAR_USERINFO | CVAR_LATCH );

	cmd = Cmd_Argv( 0 );
	if( !Q_stricmp( cmd, "gamemap" ) )
	{
		cheat = ( Cvar_VariableIntegerValue( "sv_cheats" ) != 0 );
		killBots = qtrue;
	}
	else if( Q_stricmpn( cmd, "sp", 2 ) == 0 )
	{
		Cvar_SetValue( "g_gametype", GT_SINGLE_PLAYER );
		Cvar_SetValue( "g_doWarmup", 0 );
		// may not set sv_maxclients directly, always set latched
		Cvar_SetLatched( "sv_maxclients", "1" );
		cmd += 2;
		cheat = qfalse;
		killBots = qtrue;
	}
	else
	{
		if( !Q_stricmp( cmd, "devmap" ) || !Q_stricmp( cmd, "spdevmap" ))
		{
			cheat = qtrue;
			killBots = qtrue;
		}
		else
		{
			cheat = qfalse;
			killBots = qfalse;
		}
		if( sv_gametype->integer == GT_SINGLE_PLAYER )
		{
			Cvar_SetValue( "g_gametype", GT_FFA );
		}
	}

	// save the map name here cause on a map restart we reload the config
	// and thus nuke the arguments of the map command
	Q_strncpyz( mapname, map, sizeof( mapname ));

	/* Preserve player inventory/health/gameVars across gamemap transitions */
	if( !Q_stricmp( cmd, "gamemap" ) && SV_FGame_Active() )
	{
		SV_FGame_WritePersistant( PERSISTANT_FILE );
		SV_FGame_SetPendingPersistant( PERSISTANT_FILE );
	}
	else
	{
		FS_HomeRemove( PERSISTANT_FILE );
		SV_FGame_SetPendingPersistant( NULL );
	}

	// start up the map
	SV_SpawnServer( mapname, killBots );

	// a level reached from another one is saved at its start (ref: 7d20b9f4)
	if( !Q_stricmp( cmd, "gamemap" ) && !com_dedicated->integer && !Cvar_VariableIntegerValue( "deathmatch" ))
	{
		sv.autosavePending = qtrue;
	}

	// set the cheat value
	// if the level was started with "map <levelname>", then
	// cheats will not be allowed.  If started with "devmap <levelname>"
	// then cheats will be allowed
	if( cheat )
	{
		Cvar_Set( "sv_cheats", "1" );
	}
	else
	{
		Cvar_Set( "sv_cheats", "0" );
	}
}

/*
================
SV_MapRestart_f

Completely restarts a level, but doesn't send a new gamestate to the clients.
This allows fair starts with variable load times.
================
*/
static void SV_MapRestart_f( void )
{
	int      i;
	client_t *client;
	char     *denied;
	int      delay;

	// make sure we aren't restarting twice in the same frame
	if( com_frameTime == sv.serverId )
	{
		return;
	}

	// make sure server is running
	if( !com_sv_running->integer )
	{
		Com_Printf( "Server is not running.\n" );
		return;
	}

	if( sv.restartTime )
	{
		return;
	}

	if( Cmd_Argc() > 1 )
	{
		delay = atoi( Cmd_Argv( 1 ));
	}
	else
	{
		delay = 5;
	}
	if( delay && !Cvar_VariableValue( "g_doWarmup" ))
	{
		sv.restartTime = svs.time + delay * 1000;
		return;
	}

	// the player starts again with what they brought into the level
	SV_FGame_SetPendingPersistant( FS_FileExists( PERSISTANT_FILE ) ? PERSISTANT_FILE : NULL );

	// check for changes in variables that can't just be restarted
	// check for maxclients change
	if( sv_maxclients->modified || sv_gametype->modified )
	{
		char mapname[MAX_QPATH];

		Com_Printf( "variable change -- restarting.\n" );
		// restart the map the slow way
		Q_strncpyz( mapname, Cvar_VariableString( "mapname" ), sizeof( mapname ));

		SV_SpawnServer( mapname, qfalse );
		return;
	}

	// toggle the server bit so clients can detect that a
	// map_restart has happened
	svs.snapFlagServerBit ^= SNAPFLAG_SERVERCOUNT;

	// generate a new serverid
	// TTimo - don't update restartedserverId there, otherwise we won't deal correctly with multiple map_restart
	sv.serverId = com_frameTime;
	Cvar_Set( "sv_serverid", va( "%i", sv.serverId ));

	// reset all the vm data in place without changing memory allocation
	// note that we do NOT set sv.state = SS_LOADING, so configstrings that
	// had been changed from their default values will generate broadcast updates
	sv.state = SS_LOADING;
	sv.restarting = qtrue;

	SV_RestartGameProgs();
	SV_FGame_SpawnEntities( sv_mapname->string );

	// run a few frames to allow everything to settle
	for( i = 0; i < 3; i++ )
	{
		SV_FGame_RunFrame( svs.time, 100 );
		svs.time += 100;
	}

	sv.state = SS_GAME;
	sv.restarting = qfalse;

	// connect and begin all the clients
	for( i = 0; i < sv_maxclients->integer; i++ )
	{
		client = &svs.clients[i];

		// send the new gamestate to all connected clients
		if( client->state < CS_CONNECTED )
		{
			continue;
		}

		// add the map_restart command
		SV_AddServerCommand( client, "map_restart\n" );

		// connect the client again, without the firstTime flag
		denied = SV_FGame_ClientConnect( i, qfalse );
		if( denied )
		{
			// this generally shouldn't happen, because the client
			// was connected before the level change
			SV_DropClient( client, denied );
			Com_Printf( "SV_MapRestart_f(%d): dropped client %i - denied!\n", delay, i ); // bk010125
			continue;
		}

		client->state = CS_ACTIVE;

		SV_ClientEnterWorld( client, &client->lastUsercmd );
	}

	// run another frame to allow things to look at all the players
	SV_FGame_RunFrame( svs.time, 100 );
	svs.time += 100;
}

// ===============================================================

/*
==================
SV_Kick_f

Kick a user off of the server  FIXME: move to game
==================
*/
static void SV_Kick_f( void )
{
	client_t *cl;
	int      i;

	// make sure server is running
	if( !com_sv_running->integer )
	{
		Com_Printf( "Server is not running.\n" );
		return;
	}

	if( Cmd_Argc() != 2 )
	{
		Com_Printf( "Usage: kick <player name>\nkick all = kick everyone\nkick allbots = kick all bots\n" );
		return;
	}

	cl = SV_GetPlayerByName();
	if( !cl )
	{
		if( !Q_stricmp( Cmd_Argv( 1 ), "all" ))
		{
			for( i = 0, cl = svs.clients; i < sv_maxclients->integer; i++, cl++ )
			{
				if( !cl->state )
				{
					continue;
				}
				if( cl->netchan.remoteAddress.type == NA_LOOPBACK )
				{
					continue;
				}
				SV_DropClient( cl, "was kicked" );
				cl->lastPacketTime = svs.time; // in case there is a funny zombie
			}
		}
		else if( !Q_stricmp( Cmd_Argv( 1 ), "allbots" ))
		{
			for( i = 0, cl = svs.clients; i < sv_maxclients->integer; i++, cl++ )
			{
				if( !cl->state )
				{
					continue;
				}
				if( cl->netchan.remoteAddress.type != NA_BOT )
				{
					continue;
				}
				SV_DropClient( cl, "was kicked" );
				cl->lastPacketTime = svs.time; // in case there is a funny zombie
			}
		}
		return;
	}
	if( cl->netchan.remoteAddress.type == NA_LOOPBACK )
	{
		SV_SendServerCommand( NULL, "print \"%s\"", "Cannot kick host player\n" );
		return;
	}

	SV_DropClient( cl, "was kicked" );
	cl->lastPacketTime = svs.time; // in case there is a funny zombie
}

/*
==================
SV_Ban_f

Ban a user from being able to play on this server through the auth
server
==================
*/
static void SV_Ban_f( void )
{
	client_t *cl;

	// make sure server is running
	if( !com_sv_running->integer )
	{
		Com_Printf( "Server is not running.\n" );
		return;
	}

	if( Cmd_Argc() != 2 )
	{
		Com_Printf( "Usage: banUser <player name>\n" );
		return;
	}

	cl = SV_GetPlayerByName();

	if( !cl )
	{
		return;
	}

	if( cl->netchan.remoteAddress.type == NA_LOOPBACK )
	{
		SV_SendServerCommand( NULL, "print \"%s\"", "Cannot kick host player\n" );
		return;
	}

	// look up the authorize server's IP
	if( !svs.authorizeAddress.ip[0] && svs.authorizeAddress.type != NA_BAD )
	{
		Com_Printf( "Resolving %s\n", AUTHORIZE_SERVER_NAME );
		if( !NET_StringToAdr( AUTHORIZE_SERVER_NAME, &svs.authorizeAddress ))
		{
			Com_Printf( "Couldn't resolve address\n" );
			return;
		}
		svs.authorizeAddress.port = BigShort( PORT_AUTHORIZE );
		Com_Printf( "%s resolved to %i.%i.%i.%i:%i\n", AUTHORIZE_SERVER_NAME,
			    svs.authorizeAddress.ip[0], svs.authorizeAddress.ip[1],
			    svs.authorizeAddress.ip[2], svs.authorizeAddress.ip[3],
			    BigShort( svs.authorizeAddress.port ));
	}

	// otherwise send their ip to the authorize server
	if( svs.authorizeAddress.type != NA_BAD )
	{
		NET_OutOfBandPrint( NS_SERVER, svs.authorizeAddress,
				    "banUser %i.%i.%i.%i", cl->netchan.remoteAddress.ip[0], cl->netchan.remoteAddress.ip[1],
				    cl->netchan.remoteAddress.ip[2], cl->netchan.remoteAddress.ip[3] );
		Com_Printf( "%s was banned from coming back\n", cl->name );
	}
}

/*
==================
SV_BanNum_f

Ban a user from being able to play on this server through the auth
server
==================
*/
static void SV_BanNum_f( void )
{
	client_t *cl;

	// make sure server is running
	if( !com_sv_running->integer )
	{
		Com_Printf( "Server is not running.\n" );
		return;
	}

	if( Cmd_Argc() != 2 )
	{
		Com_Printf( "Usage: banClient <client number>\n" );
		return;
	}

	cl = SV_GetPlayerByNum();
	if( !cl )
	{
		return;
	}
	if( cl->netchan.remoteAddress.type == NA_LOOPBACK )
	{
		SV_SendServerCommand( NULL, "print \"%s\"", "Cannot kick host player\n" );
		return;
	}

	// look up the authorize server's IP
	if( !svs.authorizeAddress.ip[0] && svs.authorizeAddress.type != NA_BAD )
	{
		Com_Printf( "Resolving %s\n", AUTHORIZE_SERVER_NAME );
		if( !NET_StringToAdr( AUTHORIZE_SERVER_NAME, &svs.authorizeAddress ))
		{
			Com_Printf( "Couldn't resolve address\n" );
			return;
		}
		svs.authorizeAddress.port = BigShort( PORT_AUTHORIZE );
		Com_Printf( "%s resolved to %i.%i.%i.%i:%i\n", AUTHORIZE_SERVER_NAME,
			    svs.authorizeAddress.ip[0], svs.authorizeAddress.ip[1],
			    svs.authorizeAddress.ip[2], svs.authorizeAddress.ip[3],
			    BigShort( svs.authorizeAddress.port ));
	}

	// otherwise send their ip to the authorize server
	if( svs.authorizeAddress.type != NA_BAD )
	{
		NET_OutOfBandPrint( NS_SERVER, svs.authorizeAddress,
				    "banUser %i.%i.%i.%i", cl->netchan.remoteAddress.ip[0], cl->netchan.remoteAddress.ip[1],
				    cl->netchan.remoteAddress.ip[2], cl->netchan.remoteAddress.ip[3] );
		Com_Printf( "%s was banned from coming back\n", cl->name );
	}
}

/*
==================
SV_KickNum_f

Kick a user off of the server  FIXME: move to game
==================
*/
static void SV_KickNum_f( void )
{
	client_t *cl;

	// make sure server is running
	if( !com_sv_running->integer )
	{
		Com_Printf( "Server is not running.\n" );
		return;
	}

	if( Cmd_Argc() != 2 )
	{
		Com_Printf( "Usage: kicknum <client number>\n" );
		return;
	}

	cl = SV_GetPlayerByNum();
	if( !cl )
	{
		return;
	}
	if( cl->netchan.remoteAddress.type == NA_LOOPBACK )
	{
		SV_SendServerCommand( NULL, "print \"%s\"", "Cannot kick host player\n" );
		return;
	}

	SV_DropClient( cl, "was kicked" );
	cl->lastPacketTime = svs.time; // in case there is a funny zombie
}

/*
================
SV_Status_f
================
*/
static void SV_Status_f( void )
{
	int i, j, l;
	client_t      *cl;
	const char    *s;
	int ping;

	// make sure server is running
	if( !com_sv_running->integer )
	{
		Com_Printf( "Server is not running.\n" );
		return;
	}

	Com_Printf( "map: %s\n", sv_mapname->string );

	Com_Printf( "num score ping name            lastmsg address               qport rate\n" );
	Com_Printf( "--- ----- ---- --------------- ------- --------------------- ----- -----\n" );
	for( i = 0, cl = svs.clients; i < sv_maxclients->integer; i++, cl++ )
	{
		if( !cl->state )
			continue;
		Com_Printf( "%3i ", i );
		Com_Printf( "%5i ", 0 ); // the tiki games keep no score

		if( cl->state == CS_CONNECTED )
			Com_Printf( "CNCT " );
		else if( cl->state == CS_ZOMBIE )
			Com_Printf( "ZMBI " );
		else
		{
			ping = cl->ping < 9999 ? cl->ping : 9999;
			Com_Printf( "%4i ", ping );
		}

		Com_Printf( "%s", cl->name );
		// TTimo adding a ^7 to reset the color
		// NOTE: colored names in status breaks the padding (WONTFIX)
		Com_Printf( "^7" );
		l = 16 - strlen( cl->name );
		for( j = 0; j < l; j++ )
			Com_Printf( " " );

		Com_Printf( "%7i ", svs.time - cl->lastPacketTime );

		s = NET_AdrToString( cl->netchan.remoteAddress );
		Com_Printf( "%s", s );
		l = 22 - strlen( s );
		for( j = 0; j < l; j++ )
			Com_Printf( " " );

		Com_Printf( "%5i", cl->netchan.qport );

		Com_Printf( " %5i", cl->rate );

		Com_Printf( "\n" );
	}
	Com_Printf( "\n" );
}

/*
==================
SV_ConSay_f
==================
*/
static void SV_ConSay_f( void )
{
	char *p;
	char text[1024];

	// make sure server is running
	if( !com_sv_running->integer )
	{
		Com_Printf( "Server is not running.\n" );
		return;
	}

	if( Cmd_Argc() < 2 )
	{
		return;
	}

	strcpy( text, "console: " );
	p = Cmd_Args();

	if( *p == '"' )
	{
		p++;
		p[strlen( p ) - 1] = 0;
	}

	strcat( text, p );

	SV_SendServerCommand( NULL, "chat \"%s\n\"", text );
}

/*
==================
SV_Heartbeat_f

Also called by SV_DropClient, SV_DirectConnect, and SV_SpawnServer
==================
*/
void SV_Heartbeat_f( void )
{
	svs.nextHeartbeatTime = -9999999;
}

/*
===========
SV_Serverinfo_f

Examine the serverinfo string
===========
*/
static void SV_Serverinfo_f( void )
{
	Com_Printf( "Server info settings:\n" );
	Info_Print( Cvar_InfoString( CVAR_SERVERINFO ));
}

/*
===========
SV_Systeminfo_f

Examine or change the serverinfo string
===========
*/
static void SV_Systeminfo_f( void )
{
	Com_Printf( "System info settings:\n" );
	Info_Print( Cvar_InfoString( CVAR_SYSTEMINFO ));
}

/*
===========
SV_DumpUser_f

Examine all a users info strings FIXME: move to game
===========
*/
static void SV_DumpUser_f( void )
{
	client_t *cl;

	// make sure server is running
	if( !com_sv_running->integer )
	{
		Com_Printf( "Server is not running.\n" );
		return;
	}

	if( Cmd_Argc() != 2 )
	{
		Com_Printf( "Usage: info <userid>\n" );
		return;
	}

	cl = SV_GetPlayerByName();
	if( !cl )
	{
		return;
	}

	Com_Printf( "userinfo\n" );
	Com_Printf( "--------\n" );
	Info_Print( cl->userinfo );
}

/*
=================
SV_KillServer
=================
*/
static void SV_KillServer_f( void )
{
	SV_Shutdown( "killserver" );
}

/*
=================
SV_PlayerIsDead

The single player has no health left, or isn't in the game (yet).
(ref: 5af3d1c7)
=================
*/
static qboolean SV_PlayerIsDead( void )
{
	if ( !svs.clients || svs.clients[0].state != CS_ACTIVE || !svs.clients[0].gentity )
	{
		return qtrue;
	}
	return ( SV_FGame_ClientHealth( 0 ) <= 0 ) ? qtrue : qfalse;
}

static void SV_SaveGame_f( void )
{
	char slot[MAX_QPATH];
	char metaPath[MAX_QPATH];
	char levelPath[MAX_QPATH];
	char metaText[MAX_STRING_CHARS + 256];
	const char *mapname;
	qboolean autosave = !Q_stricmp( Cmd_Argv( 0 ), "autosavegame" ) ? qtrue : qfalse;

	if ( !com_sv_running->integer || !SV_FGame_Active() )
	{
		Com_Printf( "savegame: no game is running\n" );
		return;
	}
	mapname = Cvar_VariableString( "mapname" );
	if ( !mapname || !mapname[0] )
	{
		Com_Printf( "savegame: no active map\n" );
		return;
	}
	if ( SV_PlayerIsDead() )
	{
		Com_Printf( "Can't savegame when dead\n" );
		return;
	}

	if ( autosave )
	{
		// one for each level, replaced when the level is entered again; the
		// originals make a new numbered save each time (ref: 7d20b9f4)
		char *s;

		Q_strncpyz( slot, mapname, sizeof( slot ) - 6 );
		for ( s = slot; *s; s++ )
		{
			if ( *s == '/' || *s == '\\' )
			{
				*s = '_';
			}
		}
		Q_strcat( slot, sizeof( slot ), "_start" );
	}
	else if ( Cmd_Argc() >= 2 && Cmd_Argv( 1 )[0] )
	{
		Q_strncpyz( slot, Cmd_Argv( 1 ), sizeof( slot ) );
	}
	else if ( !Q_stricmp( Cmd_Argv( 0 ), "savegame" ) )
	{
		// as in Alice (ref: 906bca8a): a new save named after the map and
		// the first free number, gvillage0000; the menus' Save button runs it
		char base[MAX_QPATH];
		char *s;
		int number;

		Q_strncpyz( base, mapname, sizeof( base ) - 4 );
		for ( s = base; *s; s++ )
		{
			if ( *s == '/' || *s == '\\' )
			{
				*s = '_';
			}
		}
		for ( number = 0; number < 10000; number++ )
		{
			Com_sprintf( slot, sizeof( slot ), "%s%04d", base, number );
			Com_sprintf( metaPath, sizeof( metaPath ), "save/%s/meta.txt", slot );
			if ( !FS_FileExists( metaPath ) )
			{
				break;
			}
		}
	}
	else
	{
		Q_strncpyz( slot, "quicksave", sizeof( slot ) );
	}

	if ( strstr( slot, ".." ) || strchr( slot, '/' ) || strchr( slot, '\\' ) || strchr( slot, ':' ) )
	{
		Com_Printf( "savegame: bad save name '%s'\n", slot );
		return;
	}

	{
		// the third line, the date and time of the save, is for the load menu;
		// the fourth is the difficulty, which loadgame sets back (Alice does
		// not save it, so a loaded game goes on at the difficulty chosen last);
		// the fifth and sixth are for FAKK2's load list, as the original's .ssv
		// header has them (ref: 7c3e91a2): the level's name (configstring 2,
		// worldspawn's message) and the time of the save in seconds
		qtime_t now;
		char levelName[MAX_STRING_CHARS];
		int seconds = Com_RealTime( &now );
		char *s;

		SV_GetConfigstring( 2, levelName, sizeof( levelName ));
		for ( s = levelName; *s; s++ )
		{
			if ( *s == '\n' || *s == '\r' )
			{
				*s = ' ';
			}
		}
		Com_sprintf( metaText, sizeof( metaText ), "%s\n%d\n%04d-%02d-%02d %02d:%02d\n%d\n%s%s\n%d\n", mapname, svs.time,
					 now.tm_year + 1900, now.tm_mon + 1, now.tm_mday, now.tm_hour, now.tm_min,
					 Cvar_VariableIntegerValue( "skill" ), autosave ? "Starting " : "",
					 ( autosave && !levelName[0] ) ? mapname : levelName, seconds );
	}
	Com_sprintf( metaPath, sizeof( metaPath ), "save/%s/meta.txt", slot );
	Com_sprintf( levelPath, sizeof( levelPath ), "save/%s/level.sav", slot );

	FS_WriteFile( metaPath, metaText, (int)strlen( metaText ) );
	SV_FGame_WriteLevel( levelPath, qfalse );
	Com_sprintf( metaPath, sizeof( metaPath ), "save/%s/persistant.sav", slot );
	SV_CopyPersistant( PERSISTANT_FILE, metaPath );

	{
		// the area portals, which doors have opened (ref: 01dbe6fd)
		char portalPath[MAX_QPATH];
		int size = CM_PortalStateSize();
		int *state = Z_Malloc( size );

		CM_GetPortalState( state );
		Com_sprintf( portalPath, sizeof( portalPath ), "save/%s/portals.dat", slot );
		FS_WriteFile( portalPath, state, size );
		Z_Free( state );
	}

	{
		// the thumbnail the client took when the menu opened (Alice copies
		// save/current.tga the same way; ref: 2ae0c19a). Refresh it now for
		// autosave/quicksave/console saves when no menu is open.
		void *shot;
		char shotPath[MAX_QPATH];
		int length;

#ifndef DEDICATED
		if ( !com_dedicated->integer )
		{
			CL_UpdateSaveThumbnail();
		}
#endif
		length = FS_ReadFile( "save/current.tga", &shot );

		if ( length > 0 && shot )
		{
			Com_sprintf( shotPath, sizeof( shotPath ), "save/%s/shot.tga", slot );
			FS_WriteFile( shotPath, shot, length );
			FS_FreeFile( shot );
		}
	}
	Com_Printf( "Saved game '%s' (map: %s)\n", slot, mapname );
}

// deletegame <slot>: removes a save's files and folder (the load menu's Delete)
static void SV_DeleteGame_f( void )
{
	static const char *const files[] = { "meta.txt", "level.sav", "persistant.sav", "portals.dat", "shot.tga" };
	char path[MAX_QPATH];
	const char *slot;
	int i;

	if ( Cmd_Argc() < 2 || !Cmd_Argv( 1 )[0] )
	{
		Com_Printf( "usage: deletegame <save>\n" );
		return;
	}
	slot = Cmd_Argv( 1 );
	if ( strstr( slot, ".." ) || strchr( slot, '/' ) || strchr( slot, '\\' ) || strchr( slot, ':' ) )
	{
		Com_Printf( "deletegame: bad save name '%s'\n", slot );
		return;
	}

	for ( i = 0; i < (int)( sizeof( files ) / sizeof( files[0] )); i++ )
	{
		Com_sprintf( path, sizeof( path ), "save/%s/%s", slot, files[i] );
		FS_HomeRemove( path );
	}
	Com_sprintf( path, sizeof( path ), "save/%s", slot );
	FS_HomeRemoveDir( path );
	Com_Printf( "Deleted game '%s'\n", slot );
}

static void SV_LoadGame_f( void )
{
	char slot[MAX_QPATH];
	char metaPath[MAX_QPATH];
	char levelPath[MAX_QPATH];
	char portalPath[MAX_QPATH];
	char mapname[MAX_QPATH];
	char skill[16];
	char *metaBuf = NULL;
	char *p;
	int savedTime = 0;
	int line;

	if ( Cmd_Argc() >= 2 && Cmd_Argv( 1 )[0] )
	{
		Q_strncpyz( slot, Cmd_Argv( 1 ), sizeof( slot ) );
	}
	else
	{
		Q_strncpyz( slot, "quicksave", sizeof( slot ) );
	}

	Com_sprintf( metaPath, sizeof( metaPath ), "save/%s/meta.txt", slot );
	Com_sprintf( levelPath, sizeof( levelPath ), "save/%s/level.sav", slot );

	if ( FS_ReadFile( metaPath, (void **)&metaBuf ) <= 0 || !metaBuf )
	{
		Com_Printf( "loadgame: save '%s' not found (%s)\n", slot, metaPath );
		return;
	}
	p = metaBuf;
	Q_strncpyz( mapname, COM_ParseExt( &p, qtrue ), sizeof( mapname ) );
	savedTime = atoi( COM_ParseExt( &p, qtrue ) );

	// the fourth line, the difficulty; older saves end at the date
	skill[0] = '\0';
	for ( p = metaBuf, line = 0; *p && line < 3; p++ )
	{
		if ( *p == '\n' )
		{
			line++;
		}
	}
	if ( line == 3 && *p >= '0' && *p <= '9' )
	{
		Com_sprintf( skill, sizeof( skill ), "%d", atoi( p ));
	}
	FS_FreeFile( metaBuf );

	if ( !mapname[0] || FS_ReadFile( levelPath, NULL ) == -1 )
	{
		Com_Printf( "loadgame: invalid or missing level archive '%s'\n", levelPath );
		return;
	}

	if ( skill[0] )
	{
		Cvar_Set( "skill", skill );
	}
	Com_sprintf( portalPath, sizeof( portalPath ), "save/%s/portals.dat", slot );

	Com_sprintf( metaPath, sizeof( metaPath ), "save/%s/persistant.sav", slot );
	SV_CopyPersistant( metaPath, PERSISTANT_FILE ); // for a map_restart; the level has its own
	SV_FGame_SetPendingPersistant( NULL );
	SV_FGame_SetPendingLoadLevel( levelPath, savedTime, portalPath );
	SV_SpawnServer( mapname, qtrue );
}

// ===========================================================

/*
==================
SV_AddOperatorCommands
==================
*/
void SV_AddOperatorCommands( void )
{
	static qboolean initialized;

	if( initialized )
	{
		return;
	}
	initialized = qtrue;

	Cmd_AddCommand( "heartbeat", SV_Heartbeat_f );
	Cmd_AddCommand( "kick", SV_Kick_f );
	Cmd_AddCommand( "banUser", SV_Ban_f );
	Cmd_AddCommand( "banClient", SV_BanNum_f );
	Cmd_AddCommand( "clientkick", SV_KickNum_f );
	Cmd_AddCommand( "status", SV_Status_f );
	Cmd_AddCommand( "serverinfo", SV_Serverinfo_f );
	Cmd_AddCommand( "systeminfo", SV_Systeminfo_f );
	Cmd_AddCommand( "dumpuser", SV_DumpUser_f );
	Cmd_AddCommand( "map_restart", SV_MapRestart_f );
	Cmd_AddCommand( "map", SV_Map_f );
	Cmd_AddCommand( "gamemap", SV_Map_f );
	Cmd_AddCommand( "savegame", SV_SaveGame_f );
	Cmd_AddCommand( "autosavegame", SV_SaveGame_f );
	Cmd_AddCommand( "loadgame", SV_LoadGame_f );
	Cmd_AddCommand( "deletegame", SV_DeleteGame_f );
	Cmd_AddCommand( "quicksave", SV_SaveGame_f );
	Cmd_AddCommand( "quickload", SV_LoadGame_f );
#ifndef PRE_RELEASE_DEMO
	Cmd_AddCommand( "devmap", SV_Map_f );
	Cmd_AddCommand( "spmap", SV_Map_f );
	Cmd_AddCommand( "spdevmap", SV_Map_f );
#endif
	Cmd_AddCommand( "killserver", SV_KillServer_f );
	if( com_dedicated->integer )
	{
		Cmd_AddCommand( "say", SV_ConSay_f );
	}
}

/*
==================
SV_RemoveOperatorCommands
==================
*/
void SV_RemoveOperatorCommands( void )
{
#if 0
	// removing these won't let the server start again
	Cmd_RemoveCommand( "heartbeat" );
	Cmd_RemoveCommand( "kick" );
	Cmd_RemoveCommand( "banUser" );
	Cmd_RemoveCommand( "banClient" );
	Cmd_RemoveCommand( "status" );
	Cmd_RemoveCommand( "serverinfo" );
	Cmd_RemoveCommand( "systeminfo" );
	Cmd_RemoveCommand( "dumpuser" );
	Cmd_RemoveCommand( "map_restart" );
	Cmd_RemoveCommand( "say" );
#endif
}
