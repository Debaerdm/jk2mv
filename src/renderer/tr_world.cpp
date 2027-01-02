#include "tr_local.h"
#include "../qcommon/cm_public.h"


/*
=================
R_CullTriSurf

Returns true if the grid is completely culled away.
Also sets the clipped hint bit in tess
=================
*/
static qboolean	R_CullTriSurf( srfTriangles_t *cv ) {
	int	boxCull;

	boxCull = R_CullLocalBox( cv->bounds );

	if ( boxCull == CULL_OUT ) {
		return qtrue;
	}
	return qfalse;
}

/*
=================
R_CullGrid

Returns true if the grid is completely culled away.
Also sets the clipped hint bit in tess
=================
*/
static qboolean	R_CullGrid( srfGridMesh_t *cv ) {
	int	boxCull;
	int	sphereCull;

	if ( r_nocurves->integer ) {
		return qtrue;
	}

	if ( tr.currentEntityNum != REFENTITYNUM_WORLD ) {
		sphereCull = R_CullLocalPointAndRadius( cv->localOrigin, cv->meshRadius );
	} else {
		sphereCull = R_CullPointAndRadius( cv->localOrigin, cv->meshRadius );
	}
	boxCull = CULL_OUT;

	// check for trivial reject
	if ( sphereCull == CULL_OUT )
	{
		tr.pc.c_sphere_cull_patch_out++;
		return qtrue;
	}
	// check bounding box if necessary
	else if ( sphereCull == CULL_CLIP )
	{
		tr.pc.c_sphere_cull_patch_clip++;

		boxCull = R_CullLocalBox( cv->meshBounds );

		if ( boxCull == CULL_OUT )
		{
			tr.pc.c_box_cull_patch_out++;
			return qtrue;
		}
		else if ( boxCull == CULL_IN )
		{
			tr.pc.c_box_cull_patch_in++;
		}
		else
		{
			tr.pc.c_box_cull_patch_clip++;
		}
	}
	else
	{
		tr.pc.c_sphere_cull_patch_in++;
	}

	return qfalse;
}


/*
================
R_CullSurface

Tries to back face cull surfaces before they are lighted or
added to the sorting list.

This will also allow mirrors on both sides of a model without recursion.
================
*/
static qboolean	R_CullSurface( surfaceType_t *surface, shader_t *shader ) {
	srfSurfaceFace_t *sface;
	float			d;

	if ( r_nocull->integer ) {
		return qfalse;
	}

	if ( *surface == SF_GRID ) {
		return R_CullGrid( (srfGridMesh_t *)surface );
	}

	if ( *surface == SF_TRIANGLES ) {
		return R_CullTriSurf( (srfTriangles_t *)surface );
	}

	if ( *surface != SF_FACE ) {
		return qfalse;
	}

	if ( shader->cullType == CT_TWO_SIDED ) {
		return qfalse;
	}

	// face culling
	if ( !r_facePlaneCull->integer ) {
		return qfalse;
	}

	sface = ( srfSurfaceFace_t * ) surface;
	d = DotProduct (tr.ori.viewOrigin, sface->plane.normal);

	// don't cull exactly on the plane, because there are levels of rounding
	// through the BSP, ICD, and hardware that may cause pixel gaps if an
	// epsilon isn't allowed here
	if ( shader->cullType == CT_FRONT_SIDED ) {
		if ( d < sface->plane.dist - 8 ) {
			return qtrue;
		}
	} else {
		if ( d > sface->plane.dist + 8 ) {
			return qtrue;
		}
	}

	return qfalse;
}


static int R_DlightFace( srfSurfaceFace_t *face, int dlightBits ) {
	float		d;
	int			i;
	dlight_t	*dl;

	for ( i = 0 ; i < tr.refdef.num_dlights ; i++ ) {
		if ( ! ( dlightBits & ( 1 << i ) ) ) {
			continue;
		}
		dl = &tr.refdef.dlights[i];
		d = DotProduct( dl->origin, face->plane.normal ) - face->plane.dist;
		if ( d < -dl->radius || d > dl->radius ) {
			// dlight doesn't reach the plane
			dlightBits &= ~( 1 << i );
		}
	}

	if ( !dlightBits ) {
		tr.pc.c_dlightSurfacesCulled++;
	}

	face->dlightBits[ tr.smpFrame ] = dlightBits;
	return dlightBits;
}

