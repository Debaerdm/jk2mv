
#include "tr_local.h"

#if !defined(G2_H_INC)
	#include "../ghoul2/G2.h"
#endif
#include "../ghoul2/G2_local.h"
#include "matcomp.h"
#include "tr_dlightselect.h"

static	int			r_firstSceneDrawSurf;

static	int			r_numdlights;
static	int			r_firstSceneDlight;

// dynamic lights a frame can collect: classic first come first served
// MAX_DLIGHTS, or a pool that each scene picks its MAX_DLIGHTS from
static int R_DlightLimit( void ) {
	return r_dlightPriority->integer ? MAX_DLIGHT_POOL : MAX_DLIGHTS;
}

static	int			r_numentities;
static	int			r_firstSceneEntity;
static	int			r_numminientities;
static	int			r_firstSceneMiniEntity;
static	int			refEntParent = -1;

static	int			r_numpolys;
static	int			r_firstScenePoly;

static	int			r_numpolyverts;


/*
====================
R_InitNextFrame

====================
*/
void R_InitNextFrame(void) {

	backEndData->commands.used = 0;

	r_firstSceneDrawSurf = 0;

	r_numdlights = 0;
	r_firstSceneDlight = 0;

	r_numentities = 0;
	r_firstSceneEntity = 0;

	r_numpolys = 0;
	r_firstScenePoly = 0;

	r_numpolyverts = 0;
}

/*
====================
RE_ClearScene

====================
*/
void RE_ClearScene( void ) {
	r_firstSceneDlight = r_numdlights;
	r_firstSceneEntity = r_numentities;
	r_firstScenePoly = r_numpolys;
	refEntParent = -1;
	r_firstSceneMiniEntity = r_numminientities;
}

/*
===========================================================================

DISCRETE POLYS

===========================================================================
*/

/*
=====================
R_AddPolygonSurfaces

Adds all the scene's polys into this view's drawsurf list
=====================
*/
void R_AddPolygonSurfaces( void ) {
	int			i;
	shader_t	*sh;
	srfPoly_t	*poly;

	tr.currentEntityNum = REFENTITYNUM_WORLD;
	tr.shiftedEntityNum = tr.currentEntityNum << QSORT_ENTITYNUM_SHIFT;

	for ( i = 0, poly = tr.refdef.polys; i < tr.refdef.numPolys ; i++, poly++ ) {
		sh = R_GetShaderByHandle( poly->hShader );
		R_AddDrawSurf( (surfaceType_t *)poly, sh, poly->fogIndex, qfalse );
	}
}

/*
=====================
RE_AddPolyToScene

=====================
*/
void RE_AddPolyToScene( qhandle_t hShader, int numVerts, const polyVert_t *verts, int numPolys ) {
	srfPoly_t	*poly;
	int			i, j;
	int			fogIndex;
	fog_t		*fog;
	vec3_t		bounds[2];

	if ( !tr.registered ) {
		return;
	}

	if ( !hShader ) {
		ri.Printf( PRINT_WARNING, "WARNING: RE_AddPolyToScene: NULL poly shader\n");
		return;
	}

	if ( numVerts < 0 ) {
		ri.Printf( PRINT_WARNING, "WARNING: RE_AddPolyToScene: numVerts < 0\n");
		return;
	}

	for ( j = 0; j < numPolys; j++ ) {
		if ( r_numpolyverts + numVerts > max_polyverts || r_numpolys >= max_polys ) {
			ri.Printf( PRINT_WARNING, "WARNING: RE_AddPolyToScene: r_max_polys or r_max_polyverts reached\n");
			return;
		}

		poly = &backEndData->polys[r_numpolys];
		poly->surfaceType = SF_POLY;
		poly->hShader = hShader;
		poly->numVerts = numVerts;
		poly->verts = &backEndData->polyVerts[r_numpolyverts];

		Com_Memcpy( poly->verts, &verts[numVerts*j], numVerts * sizeof( *verts ) );

		// done.
		r_numpolys++;
		r_numpolyverts += numVerts;

		// if no world is loaded
		if ( tr.world == NULL ) {
			fogIndex = 0;
		}
		// see if it is in a fog volume
		else if ( tr.world->numfogs == 1 ) {
			fogIndex = 0;
		} else {
			// find which fog volume the poly is in
			VectorCopy( poly->verts[0].xyz, bounds[0] );
			VectorCopy( poly->verts[0].xyz, bounds[1] );
			for ( i = 1 ; i < poly->numVerts ; i++ ) {
				AddPointToBounds( poly->verts[i].xyz, bounds[0], bounds[1] );
			}
			for ( fogIndex = 1 ; fogIndex < tr.world->numfogs ; fogIndex++ ) {
				fog = &tr.world->fogs[fogIndex];
				if ( bounds[1][0] >= fog->bounds[0][0]
					&& bounds[1][1] >= fog->bounds[0][1]
					&& bounds[1][2] >= fog->bounds[0][2]
					&& bounds[0][0] <= fog->bounds[1][0]
					&& bounds[0][1] <= fog->bounds[1][1]
					&& bounds[0][2] <= fog->bounds[1][2] ) {
					break;
				}
			}
			if ( fogIndex == tr.world->numfogs ) {
				fogIndex = 0;
			}
		}
		poly->fogIndex = fogIndex;
	}
}


