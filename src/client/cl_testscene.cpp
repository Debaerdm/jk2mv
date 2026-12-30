// cl_testscene.cpp -- testscene command: draws a map from a fixed camera
// while disconnected, without the game modules
//
// testscene <map> [x y z [yaw [pitch]]] [dlight | dlights] [spin] [mirror]
// testscene off
//
// For trying renderer settings on a map and for the renderer smoke test,
// which has no retail assets (so no cgame) but needs world rendering. The
// optional dlight adds a fixed dynamic light in front of the camera; dlights
// adds it after 40 others behind the camera, past the classic limit of 32
// lights (r_dlightPriority). spin turns the camera at 90 degrees per second
// of client time, for time based effects (video motion blur). mirror shows
// the map's mirrors (misc_portal_surface without a camera), as the game
// does. The scene takes the place of the main menu until testscene off or
// Escape.

#include "client.h"

#define MAX_TESTSCENE_MIRRORS	8

static struct {
	qboolean	active;
	int			dlights;	// 0, 1: the light in front, 2: plus 40 behind first
	qboolean	spin;
	int			startTime;
	vec3_t		origin;
	vec3_t		angles;
	int			numMirrors;
	vec3_t		mirrors[MAX_TESTSCENE_MIRRORS];	// misc_portal_surface origins
} testScene;

// the misc_portal_surface entities without a target (a camera) in the map's
// entities: the game makes them mirrors
static void CL_TestSceneMirrors( void ) {
	char		token[MAX_TOKEN_CHARS];
	char		key[MAX_TOKEN_CHARS];
	qboolean	portal = qfalse, target = qfalse, origin = qfalse;
	vec3_t		point = { 0, 0, 0 };

	testScene.numMirrors = 0;
	// the renderer goes back to the start of the entities once through them
	while ( re.GetEntityToken( token, sizeof( token ) ) ) {
		if ( !Q_stricmp( token, "{" ) ) {
			portal = target = origin = qfalse;
		} else if ( !Q_stricmp( token, "}" ) ) {
			if ( portal && origin && !target && testScene.numMirrors < MAX_TESTSCENE_MIRRORS ) {
				VectorCopy( point, testScene.mirrors[testScene.numMirrors] );
				testScene.numMirrors++;
			}
		} else {
			Q_strncpyz( key, token, sizeof( key ) );
			if ( !re.GetEntityToken( token, sizeof( token ) ) ) {
				break;
			}
			if ( !Q_stricmp( key, "classname" ) ) {
				portal = (qboolean)!Q_stricmp( token, "misc_portal_surface" );
			} else if ( !Q_stricmp( key, "target" ) ) {
				target = qtrue;
			} else if ( !Q_stricmp( key, "origin" ) ) {
				origin = (qboolean)( sscanf( token, "%f %f %f", &point[0], &point[1], &point[2] ) == 3 );
			}
		}
	}
}

// the renderer was (re)started: the world it had is gone
void CL_TestSceneReset( void ) {
	testScene.active = qfalse;
}

qboolean CL_TestSceneActive( void ) {
	return (qboolean)( testScene.active && cls.state == CA_DISCONNECTED );
}

/*
==================
CL_StopTestScene

testscene off, and Escape during the scene (CL_KeyEvent). After testscene
off the main menu comes back with the next frame (CL_Frame); Escape
reopens it itself. A video of the scene ends with it, as one of a demo
ends with the demo (CL_Disconnect).
==================
*/
void CL_StopTestScene( void ) {
	if ( CL_TestSceneActive() ) {
		CL_CloseAVI();
	}
	testScene.active = qfalse;
}