static int R_DlightGrid( srfGridMesh_t *grid, int dlightBits ) {
	int			i;
	dlight_t	*dl;

	for ( i = 0 ; i < tr.refdef.num_dlights ; i++ ) {
		if ( ! ( dlightBits & ( 1 << i ) ) ) {
			continue;
		}
		dl = &tr.refdef.dlights[i];
		if ( dl->origin[0] - dl->radius > grid->meshBounds[1][0]
			|| dl->origin[0] + dl->radius < grid->meshBounds[0][0]
			|| dl->origin[1] - dl->radius > grid->meshBounds[1][1]
			|| dl->origin[1] + dl->radius < grid->meshBounds[0][1]
			|| dl->origin[2] - dl->radius > grid->meshBounds[1][2]
			|| dl->origin[2] + dl->radius < grid->meshBounds[0][2] ) {
			// dlight doesn't reach the bounds
			dlightBits &= ~( 1 << i );
		}
	}

	if ( !dlightBits ) {
		tr.pc.c_dlightSurfacesCulled++;
	}

	grid->dlightBits[ tr.smpFrame ] = dlightBits;
	return dlightBits;
}


static int R_DlightTrisurf( srfTriangles_t *surf, int dlightBits ) {
	// FIXME: more dlight culling to trisurfs...
	surf->dlightBits[ tr.smpFrame ] = dlightBits;
	return dlightBits;
#if 0
	int			i;
	dlight_t	*dl;

	for ( i = 0 ; i < tr.refdef.num_dlights ; i++ ) {
		if ( ! ( dlightBits & ( 1 << i ) ) ) {
			continue;
		}
		dl = &tr.refdef.dlights[i];
		if ( dl->origin[0] - dl->radius > grid->meshBounds[1][0]
			|| dl->origin[0] + dl->radius < grid->meshBounds[0][0]
			|| dl->origin[1] - dl->radius > grid->meshBounds[1][1]
			|| dl->origin[1] + dl->radius < grid->meshBounds[0][1]
			|| dl->origin[2] - dl->radius > grid->meshBounds[1][2]
			|| dl->origin[2] + dl->radius < grid->meshBounds[0][2] ) {
			// dlight doesn't reach the bounds
			dlightBits &= ~( 1 << i );
		}
	}

	if ( !dlightBits ) {
		tr.pc.c_dlightSurfacesCulled++;
	}

	grid->dlightBits[ tr.smpFrame ] = dlightBits;
	return dlightBits;
#endif
}

/*
====================
R_DlightSurface

The given surface is going to be drawn, and it touches a leaf
that is touched by one or more dlights, so try to throw out
more dlights if possible.
====================
*/
static int R_DlightSurface( msurface_t *surf, int dlightBits ) {
	if ( *surf->data == SF_FACE ) {
		dlightBits = R_DlightFace( (srfSurfaceFace_t *)surf->data, dlightBits );
	} else if ( *surf->data == SF_GRID ) {
		dlightBits = R_DlightGrid( (srfGridMesh_t *)surf->data, dlightBits );
	} else if ( *surf->data == SF_TRIANGLES ) {
		dlightBits = R_DlightTrisurf( (srfTriangles_t *)surf->data, dlightBits );
	} else {
		dlightBits = 0;
	}

	if ( dlightBits ) {
		tr.pc.c_dlightSurfaces++;
	}

	return dlightBits;
}



/*
=============================================================

	LIGHTS OF r_dlightMode 2 (tr_lightpass.cpp)

=============================================================
*/

static mnode_t *R_PointInLeaf( const vec3_t p );
static const byte *R_ClusterPVS( int cluster );

/*
==================
R_LightPassCluster

Where the light is, -1 when that is in a wall: a blade goes through them, so
its start is tried too
==================
*/
int R_LightPassCluster( const dlight_t *dl ) {
	const int cluster = R_PointInLeaf( dl->origin )->cluster;

	return cluster >= 0 ? cluster : R_PointInLeaf( dl->shape.start )->cluster;
}

// Without shadows, a light also shines through walls. This keeps it out of
// the rooms that nothing around the light can be seen from.
static bool R_LightSeesLeaf( const dlight_t *dl, const mnode_t *leaf ) {
	if ( dl->cluster < 0 || leaf->cluster < 0 || leaf->cluster >= tr.world->numClusters ) {
		return true;
	}
	return ( R_ClusterPVS( dl->cluster )[leaf->cluster >> 3] & ( 1 << ( leaf->cluster & 7 ) ) ) != 0;
}

static int R_LightPassLeaf( const mnode_t *leaf ) {
	const vec3_t	*bounds = tr.refdef.lightBounds;
	int				bits = 0;

	for ( int i = 0; i < 3; i++ ) {
		if ( leaf->maxs[i] < bounds[0][i] || leaf->mins[i] > bounds[1][i] ) {
			return 0;
		}
	}
	for ( int i = 0; i < tr.refdef.num_dlights; i++ ) {
		const dlight_t *dl = &tr.refdef.dlights[i];

		if ( R_LightTouchesBox( &dl->shape, leaf->mins, leaf->maxs ) && R_LightSeesLeaf( dl, leaf ) ) {
			bits |= 1U << i;
		}
	}
	return bits;
}