//=================================================================================


/*
=====================
RE_AddRefEntityToScene

=====================
*/
void RE_AddRefEntityToScene( const refEntity_t *ent, qboolean intShaderTime ) {
	if ( !tr.registered ) {
		return;
	}
	if ( r_numentities >= MAX_ENTITIES ) {
		return;
	}
	if ( ent->reType < 0 || ent->reType >= RT_MAX_REF_ENTITY_TYPE ) {
		ri.Error( ERR_DROP, "RE_AddRefEntityToScene: bad reType %i", ent->reType );
	}

	backEndData->entities[r_numentities].e = *ent;
	backEndData->entities[r_numentities].lightingCalculated = qfalse;
	backEndData->entities[r_numentities].intShaderTime = intShaderTime;

#ifdef WIN32
	if (ent->ghoul2)
	{
		CGhoul2Info_v	*ghoul2 = G2API_GetGhoul2Model(ent->ghoul2);

		if (!ghoul2 || ghoul2->empty() || !(*ghoul2)[0].mModel)
		{
			DebugBreak();
		}
	}
#endif

	if (ent->reType == RT_ENT_CHAIN)
	{
		refEntParent = r_numentities;
		backEndData->entities[r_numentities].e.uRefEnt.uMini.miniStart = r_numminientities - r_firstSceneMiniEntity;
		backEndData->entities[r_numentities].e.uRefEnt.uMini.miniCount = 0;
	}
	else
	{
		refEntParent = -1;
	}

	r_numentities++;
}


/************************************************************************************************
 * RE_AddMiniRefEntityToScene																   *
 *	Adds a mini ref ent to the scene.  If the input parameter is null, it signifies the end   *
 *	of the chain.  Otherwise, if there is a valid chain parent, it will be added to that.	 *
 *	If there is no parent, it will be added as a regular ref ent.							 *
 *																							  *
 * Input																						*
 *	ent: the mini ref ent to be added														 *
 *																							  *
 * Output / Return																			  *
 *	none																					  *
 *																							  *
 ************************************************************************************************/
void RE_AddMiniRefEntityToScene( const miniRefEntity_t *ent )
{
	refEntity_t		*parent;

	if ( !tr.registered )
	{
		return;
	}
	if (!ent)
	{
		refEntParent = -1;
		return;
	}

	if ( r_numminientities >= MAX_MINI_ENTITIES)
	{
		ri.Printf( PRINT_WARNING, "WARNING: Attempting to add too many miniRefEntity_t\n");
		return;
	}
	if ( ent->reType < 0 || ent->reType >= RT_MAX_REF_ENTITY_TYPE )
	{
		ri.Error( ERR_DROP, "RE_AddMiniRefEntityToScene: bad reType %i", ent->reType );
	}

	if (!r_numentities || refEntParent == -1)
	{
//		ri.Error( ERR_DROP, "RE_AddMiniRefEntityToScene: mini without parent ref ent");
		refEntity_t		tempEnt;

		memcpy(&tempEnt, ent, sizeof(*ent));
		memset(((char *)&tempEnt)+sizeof(*ent), 0, sizeof(tempEnt) - sizeof(*ent));
		RE_AddRefEntityToScene(&tempEnt, qtrue);
		return;
	}

	parent = &backEndData->entities[refEntParent].e;
	parent->uRefEnt.uMini.miniCount++;

	backEndData->miniEntities[r_numminientities].e = *ent;
	r_numminientities++;
}