static void CL_TestScene_f( void ) {
	char	name[MAX_QPATH];
	int		argc = Cmd_Argc();

	if ( argc < 2 ) {
		Com_Printf( "usage: testscene <map> [x y z [yaw [pitch]]] [dlight | dlights] [spin] [mirror], testscene off\n" );
		return;
	}
	if ( !Q_stricmp( Cmd_Argv( 1 ), "off" ) ) {
		CL_StopTestScene();
		return;
	}
	if ( cls.state != CA_DISCONNECTED ) {
		Com_Printf( "testscene only works while disconnected\n" );
		return;
	}

	Com_sprintf( name, sizeof( name ), "maps/%s.bsp", Cmd_Argv( 1 ) );
	if ( FS_ReadFile( name, NULL ) <= 0 ) {
		Com_Printf( "testscene: can't find %s\n", name );
		return;
	}

	// keywords after the numbers
	qboolean mirrors = qfalse;

	testScene.dlights = 0;
	testScene.spin = qfalse;
	while ( argc > 2 ) {
		const char *word = Cmd_Argv( argc - 1 );

		if ( !Q_stricmp( word, "dlight" ) ) {
			testScene.dlights = 1;
		} else if ( !Q_stricmp( word, "dlights" ) ) {
			testScene.dlights = 2;
		} else if ( !Q_stricmp( word, "spin" ) ) {
			testScene.spin = qtrue;
		} else if ( !Q_stricmp( word, "mirror" ) ) {
			mirrors = qtrue;
		} else {
			break;
		}
		argc--;
	}
	VectorClear( testScene.origin );
	VectorClear( testScene.angles );
	testScene.origin[2] = 64.0f;
	for ( int i = 0; i < 3 && 2 + i < argc; i++ ) {
		testScene.origin[i] = atof( Cmd_Argv( 2 + i ) );
	}
	if ( argc > 5 ) {
		testScene.angles[YAW] = atof( Cmd_Argv( 5 ) );
	}
	if ( argc > 6 ) {
		testScene.angles[PITCH] = atof( Cmd_Argv( 6 ) );
	}

	// the renderer loads one world per registration: start from a fresh one
	CL_FlushMemory( qfalse );
	// RE_LoadWorldMap takes the map file CM_LoadMap keeps for it, whatever
	// map it is asked for. Game loads run CM_LoadMap of the same map just
	// before, but an aborted local map load leaves another map's behind.
	CM_DeleteCachedMap( qtrue );
	re.LoadWorld( name );
	testScene.numMirrors = 0;
	if ( mirrors ) {
		CL_TestSceneMirrors();
	}
	testScene.active = qtrue;
	testScene.startTime = cls.realtime;
	if ( uivm ) {
		VM_Call( uivm, UI_SET_ACTIVE_MENU, UIMENU_NONE );
	}
	Key_SetCatcher( Key_GetCatcher() & ~KEYCATCH_UI );
}

/*
==================
CL_DrawTestScene

Instead of the main menu, from SCR_DrawScreenField
==================
*/
void CL_DrawTestScene( void ) {
	refdef_t	rd;

	Com_Memset( &rd, 0, sizeof( rd ) );
	// in window coordinates, like the VMs' scenes: the renderer scales them
	// to its own size (high dpi drawable, r_renderScale)
	rd.width = cls.glconfig.winWidth;
	rd.height = cls.glconfig.winHeight;
	rd.fov_x = 90.0f;
	rd.fov_y = RAD2DEG( 2.0f * atanf( tanf( DEG2RAD( rd.fov_x * 0.5f ) ) * rd.height / rd.width ) );
	VectorCopy( testScene.origin, rd.vieworg );
	vec3_t angles;
	VectorCopy( testScene.angles, angles );
	if ( testScene.spin ) {
		angles[YAW] += ( cls.realtime - testScene.startTime ) * 0.09f;
	}
	AnglesToAxis( angles, rd.viewaxis );
	rd.time = cls.realtime;

	re.ClearScene();
	if ( testScene.dlights == 2 ) {
		// out of sight behind the camera, added first
		for ( int i = 0; i < 40; i++ ) {
			vec3_t	light;

			VectorMA( rd.vieworg, -300.0f - 4.0f * i, rd.viewaxis[0], light );
			re.AddLightToScene( light, 100.0f, 1.0f, 0.2f, 0.2f );
		}
	}
	if ( testScene.dlights ) {
		vec3_t	light;

		VectorMA( rd.vieworg, 192.0f, rd.viewaxis[0], light );
		light[2] = rd.vieworg[2] - 32.0f;
		re.AddLightToScene( light, 200.0f, 0.3f, 0.5f, 1.0f );
	}
	// a mirror's portal surface entity, as the cgame adds it (CG_Portal):
	// the renderer only draws a portal view through one
	for ( int i = 0; i < testScene.numMirrors; i++ ) {
		refEntity_t	mirror;

		Com_Memset( &mirror, 0, sizeof( mirror ) );
		mirror.reType = RT_PORTALSURFACE;
		VectorCopy( testScene.mirrors[i], mirror.origin );
		VectorCopy( testScene.mirrors[i], mirror.oldorigin );
		AxisClear( mirror.axis );
		re.AddRefEntityToScene( &mirror, qfalse );
	}
	re.RenderScene( &rd );
}

void CL_InitTestScene( void ) {
	Cmd_AddCommand( "testscene", CL_TestScene_f );
}

void CL_ShutdownTestScene( void ) {
	Cmd_RemoveCommand( "testscene" );
	testScene.active = qfalse;
}