/*
==================
R_LightPassSurface

Adds the lights of a leaf that touch the surface to those of the other
leaves it is in. They don't depend on the view: the mirror views of a scene,
which draw with the bits of its last view, get the same ones. Returns all
the lights of the surface.
==================
*/
static int R_LightPassSurface( msurface_t *surf, int leafBits ) {
	const vec3_t	*bounds;
	const cplane_t	*plane = NULL;
	int				*bits;

	switch ( *surf->data ) {
	case SF_FACE: {
		srfSurfaceFace_t *face = (srfSurfaceFace_t *)surf->data;

		bits = &face->dlightBits[tr.smpFrame];
		bounds = face->bounds;
		plane = surf->shader->cullType == CT_FRONT_SIDED ? &face->plane : NULL;
		break;
	}
	case SF_GRID:
		bits = &( (srfGridMesh_t *)surf->data )->dlightBits[tr.smpFrame];
		bounds = ( (srfGridMesh_t *)surf->data )->meshBounds;
		break;
	case SF_TRIANGLES:
		bits = &( (srfTriangles_t *)surf->data )->dlightBits[tr.smpFrame];
		bounds = ( (srfTriangles_t *)surf->data )->bounds;
		break;
	default:
		return 0;
	}

	if ( surf->lightScene != tr.sceneCount ) {
		surf->lightScene = tr.sceneCount;
		*bits = 0;
	}
	leafBits &= ~*bits;
	for ( int i = 0; leafBits && i < tr.refdef.num_dlights; i++ ) {
		const lightShape_t *shape = &tr.refdef.dlights[i].shape;

		if ( ( leafBits & ( 1U << i ) ) && R_LightTouchesBox( shape, bounds[0], bounds[1] ) &&
			!( plane && R_LightBehindPlane( shape, plane->normal, plane->dist ) ) ) {
			*bits |= 1U << i;
		}
	}
	return *bits;
}

/*
==================
R_LightPassModel

The lights of a model within radius of its origin. qfalse when only its
shadows are wanted, and it casts none.
==================
*/
qboolean R_LightPassModel( trRefEntity_t *ent, float radius ) {
	const mnode_t *leaf = NULL;

	ent->dlightBits = 0;
	for ( int i = 0; i < tr.refdef.num_dlights; i++ ) {
		const dlight_t *dl = &tr.refdef.dlights[i];

		if ( !R_LightTouchesSphere( &dl->shape, ent->e.origin, radius ) ) {
			continue;
		}
		if ( !leaf ) {
			leaf = R_PointInLeaf( ent->e.origin );
		}
		if ( R_LightSeesLeaf( dl, leaf ) ) {
			ent->dlightBits |= 1U << i;
		}
	}
	return (qboolean)( !tr.numShadowLights || ( ent->dlightBits & tr.refdef.shadowLights ) );
}

/*
=============================================================

	WHAT CASTS THEIR SHADOWS (tr_lightshadow.cpp)

=============================================================
*/

// shadowSurf of a surface that isn't in the surfaces of the scene
#define SHADOW_WAITING	-1		// it will be when a light gets to it
#define SHADOW_NEVER	-2		// it casts none, or there is no room

/*
==================
R_OpenPart

How far the line from start along dir goes before it enters a wall: to when
there is none. from and to are parts of dir.
==================
*/
static float R_OpenPart( const mnode_t *node, const vec3_t start, const vec3_t dir, float from, float to ) {
	while ( node->contents == -1 ) {
		const cplane_t	*plane = node->plane;
		const float		distance = DotProduct( start, plane->normal ) - plane->dist;
		const float		slope = DotProduct( dir, plane->normal );
		const float		d1 = distance + from * slope, d2 = distance + to * slope;
		const int		side = d1 > 0.0f ? 0 : 1;

		if ( ( d1 > 0.0f ) != ( d2 > 0.0f ) ) {
			const float	middle = Com_Clamp( from, to, from + ( to - from ) * d1 / ( d1 - d2 ) );
			const float	open = R_OpenPart( node->children[side], start, dir, from, middle );

			if ( open < middle ) {
				return open;
			}
			from = middle;
			node = node->children[!side];
		} else {
			node = node->children[side];
		}
	}
	return node->cluster < 0 ? from : to;
}