/*
=====================
RE_AddDynamicLightToScene

=====================
*/
void RE_AddDynamicLightToScene( const vec3_t org, float intensity, float r, float g, float b, int additive ) {
	dlight_t	*dl;

	if ( !tr.registered ) {
		return;
	}
	if ( r_numdlights >= R_DlightLimit() ) {
		return;
	}
	if ( intensity <= 0 ) {
		return;
	}
	dl = &backEndData->dlights[r_numdlights++];
	VectorCopy (org, dl->origin);
	dl->radius = intensity;
	dl->color[0] = r;
	dl->color[1] = g;
	dl->color[2] = b;
	dl->additive = additive;
}

/*
=====================
R_SelectDlights

More dynamic lights than surfaces have bits for (big fights: sabers, shots,
explosions): keep the MAX_DLIGHTS that matter most for this view at the
start of the scene's list (tr_dlightselect.cpp). The 3D view remembers what
it kept, so the lights near the cutoff don't flicker as their radius jitters;
scenes without a world (menus, HUD models) don't use or change that memory,
and each world scene of a frame has its own, by the order they're drawn in.

Mirror and portal views drawn inside the scene use the same lights: with a
portal surface entity in the scene, lights behind the viewer aren't dropped
(a mirror may show them), and lights near a portal camera rank by their
distance to it.
=====================
*/
static_assert( MAX_DLIGHT_POOL <= DLSEL_MAX_LIGHTS && MAX_DLIGHTS <= DLSEL_MAX_KEEP, "dynamic light selection limits" );

static void R_SelectDlights( const refdef_t *fd ) {
	static dlselSceneHistories_t	worldHistories;
	// tr.frameCount: one more on every RE_BeginFrame, the same for the scenes of a frame
	dlselHistory_t	*history = R_DlightHistoryForScene( &worldHistories, r_dlightPriority->integer != 0,
		!( fd->rdflags & RDF_NOWORLDMODEL ), tr.frameCount );
	const int		count = tr.refdef.num_dlights;
	dlselLight_t	lights[MAX_DLIGHT_POOL];
	dlselView_t		views[DLSEL_MAX_VIEWS];
	int				numViews = 1;
	int				chosen[MAX_DLIGHTS];
	dlight_t		keep[MAX_DLIGHTS];

	if ( count <= MAX_DLIGHTS && !history ) {
		return;
	}
	for ( int i = 0; i < count; i++ ) {
		const dlight_t	*dl = &tr.refdef.dlights[i];

		VectorCopy( dl->origin, lights[i].origin );
		lights[i].radius = dl->radius;
		lights[i].brightness = MAX( dl->color[0], MAX( dl->color[1], dl->color[2] ) );
	}

	VectorCopy( fd->vieworg, views[0].origin );
	VectorCopy( fd->viewaxis[0], views[0].forward );
	views[0].cullBehind = true;
	// R_MirrorViewBySurface draws them only with these settings
	if ( count > MAX_DLIGHTS && !( fd->rdflags & RDF_NOWORLDMODEL ) && !r_noportals->integer && r_fastsky->integer != 1 ) {
		for ( int i = 0; i < tr.refdef.num_entities; i++ ) {
			const refEntity_t	*ent = &tr.refdef.entities[i].e;

			if ( ent->reType != RT_PORTALSURFACE ) {
				continue;
			}
			views[0].cullBehind = false;
			// a portal camera, not a mirror (R_GetPortalOrientations)
			if ( !VectorCompare( ent->oldorigin, ent->origin ) && numViews < DLSEL_MAX_VIEWS ) {
				VectorCopy( ent->oldorigin, views[numViews].origin );
				VectorClear( views[numViews].forward );
				views[numViews].cullBehind = false;
				numViews++;
			}
		}
	}

	// NULL without lights: GCC (-Wmaybe-uninitialized) would take the
	// array, nothing of which is set then, for read uninitialized
	const int numKept = R_DlightSelect( count > 0 ? lights : NULL, count, MAX_DLIGHTS, views, numViews, history, chosen );
	if ( numKept < count ) {
		for ( int i = 0; i < numKept; i++ ) {
			keep[i] = tr.refdef.dlights[chosen[i]];
		}
		Com_Memcpy( tr.refdef.dlights, keep, numKept * sizeof( dlight_t ) );
		tr.refdef.num_dlights = numKept;
	}
}