/*
==================
R_SetShadowOrigin

Where the shadows of a light start: the middle of its blade, or of the part
of it that is out of the walls
==================
*/
void R_SetShadowOrigin( dlight_t *dl, float pointSpread ) {
	const float		*start = dl->shape.start, *blade = dl->shape.blade;
	lightShadow_t	*shadow = &dl->shadow;

	if ( VectorLengthSquared( blade ) < 1.0f ) {
		VectorCopy( start, shadow->origin );
		VectorSet( shadow->spread, 0.0f, 0.0f, pointSpread );
		return;
	}
	float	first = 0.0f, open = R_OpenPart( tr.world->nodes, start, blade, 0.0f, 1.0f );

	if ( open <= 0.0f ) {
		// the hand is in a wall, maybe not the other end
		vec3_t end, back;

		VectorAdd( start, blade, end );
		VectorNegate( blade, back );
		open = R_OpenPart( tr.world->nodes, end, back, 0.0f, 1.0f );
		first = 1.0f - open;
		if ( open <= 0.0f ) {
			first = 0.0f;
			open = 1.0f;
		}
	}
	VectorMA( start, first + 0.5f * open, blade, shadow->origin );
	VectorScale( blade, 0.5f * open, shadow->spread );
}

// is there a place that the light and the view can both see?
static bool R_LightInSight( const dlight_t *dl ) {
	const int	cluster = R_PointInLeaf( tr.viewParms.pvsOrigin )->cluster;

	if ( dl->cluster < 0 || cluster < 0 || !tr.world->vis ) {
		return true;
	}
	const byte	*fromLight = R_ClusterPVS( dl->cluster ), *fromView = R_ClusterPVS( cluster );

	for ( int i = 0; i < tr.world->clusterBytes; i++ ) {
		if ( fromLight[i] & fromView[i] ) {
			return true;
		}
	}
	return false;
}

/*
==================
R_ShadowScore

How much the shadows of a light matter in the view of tr.viewParms: how large
its sphere looks there. Goes down to 0 before it leaves the view.
==================
*/
float R_ShadowScore( const dlight_t *dl ) {
	const float	*center = dl->shape.center;
	const float	radius = dl->shape.radius;
	float		inside = radius;

	for ( int i = 0; i < 4; i++ ) {
		const cplane_t	*plane = &tr.viewParms.frustum[i];
		const float		distance = DotProduct( center, plane->normal ) - plane->dist + radius;

		inside = MIN( inside, distance );
	}
	if ( inside <= 0.0f || !R_LightInSight( dl ) ) {
		return 0.0f;
	}
	const float	distance = Distance( center, tr.viewParms.ori.origin );
	const float	bright = MAX( dl->color[0], MAX( dl->color[1], dl->color[2] ) );

	return radius / MAX( distance, 0.25f * radius ) * MIN( 2.0f * inside / radius, 1.0f ) * Com_Clamp( 0.0f, 1.0f, bright );
}

static void R_AddShadowWorldSurface( msurface_t *surf, int slots ) {
	const vec3_t	*bounds;
	const cplane_t	*plane = NULL;

	if ( surf->shadowScene != tr.sceneCount ) {
		surf->shadowScene = tr.sceneCount;
		surf->shadowSurf = R_ShadowShader( surf->shader ) ? SHADOW_WAITING : SHADOW_NEVER;
	}
	if ( surf->shadowSurf == SHADOW_NEVER ) {
		return;
	}
	switch ( *surf->data ) {
	case SF_FACE:
		bounds = ( (srfSurfaceFace_t *)surf->data )->bounds;
		// the other side of a wall has its own face
		plane = surf->shader->cullType == CT_FRONT_SIDED ? &( (srfSurfaceFace_t *)surf->data )->plane : NULL;
		break;
	case SF_GRID:
		bounds = ( (srfGridMesh_t *)surf->data )->meshBounds;
		break;
	case SF_TRIANGLES:
		bounds = ( (srfTriangles_t *)surf->data )->bounds;
		break;
	default:
		surf->shadowSurf = SHADOW_NEVER;
		return;
	}
	for ( int i = 0; i < tr.numShadowLights; i++ ) {
		const dlight_t *dl = tr.shadowLights[i];

		if ( ( slots & ( 1 << i ) ) && ( !R_LightTouchesBox( &dl->shape, bounds[0], bounds[1] ) ||
			( plane && DotProduct( dl->shadow.origin, plane->normal ) <= plane->dist ) ) ) {
			slots &= ~( 1 << i );
		}
	}
	if ( !slots ) {
		return;
	}
	if ( surf->shadowSurf == SHADOW_WAITING ) {
		surf->shadowSurf = R_AddShadowSurf( surf->data, R_ShadowShader( surf->shader ), REFENTITYNUM_WORLD, slots );
		if ( surf->shadowSurf < 0 ) {
			surf->shadowSurf = SHADOW_NEVER;
		}
	} else {
		R_AddShadowSlots( surf->shadowSurf, slots );
	}
}

static void R_AddShadowNode( const mnode_t *node, int slots ) {
	while ( node->contents == -1 ) {
		int front = 0, back = 0;

		for ( int i = 0; i < tr.numShadowLights; i++ ) {
			if ( slots & ( 1 << i ) ) {
				const lightShape_t	*shape = &tr.shadowLights[i]->shape;
				const float			distance = DotProduct( shape->center, node->plane->normal ) - node->plane->dist;

				front |= ( distance > -shape->radius ) << i;
				back |= ( distance < shape->radius ) << i;
			}
		}
		if ( front && back ) {
			R_AddShadowNode( node->children[0], front );
		}
		node = node->children[back ? 1 : 0];
		slots = back ? back : front;
	}

	for ( int i = 0; i < tr.numShadowLights; i++ ) {
		const dlight_t *dl = tr.shadowLights[i];

		if ( ( slots & ( 1 << i ) ) && ( !R_LightTouchesBox( &dl->shape, node->mins, node->maxs ) ||
			!R_LightSeesLeaf( dl, node ) ) ) {
			slots &= ~( 1 << i );
		}
	}
	for ( int i = 0; slots && i < node->nummarksurfaces; i++ ) {
		R_AddShadowWorldSurface( node->firstmarksurface[i], slots );
	}
}

// the walls around the lights of tr.shadowLights
void R_AddShadowWorld( void ) {
	R_AddShadowNode( tr.world->nodes, ( 1 << tr.numShadowLights ) - 1 );
}

// a door, a lift...
void R_AddShadowBrushModel( const trRefEntity_t *ent ) {
	const bmodel_t	*bmodel = tr.currentModel->bmodel;
	const float		radius = 0.5f * Distance( bmodel->bounds[0], bmodel->bounds[1] );
	vec3_t			center;
	int				slots = 0;

	VectorCopy( ent->e.origin, center );
	for ( int i = 0; i < 3; i++ ) {
		VectorMA( center, 0.5f * ( bmodel->bounds[0][i] + bmodel->bounds[1][i] ), ent->e.axis[i], center );
	}
	for ( int i = 0; i < tr.numShadowLights; i++ ) {
		slots |= R_LightTouchesSphere( &tr.shadowLights[i]->shape, center, radius ) << i;
	}
	for ( int i = 0; slots && i < bmodel->numSurfaces; i++ ) {
		const msurface_t	*surf = bmodel->firstSurface + i;
		const surfaceType_t	type = *surf->data;
		const shader_t		*shader = R_ShadowShader( surf->shader );

		if ( shader && ( type == SF_FACE || type == SF_GRID || type == SF_TRIANGLES ) ) {
			R_AddShadowSurf( surf->data, shader, tr.currentEntityNum, slots );
		}
	}
}

/*
======================
R_AddWorldSurface
======================
*/
static void R_AddWorldSurface( msurface_t *surf, int dlightBits ) {
	// another leaf of a surface already in this view may bring other
	// lights. A brush model has its own already (R_DlightBmodel).
	if ( tr.refdef.lightPass && tr.currentEntityNum == REFENTITYNUM_WORLD ) {
		dlightBits = R_LightPassSurface( surf, dlightBits );
	}

	if ( surf->viewCount == tr.viewCount ) {
		return;		// already in this view
	}

	surf->viewCount = tr.viewCount;
	// FIXME: bmodel fog?

	// try to cull before dlighting or adding
	if ( R_CullSurface( surf->data, surf->shader ) ) {
		return;
	}

	// check for dlighting
	if ( tr.refdef.lightPass ) {
		dlightBits = ( dlightBits != 0 );
	} else if ( dlightBits ) {
		dlightBits = R_DlightSurface( surf, dlightBits );
		dlightBits = ( dlightBits != 0 );
	}

	R_AddDrawSurf( surf->data, surf->shader, surf->fogIndex, dlightBits );
}

/*
=============================================================

	BRUSH MODELS

=============================================================
*/

/*
=================
R_AddBrushModelSurfaces
=================
*/
void R_AddBrushModelSurfaces ( trRefEntity_t *ent ) {
	bmodel_t	*bmodel;
	int			clip;
	model_t		*pModel;
	int			i;

	pModel = R_GetModelByHandle( ent->e.hModel );

	bmodel = pModel->bmodel;

	clip = R_CullLocalBox( bmodel->bounds );
	if ( clip == CULL_OUT ) {
		return;
	}

	R_DlightBmodel( bmodel );

	for ( i = 0 ; i < bmodel->numSurfaces ; i++ ) {
		R_AddWorldSurface( bmodel->firstSurface + i, tr.currentEntity->needDlights );
	}
}