/*
=====================
RE_AddLightToScene

=====================
*/
void RE_AddLightToScene( const vec3_t org, float intensity, float r, float g, float b ) {
	dlight_t	*dl;

	if (r_newDLights->integer)
	{
		if ( !tr.registered ) {
			return;
		}
		if ( r_numdlights >= R_DlightLimit() ) {
			return;
		}
		//dl = &backEnd.refdef.dlights[r_numdlights++];
		dl = &backEndData->dlights[r_numdlights++];

		dl->mType=DLIGHT_VERTICAL;
		VectorCopy (org, dl->origin);
		dl->color[0] = r;
		dl->color[1] = g;
		dl->color[2] = b;
		if ( intensity <= 0 )
		{
			// projected from viewer
			VectorCopy (tr.viewParms.ori.axis[0], dl->mDirection);
			VectorCopy (tr.viewParms.ori.axis[1], dl->mBasis2);
			VectorCopy (tr.viewParms.ori.axis[2], dl->mBasis3);
			dl->mType=DLIGHT_PROJECTED;
			dl->radius = -intensity;
		}
		else
		{
			dl->radius = intensity;
		}

	//	dl->additive = qtrue;
	}
	else
	{
		RE_AddDynamicLightToScene( org, intensity, r, g, b, qfalse );
	}
}

/*
=====================
RE_AddAdditiveLightToScene

=====================
*/
void RE_AddAdditiveLightToScene( const vec3_t org, float intensity, float r, float g, float b ) {
	RE_AddDynamicLightToScene( org, intensity, r, g, b, qtrue );
}