float GetQuadArea( vec3_t v1, vec3_t v2, vec3_t v3, vec3_t v4 )
{
	vec3_t	vec1, vec2, dis1, dis2;

	// Get area of tri1
	VectorSubtract( v1, v2, vec1 );
	VectorSubtract( v1, v4, vec2 );
	CrossProduct( vec1, vec2, dis1 );
	VectorScale( dis1, 0.25f, dis1 );

	// Get area of tri2
	VectorSubtract( v3, v2, vec1 );
	VectorSubtract( v3, v4, vec2 );
	CrossProduct( vec1, vec2, dis2 );
	VectorScale( dis2, 0.25f, dis2 );

	// Return addition of disSqr of each tri area
	return ( dis1[0] * dis1[0] + dis1[1] * dis1[1] + dis1[2] * dis1[2] +
				dis2[0] * dis2[0] + dis2[1] * dis2[1] + dis2[2] * dis2[2] );
}

void RE_GetBModelVerts( int bmodelIndex, vec3_t *verts, vec3_t normal )
{
	msurface_t			*surfs;
	srfSurfaceFace_t	*face;
	bmodel_t			*bmodel;
	model_t				*pModel;
	int					i;
	//	Not sure if we really need to track the best two candidates
	int					maxDist[2]={0,0};
	int					maxIndx[2]={0,0};
	int					dist = 0;
	float				dot1, dot2;

	pModel = R_GetModelByHandle( bmodelIndex );
	bmodel = pModel->bmodel;

	if (!bmodel)
	{
		ri.Error(ERR_DROP, "RE_GetBModelVerts: non-brush model");
	}

	if (bmodel->numSurfaces == 0)
	{
		ri.Error(ERR_DROP, "RE_GetBModelVerts: model has no surfaces");
	}

	// Loop through all surfaces on the brush and find the best two candidates
	for ( i = 0 ; i < bmodel->numSurfaces; i++ )
	{
		surfs = bmodel->firstSurface + i;
		face = ( srfSurfaceFace_t *)surfs->data;

		// It seems that the safest way to handle this is by finding the area of the faces
		dist = GetQuadArea( face->points[0], face->points[1], face->points[2], face->points[3] );

		// Check against the highest max
		if ( dist > maxDist[0] )
		{
			// Shuffle our current maxes down
			maxDist[1] = maxDist[0];
			maxIndx[1] = maxIndx[0];

			maxDist[0] = dist;
			maxIndx[0] = i;
		}
		// Check against the second highest max
		else if ( dist >= maxDist[1] )
		{
			// just stomp the old
			maxDist[1] = dist;
			maxIndx[1] = i;
		}
	}

	// Hopefully we've found two best case candidates.  Now we should see which of these faces the viewer
	surfs = bmodel->firstSurface + maxIndx[0];
	face = ( srfSurfaceFace_t *)surfs->data;
	dot1 = DotProduct( face->plane.normal, tr.refdef.viewaxis[0] );

	surfs = bmodel->firstSurface + maxIndx[1];
	face = ( srfSurfaceFace_t *)surfs->data;
	dot2 = DotProduct( face->plane.normal, tr.refdef.viewaxis[0] );

	if ( dot2 < dot1 && dot2 < 0.0f )
	{
		i = maxIndx[1]; // use the second face
	}
	else if ( dot1 < dot2 && dot1 < 0.0f )
	{
		i = maxIndx[0]; // use the first face
	}
	else
	{ // Possibly only have one face, so may as well use the first face, which also should be the best one
		//i = rand() & 1; // ugh, we don't know which to use.  I'd hope this would never happen
		i = maxIndx[0]; // use the first face
	}

	surfs = bmodel->firstSurface + i;
	face = ( srfSurfaceFace_t *)surfs->data;

	for ( int t = 0; t < 4; t++ )
	{
		VectorCopy(	face->points[t], verts[t] );
	}
}

/*
=============================================================

	WORLD MODEL

=============================================================
*/


/*
================
R_RecursiveWorldNode
================
*/
static void R_RecursiveWorldNode( mnode_t *node, int planeBits, unsigned int dlightBits ) {

	do {
		unsigned int	newDlights[2];

		// if the node wasn't marked as potentially visible, exit
		if (node->visframe != tr.visCount) {
			return;
		}

		// if the bounding volume is outside the frustum, nothing
		// inside can be visible OPTIMIZE: don't do this all the way to leafs?

		if ( !r_nocull->integer ) {
			int		r;

			if ( planeBits & 1 ) {
				r = BoxOnPlaneSide(node->mins, node->maxs, &tr.viewParms.frustum[0]);
				if (r == 2) {
					return;						// culled
				}
				if ( r == 1 ) {
					planeBits &= ~1;			// all descendants will also be in front
				}
			}

			if ( planeBits & 2 ) {
				r = BoxOnPlaneSide(node->mins, node->maxs, &tr.viewParms.frustum[1]);
				if (r == 2) {
					return;						// culled
				}
				if ( r == 1 ) {
					planeBits &= ~2;			// all descendants will also be in front
				}
			}

			if ( planeBits & 4 ) {
				r = BoxOnPlaneSide(node->mins, node->maxs, &tr.viewParms.frustum[2]);
				if (r == 2) {
					return;						// culled
				}
				if ( r == 1 ) {
					planeBits &= ~4;			// all descendants will also be in front
				}
			}

			if ( planeBits & 8 ) {
				r = BoxOnPlaneSide(node->mins, node->maxs, &tr.viewParms.frustum[3]);
				if (r == 2) {
					return;						// culled
				}
				if ( r == 1 ) {
					planeBits &= ~8;			// all descendants will also be in front
				}
			}

		}

		if ( node->contents != -1 ) {
			break;
		}

		// node is just a decision point, so go down both sides
		// since we don't care about sort orders, just go positive to negative

		// determine which dlights are needed
		newDlights[0] = 0;
		newDlights[1] = 0;
		if ( dlightBits ) {
			int	i;

			for ( i = 0 ; i < tr.refdef.num_dlights ; i++ ) {
				dlight_t	*dl;
				float		dist;

				if ( dlightBits & ( 1 << i ) ) {
					dl = &tr.refdef.dlights[i];
					dist = DotProduct( dl->origin, node->plane->normal ) - node->plane->dist;

					if ( dist > -dl->radius ) {
						newDlights[0] |= ( 1 << i );
					}
					if ( dist < dl->radius ) {
						newDlights[1] |= ( 1 << i );
					}
				}
			}
		}

		// recurse down the children, front side first
		R_RecursiveWorldNode (node->children[0], planeBits, newDlights[0] );

		// tail recurse
		node = node->children[1];
		dlightBits = newDlights[1];
	} while ( 1 );

	{
		// leaf node, so add mark surfaces
		int			c;
		msurface_t	*surf, **mark;

		tr.pc.c_leafs++;

		// add to z buffer bounds
		if ( node->mins[0] < tr.viewParms.visBounds[0][0] ) {
			tr.viewParms.visBounds[0][0] = node->mins[0];
		}
		if ( node->mins[1] < tr.viewParms.visBounds[0][1] ) {
			tr.viewParms.visBounds[0][1] = node->mins[1];
		}
		if ( node->mins[2] < tr.viewParms.visBounds[0][2] ) {
			tr.viewParms.visBounds[0][2] = node->mins[2];
		}

		if ( node->maxs[0] > tr.viewParms.visBounds[1][0] ) {
			tr.viewParms.visBounds[1][0] = node->maxs[0];
		}
		if ( node->maxs[1] > tr.viewParms.visBounds[1][1] ) {
			tr.viewParms.visBounds[1][1] = node->maxs[1];
		}
		if ( node->maxs[2] > tr.viewParms.visBounds[1][2] ) {
			tr.viewParms.visBounds[1][2] = node->maxs[2];
		}

		if ( tr.refdef.lightPass ) {
			dlightBits = R_LightPassLeaf( node );
		}

		// add the individual surfaces
		mark = node->firstmarksurface;
		c = node->nummarksurfaces;
		while (c--) {
			// the surface may have already been added if it
			// spans multiple leafs
			surf = *mark;
			R_AddWorldSurface( surf, dlightBits );
			mark++;
		}
	}

}


/*
===============
R_PointInLeaf
===============
*/
static mnode_t *R_PointInLeaf( const vec3_t p ) {
	mnode_t		*node;
	float		d;
	cplane_t	*plane;

	if ( !tr.world ) {
		ri.Error (ERR_DROP, "R_PointInLeaf: bad model");
	}

	node = tr.world->nodes;
	while( 1 ) {
		if (node->contents != -1) {
			break;
		}
		plane = node->plane;
		d = DotProduct (p,plane->normal) - plane->dist;
		if (d > 0) {
			node = node->children[0];
		} else {
			node = node->children[1];
		}
	}

	return node;
}