/*
@@@@@@@@@@@@@@@@@@@@@
RE_RenderScene

Draw a 3D view into a part of the window, then return
to 2D drawing.

Rendering a scene may require multiple views to be rendered
to handle mirrors,
@@@@@@@@@@@@@@@@@@@@@
*/
void RE_RenderScene( const refdef_t *fd ) {
	viewParms_t		parms;
	int64_t			startTime;
	float			xscale, yscale;
	static	int		lastTime = 0;

	if ( !tr.registered ) {
		return;
	}
	GLimp_LogComment( "====== RE_RenderScene =====\n" );

	if ( r_norefresh->integer ) {
		return;
	}

	startTime = Sys_Microseconds();

	if (!tr.world && !( fd->rdflags & RDF_NOWORLDMODEL ) ) {
		ri.Error (ERR_DROP, "R_RenderScene: NULL worldmodel");
	}

	Com_Memcpy( tr.refdef.text, fd->text, sizeof( tr.refdef.text ) );

	// with fractional scale, aspect ratio and positioning may be
	// slightly off because of rounding. It is possible to restore it
	// by adjusting projection matrix.
	xscale = (float)glConfig.vidWidth / glConfig.winWidth;
	yscale = (float)glConfig.vidHeight / glConfig.winHeight;
	tr.refdef.x = (int)roundf(fd->x * xscale);
	tr.refdef.y = (int)roundf(fd->y * yscale);
	tr.refdef.width = (int)roundf(fd->width * xscale);
	tr.refdef.height = (int)roundf(fd->height * yscale);
	tr.refdef.fov_x = fd->fov_x;
	tr.refdef.fov_y = fd->fov_y;

	VectorCopy( fd->vieworg, tr.refdef.vieworg );
	VectorCopy( fd->viewaxis[0], tr.refdef.viewaxis[0] );
	VectorCopy( fd->viewaxis[1], tr.refdef.viewaxis[1] );
	VectorCopy( fd->viewaxis[2], tr.refdef.viewaxis[2] );

	tr.refdef.time = fd->time;
	tr.refdef.frametime = fd->time - lastTime;
	lastTime = fd->time;
	if (tr.refdef.frametime > 500)
	{
		tr.refdef.frametime = 500;
	}
	else if (tr.refdef.frametime < 0)
	{
		tr.refdef.frametime = 0;
	}
	tr.refdef.rdflags = fd->rdflags;
	tr.refdef.motionBlend = R_PostFXMotionBlend( &tr.refdef );

	// copy the areamask data over and note if it has changed, which
	// will force a reset of the visible leafs even if the view hasn't moved
	tr.refdef.areamaskModified = qfalse;
	if ( ! (tr.refdef.rdflags & RDF_NOWORLDMODEL) ) {
		int		areaDiff;
		int		i;

		// compare the area bits
		areaDiff = 0;
		for (i = 0 ; i < MAX_MAP_AREA_BYTES/4 ; i++) {
			areaDiff |= ((int *)tr.refdef.areamask)[i] ^ ((const int *)fd->areamask)[i];
			((int *)tr.refdef.areamask)[i] = ((const int *)fd->areamask)[i];
		}

		if ( areaDiff ) {
			// a door just opened or something
			tr.refdef.areamaskModified = qtrue;
		}
	}


	// derived info

	tr.refdef.floatTime = tr.refdef.time * 0.001;

	tr.refdef.numDrawSurfs = r_firstSceneDrawSurf;
	tr.refdef.drawSurfs = backEndData->drawSurfs;

	tr.refdef.num_entities = r_numentities - r_firstSceneEntity;
	tr.refdef.entities = &backEndData->entities[r_firstSceneEntity];
	tr.refdef.miniEntities = &backEndData->miniEntities[r_firstSceneMiniEntity];

	tr.refdef.num_dlights = r_numdlights - r_firstSceneDlight;
	tr.refdef.dlights = &backEndData->dlights[r_firstSceneDlight];
	R_SelectDlights( fd );

	tr.refdef.numPolys = r_numpolys - r_firstScenePoly;
	tr.refdef.polys = &backEndData->polys[r_firstScenePoly];

	// turn off dynamic lighting globally by clearing all the
	// dlights if it needs to be disabled or if vertex lighting is enabled
	if ( r_dynamiclight->integer == 0 ||
		 r_vertexLight->integer == 1 ) {
		tr.refdef.num_dlights = 0;
	}
	R_SetupLightPass( &tr.refdef );

	// a single frame may have multiple scenes draw inside it --
	// a 3D game view, 3D status bar renderings, 3D menus, etc.
	// They need to be distinguished by the light flare code, because
	// the visibility state for a given surface may be different in
	// each scene / view.
	tr.frameSceneNum++;
	tr.sceneCount++;

	// setup view parms for the initial view
	//
	// set up viewport
	// The refdef takes 0-at-the-top y coordinates, so
	// convert to GL's 0-at-the-bottom space
	//
	Com_Memset( &parms, 0, sizeof( parms ) );
	parms.viewportX = tr.refdef.x;
	parms.viewportY = glConfig.vidHeight - ( tr.refdef.y + tr.refdef.height );
	parms.viewportWidth = tr.refdef.width;
	parms.viewportHeight = tr.refdef.height;
	parms.isPortal = qfalse;

	parms.fovX = tr.refdef.fov_x;
	parms.fovY = tr.refdef.fov_y;

	VectorCopy( fd->vieworg, parms.ori.origin );
	VectorCopy( fd->viewaxis[0], parms.ori.axis[0] );
	VectorCopy( fd->viewaxis[1], parms.ori.axis[1] );
	VectorCopy( fd->viewaxis[2], parms.ori.axis[2] );

	VectorCopy( fd->vieworg, parms.pvsOrigin );

	R_SetupLightShadows( &parms );
	R_RenderView( &parms );

	// the next scene rendered in this frame will tack on after this one
	r_firstSceneDrawSurf = tr.refdef.numDrawSurfs;
	r_firstSceneEntity = r_numentities;
	r_firstSceneMiniEntity = r_numminientities;
	r_firstSceneDlight = r_numdlights;
	r_firstScenePoly = r_numpolys;

	refEntParent = -1;

	RE_RenderWorldEffects();

	tr.frontEndUsec += (int)( Sys_Microseconds() - startTime );
}