/*
==============
R_ClusterPVS
==============
*/
static const byte *R_ClusterPVS (int cluster) {
	if (!tr.world || !tr.world->vis || cluster < 0 || cluster >= tr.world->numClusters ) {
		return tr.world->novis;
	}

	return tr.world->vis + cluster * tr.world->clusterBytes;
}

/*
=================
R_inPVS
=================
*/
qboolean R_inPVS( const vec3_t p1, const vec3_t p2 ) {
	mnode_t *leaf;
	byte	*vis;

	leaf = R_PointInLeaf( p1 );
	vis = CM_ClusterPVS( leaf->cluster );
	leaf = R_PointInLeaf( p2 );

	if ( !(vis[leaf->cluster>>3] & (1<<(leaf->cluster&7))) ) {
		return qfalse;
	}
	return qtrue;
}

/*
===============
R_MarkLeaves

Mark the leaves and nodes that are in the PVS for the current
cluster
===============
*/
static void R_MarkLeaves (void) {
	const byte	*vis;
	mnode_t	*leaf, *parent;
	int		i;
	int		cluster;

	// lockpvs lets designers walk around to determine the
	// extent of the current pvs
	if ( r_lockpvs->integer ) {
		return;
	}

	// current viewcluster
	leaf = R_PointInLeaf( tr.viewParms.pvsOrigin );
	cluster = leaf->cluster;

	// if the cluster is the same and the area visibility matrix
	// hasn't changed, we don't need to mark everything again

	// if r_showcluster was just turned on, remark everything
	if ( tr.viewCluster == cluster && !tr.refdef.areamaskModified
		&& !r_showcluster->modified ) {
		return;
	}

	if ( r_showcluster->modified || r_showcluster->integer ) {
		r_showcluster->modified = qfalse;
		if ( r_showcluster->integer ) {
			ri.Printf( PRINT_ALL, "cluster:%i  area:%i\n", cluster, leaf->area );
		}
	}

	tr.visCount++;
	tr.viewCluster = cluster;

	if ( r_novis->integer || tr.viewCluster == -1 ) {
		for (i=0 ; i<tr.world->numnodes ; i++) {
			if (tr.world->nodes[i].contents != CONTENTS_SOLID) {
				tr.world->nodes[i].visframe = tr.visCount;
			}
		}
		return;
	}

	vis = R_ClusterPVS (tr.viewCluster);

	for (i=0,leaf=tr.world->nodes ; i<tr.world->numnodes ; i++, leaf++) {
		cluster = leaf->cluster;
		if ( cluster < 0 || cluster >= tr.world->numClusters ) {
			continue;
		}

		// check general pvs
		if ( !(vis[cluster>>3] & (1<<(cluster&7))) ) {
			continue;
		}

		// check for door connection
		if ( leaf->area >= 8 * (int)ARRAY_LEN(tr.refdef.areamask) ||
			 (tr.refdef.areamask[leaf->area>>3] & (1<<(leaf->area&7)) ) ) {
			continue;		// not visible
		}

		parent = leaf;
		do {
			if (parent->visframe == tr.visCount)
				break;
			parent->visframe = tr.visCount;
			parent = parent->parent;
		} while (parent);
	}
}


/*
=============
R_AddWorldSurfaces
=============
*/
void R_AddWorldSurfaces (void) {
	unsigned int dlightBits;

	if ( !r_drawworld->integer ) {
		return;
	}

	if ( tr.refdef.rdflags & RDF_NOWORLDMODEL ) {
		return;
	}

	tr.currentEntityNum = REFENTITYNUM_WORLD;
	tr.shiftedEntityNum = tr.currentEntityNum << QSORT_ENTITYNUM_SHIFT;

	// determine which leaves are in the PVS / areamask
	R_MarkLeaves ();

	// clear out the visible min/max
	ClearBounds( tr.viewParms.visBounds[0], tr.viewParms.visBounds[1] );

	// perform frustum culling and add all the potentially visible surfaces.
	// MAX_DLIGHTS lights need the full mask: 1U << 32 is undefined and gives
	// 0 on x86, which switched off all world dynamic lighting
	if ( tr.refdef.lightPass ) {
		dlightBits = 0;		// each leaf finds its own (R_LightPassLeaf)
	} else if ( tr.refdef.num_dlights >= MAX_DLIGHTS ) {
		tr.refdef.num_dlights = MAX_DLIGHTS;
		dlightBits = -1;
	} else {
		dlightBits = ( 1U << tr.refdef.num_dlights ) - 1;
	}

	R_RecursiveWorldNode( tr.world->nodes, 15, dlightBits );
}
