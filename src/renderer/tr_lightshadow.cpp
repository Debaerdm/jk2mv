// tr_lightshadow.cpp -- r_dlightShadows: the shadows of r_dlightMode 2
//
// The lights that matter most for the view, sabers first of all, get a shadow
// map: what they see in the six directions, in squares of one depth texture
// (tr_shadowcube.h), drawn before the views of the scene. The light pass
// (tr_lightpass.cpp) looks up in it what stands between the light and a pixel.
//   - It is seen from the middle of the blade, or of the part of it that is
//     out of the walls: no light comes out on the other side of a wall.
//   - Everything solid casts a shadow: walls, doors, models, and the body of
//     the player in the first person view. Grates and leaves keep their
//     holes. The sky, glass, decals, effects and fading bodies cast none.
//   - The surfaces of all entities go to the world on the CPU, once for all
//     lights, and are drawn together: a few draws for a light, whatever is
//     around it.

#include "tr_local.h"
#include "../ghoul2/G2_local.h"

cvar_t	*r_dlightShadows;

// texels across a side: half a unit at the reach of a saber
#define SHADOW_MAP_SIZE		512

// a light without a blade still isn't a point: half its height
#define POINT_SPREAD		5.0f

// Sort key of a surface: entity, lights it casts a shadow for, shader. That
// of the plain solid ones is tr.defaultShader.
#define SHADOW_ENTITY_SHIFT	22
#define SHADOW_SLOTS_SHIFT	14

// the rest of the surfaces of the frame is for the views
#define MAX_SHADOW_SURFS	( MAX_DRAWSURFS / 2 )

// what waits to be drawn
#define STREAM_VERTEXES		8192		// RB_AddShadowIndexes needs less than 32768
#define STREAM_INDEXES		32768

static PFNGLGENFRAMEBUFFERSPROC			qglGenFramebuffers;
static PFNGLDELETEFRAMEBUFFERSPROC		qglDeleteFramebuffers;
static PFNGLBINDFRAMEBUFFERPROC			qglBindFramebuffer;
static PFNGLFRAMEBUFFERTEXTURE2DPROC	qglFramebufferTexture2D;
static PFNGLCHECKFRAMEBUFFERSTATUSPROC	qglCheckFramebufferStatus;
static PFNGLGENSAMPLERSPROC				qglGenSamplers;
static PFNGLDELETESAMPLERSPROC			qglDeleteSamplers;
static PFNGLBINDSAMPLERPROC				qglBindSampler;
static PFNGLSAMPLERPARAMETERIPROC		qglSamplerParameteri;

// Apple's OpenGL headers declare the functions of GL 1.5, not their types
typedef void ( APIENTRY *genBuffersProc_t )( GLsizei n, GLuint *buffers );
typedef void ( APIENTRY *deleteBuffersProc_t )( GLsizei n, const GLuint *buffers );
typedef void ( APIENTRY *bindBufferProc_t )( GLenum target, GLuint buffer );
typedef void ( APIENTRY *bufferDataProc_t )( GLenum target, GLsizeiptr size, const void *data, GLenum usage );

static genBuffersProc_t					qglGenBuffers;
static deleteBuffersProc_t				qglDeleteBuffers;
static bindBufferProc_t					qglBindBuffer;
static bufferDataProc_t					qglBufferData;

static struct {
	qboolean	failed;
	int			lights;			// with room in the texture, 0 before it is made
	int			size;			// of a side
	GLuint		texture, fbo;
	GLuint		depthSampler;	// reads the depths themselves, 0 when unsupported
	GLuint		vertexes;		// buffer for those of the stream, 0 when unsupported
	qboolean	depthClamp;
} maps;

static struct {
	const lightShadow_t	*lights[SHADOW_MAX_LIGHTS];		// by slot, NULL without one
	vec3_t				xyz[STREAM_VERTEXES + 1];		// in the world. RB_ShadowVertexes writes one float more
	int					numVertexes;
	unsigned short		indexes[SHADOW_MAX_LIGHTS][SHADOW_SIDES][STREAM_INDEXES];
	int					numIndexes[SHADOW_MAX_LIGHTS][SHADOW_SIDES];
} stream;

/*
=============================================================

	THE TEXTURE

=============================================================
*/

static qboolean R_ShadowFunctions( int version ) {
	const qboolean core = (qboolean)( version >= 30 || GL_CheckForExtension( "GL_ARB_framebuffer_object" ) );
	GLint units = 0;

	qglGetIntegerv( GL_MAX_TEXTURE_IMAGE_UNITS, &units );
	if ( units <= SHADOW_DEPTH_UNIT || !qglActiveTextureARB ||
		( !core && !GL_CheckForExtension( "GL_EXT_framebuffer_object" ) ) ) {
		return qfalse;
	}
#define SHADOW_PROC( name ) q##name = ( decltype( q##name ) )WIN_GL_GetProcAddress( core ? #name : #name "EXT" )
	SHADOW_PROC( glGenFramebuffers );
	SHADOW_PROC( glDeleteFramebuffers );
	SHADOW_PROC( glBindFramebuffer );
	SHADOW_PROC( glFramebufferTexture2D );
	SHADOW_PROC( glCheckFramebufferStatus );
#undef SHADOW_PROC
	if ( !qglGenFramebuffers || !qglDeleteFramebuffers || !qglBindFramebuffer || !qglFramebufferTexture2D ||
		!qglCheckFramebufferStatus ) {
		return qfalse;
	}

	if ( version >= 33 || GL_CheckForExtension( "GL_ARB_sampler_objects" ) ) {
		qglGenSamplers = (PFNGLGENSAMPLERSPROC)WIN_GL_GetProcAddress( "glGenSamplers" );
		qglDeleteSamplers = (PFNGLDELETESAMPLERSPROC)WIN_GL_GetProcAddress( "glDeleteSamplers" );
		qglBindSampler = (PFNGLBINDSAMPLERPROC)WIN_GL_GetProcAddress( "glBindSampler" );
		qglSamplerParameteri = (PFNGLSAMPLERPARAMETERIPROC)WIN_GL_GetProcAddress( "glSamplerParameteri" );
	}
	if ( version >= 15 ) {
		qglGenBuffers = (genBuffersProc_t)WIN_GL_GetProcAddress( "glGenBuffers" );
		qglDeleteBuffers = (deleteBuffersProc_t)WIN_GL_GetProcAddress( "glDeleteBuffers" );
		qglBindBuffer = (bindBufferProc_t)WIN_GL_GetProcAddress( "glBindBuffer" );
		qglBufferData = (bufferDataProc_t)WIN_GL_GetProcAddress( "glBufferData" );
	}
	maps.depthClamp = (qboolean)( version >= 32 || GL_CheckForExtension( "GL_ARB_depth_clamp" ) ||
		GL_CheckForExtension( "GL_NV_depth_clamp" ) );
	return qtrue;
}

static void R_DestroyShadowMaps( void ) {
	if ( maps.depthSampler ) {
		qglBindSampler( SHADOW_DEPTH_UNIT, 0 );
		qglDeleteSamplers( 1, &maps.depthSampler );
		maps.depthSampler = 0;
	}
	if ( maps.vertexes ) {
		qglDeleteBuffers( 1, &maps.vertexes );
		maps.vertexes = 0;
	}
	if ( maps.fbo ) {
		qglDeleteFramebuffers( 1, &maps.fbo );
		maps.fbo = 0;
	}
	if ( maps.texture ) {
		qglDeleteTextures( 1, &maps.texture );
		maps.texture = 0;
	}
	maps.lights = 0;
}

static qboolean R_MakeShadowMaps( int lights ) {
	int major = 1, minor = 0;

	sscanf( glConfig.version_string, "%d.%d", &major, &minor );
	if ( !qglGenFramebuffers && !R_ShadowFunctions( major * 10 + minor ) ) {
		return qfalse;
	}
	// report the errors of the steps before as theirs
	GL_CheckErrors();

	maps.size = SHADOW_MAP_SIZE;
	while ( maps.size > 64 && maps.size * MAX( SHADOW_COLUMNS, SHADOW_ROWS( lights ) ) > glConfig.maxTextureSize ) {
		maps.size /= 2;
	}
	maps.texture = R_AllocTextureName();
	// nothing else uses these two units: it stays bound
	const int units[] = { SHADOW_UNIT, SHADOW_DEPTH_UNIT };
	for ( size_t i = 0; i < ARRAY_LEN( units ); i++ ) {
		qglActiveTextureARB( GL_TEXTURE0_ARB + units[i] );
		qglBindTexture( GL_TEXTURE_2D, maps.texture );
	}
	qglTexImage2D( GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, maps.size * SHADOW_COLUMNS, maps.size * SHADOW_ROWS( lights ), 0,
		GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, NULL );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_R_TO_TEXTURE );
	qglTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL );
	qglActiveTextureARB( GL_TEXTURE0_ARB + glState.currenttmu );

	if ( qglGenSamplers && qglDeleteSamplers && qglBindSampler && qglSamplerParameteri ) {
		qglGenSamplers( 1, &maps.depthSampler );
		qglSamplerParameteri( maps.depthSampler, GL_TEXTURE_MIN_FILTER, GL_NEAREST );
		qglSamplerParameteri( maps.depthSampler, GL_TEXTURE_MAG_FILTER, GL_NEAREST );
		qglSamplerParameteri( maps.depthSampler, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
		qglSamplerParameteri( maps.depthSampler, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );
		qglSamplerParameteri( maps.depthSampler, GL_TEXTURE_COMPARE_MODE, GL_NONE );
		qglBindSampler( SHADOW_DEPTH_UNIT, maps.depthSampler );
	}

	if ( qglGenBuffers && qglDeleteBuffers && qglBindBuffer && qglBufferData ) {
		qglGenBuffers( 1, &maps.vertexes );
	}

	qglGenFramebuffers( 1, &maps.fbo );
	qglBindFramebuffer( GL_FRAMEBUFFER, maps.fbo );
	qglFramebufferTexture2D( GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, maps.texture, 0 );
	qglDrawBuffer( GL_NONE );
	qglReadBuffer( GL_NONE );
	const GLenum status = qglCheckFramebufferStatus( GL_FRAMEBUFFER );
	qglBindFramebuffer( GL_FRAMEBUFFER, R_PostFXFramebuffer() );

	const GLenum error = qglGetError();
	if ( status != GL_FRAMEBUFFER_COMPLETE || error != GL_NO_ERROR ) {
		ri.Printf( PRINT_WARNING, "r_dlightShadows: framebuffer status 0x%x, error 0x%x\n", status, error );
		return qfalse;
	}
	maps.lights = lights;
	return qtrue;
}

/*
==================
R_UpdateShadowMaps

Makes room for the lights of r_dlightShadows, between frames. Returns how
many have some: 0 when shadows are off or can't be drawn.
==================
*/
int R_UpdateShadowMaps( void ) {
	const int lights = Com_Clampi( 0, SHADOW_MAX_LIGHTS, r_dlightShadows->integer );

	if ( !lights || maps.failed ) {
		return 0;
	}
	if ( SHADOW_ROWS( lights ) != SHADOW_ROWS( maps.lights ) ) {
		R_DestroyShadowMaps();
		if ( !R_MakeShadowMaps( lights ) ) {
			R_DestroyShadowMaps();
			maps.failed = qtrue;
			return 0;
		}
	}
	maps.lights = lights;
	return lights;
}

// do shadows get wider away from what casts them?
qboolean R_ShadowMapsSoft( void ) {
	return (qboolean)( maps.depthSampler != 0 );
}

// for the fragment program: half the width of the 90 degrees of a side, the
// size of a side in the texture, and that of a texel one unit away
void R_ShadowMapScale( vec4_t scale ) {
	scale[0] = R_ShadowHalfWidth( maps.size );
	scale[1] = 1.0f / SHADOW_COLUMNS;
	scale[2] = 1.0f / SHADOW_ROWS( maps.lights );
	scale[3] = 1.0f / ( scale[0] * maps.size );
}

void R_InitShadowMaps( void ) {
	r_dlightShadows = ri.Cvar_Get( "r_dlightShadows", "4", CVAR_ARCHIVE | CVAR_GLOBAL );
	Com_Memset( &maps, 0, sizeof( maps ) );
	qglGenFramebuffers = NULL;
	qglGenSamplers = NULL;
	qglGenBuffers = NULL;
}

void R_ShutdownShadowMaps( void ) {
	R_DestroyShadowMaps();
}

/*
=============================================================

	WHAT CASTS A SHADOW (front end)

=============================================================
*/

/*
==================
R_ShadowShader

What the surfaces of a shader are drawn with: tr.defaultShader for the solid
ones, itself when it has holes or moves its vertexes, NULL without shadow
==================
*/
const shader_t *R_ShadowShader( const shader_t *shader ) {
	if ( shader->remappedShaderAdvanced ) {
		shader = shader->remappedShaderAdvanced;
	} else if ( shader->remappedShader ) {
		shader = shader->remappedShader;
	}
	if ( shader->defaultShader ) {
		return tr.defaultShader;
	}
	if ( shader->isSky || shader->polygonOffset || shader->sort < SS_PORTAL || shader->sort == SS_ENVIRONMENT ||
		shader->sort == SS_DECAL || shader->sort > SS_BANNER ) {
		return NULL;
	}
	const shaderStage_t	*stage = shader->stages[0];
	if ( !stage || !stage->active ) {
		return NULL;
	}
	const unsigned		blend = stage->stateBits & ( GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS );
	const bool			holes = ( stage->stateBits & GLS_ATEST_BITS ) != 0;
	if ( blend && blend != ( GLS_SRCBLEND_ONE | GLS_DSTBLEND_ZERO ) && !holes ) {
		return NULL;
	}
	return holes || shader->numDeforms ? shader : tr.defaultShader;
}

// Adds a surface that casts a shadow for the lights of slots. Returns its
// index in the surfaces of the scene, -1 when there are too many.
int R_AddShadowSurf( surfaceType_t *surface, const shader_t *shader, int entityNum, int slots ) {
	const int	index = tr.refdef.numDrawSurfs;

	if ( index >= MAX_SHADOW_SURFS ) {
		return -1;
	}
	tr.refdef.drawSurfs[index].surface = surface;
	tr.refdef.drawSurfs[index].sort = (unsigned)entityNum << SHADOW_ENTITY_SHIFT | slots << SHADOW_SLOTS_SHIFT |
		shader->sortedIndex;
	tr.refdef.numDrawSurfs++;
	return index;
}

// another leaf of a surface brings other lights
void R_AddShadowSlots( int index, int slots ) {
	tr.refdef.drawSurfs[index].sort |= slots << SHADOW_SLOTS_SHIFT;
}

static qboolean R_EntityCastsShadow( const refEntity_t *ent ) {
	if ( ent->reType != RT_MODEL || R_HIDE_VIEW_WEAPON( ent->renderfx ) ||
		( ent->renderfx & ( RF_NOSHADOW | RF_DEPTHHACK | RF_NODEPTH | RF_DISINTEGRATE1 | RF_DISINTEGRATE2 ) ) ) {
		return qfalse;
	}
	// a body that fades away
	return (qboolean)!( ( ent->renderfx & RF_FORCE_ENT_ALPHA ) && ent->shaderRGBA[3] < 200 );
}

static void R_AddShadowEntities( void ) {
	for ( tr.currentEntityNum = 0; tr.currentEntityNum < tr.refdef.num_entities; tr.currentEntityNum++ ) {
		trRefEntity_t	*ent = tr.currentEntity = &tr.refdef.entities[tr.currentEntityNum];
		const int		first = tr.refdef.numDrawSurfs;

		if ( !R_EntityCastsShadow( &ent->e ) ) {
			continue;
		}
		if ( first >= MAX_SHADOW_SURFS ) {
			break;
		}
		R_RotateForEntity( ent, &tr.viewParms, &tr.ori );
		tr.shiftedEntityNum = tr.currentEntityNum << QSORT_ENTITYNUM_SHIFT;
		tr.currentModel = R_GetModelByHandle( ent->e.hModel );
		ent->dlightBits = 0;
		switch ( tr.currentModel->type ) {
		case MOD_BRUSH:
			R_AddShadowBrushModel( ent );
			continue;
		case MOD_MESH:
			R_AddMD3Surfaces( ent );
			break;
		case MOD_MDXM:
		case MOD_BAD:
			if ( ent->e.ghoul2 && G2API_HaveWeGhoul2Models( ent->e.ghoul2 ) ) {
				R_AddGhoulSurfaces( ent );
			}
			break;
		default:
			break;
		}

		// they were added as for a view: keep those that cast a shadow
		const int	last = MIN( tr.refdef.numDrawSurfs, MAX_DRAWSURFS );
		int			slots = 0;

		for ( int i = 0; i < tr.numShadowLights; i++ ) {
			if ( ent->dlightBits & ( 1U << ( tr.shadowLights[i] - tr.refdef.dlights ) ) ) {
				slots |= 1 << i;
			}
		}
		tr.refdef.numDrawSurfs = first;
		for ( int i = first; slots && i < last; i++ ) {
			const drawSurf_t	*surf = &tr.refdef.drawSurfs[i];
			const shader_t		*shader = R_ShadowShader(
				tr.sortedShaders[( surf->sort >> QSORT_SHADERNUM_SHIFT ) & ( MAX_SHADERS - 1 )] );

			if ( shader ) {
				R_AddShadowSurf( surf->surface, shader, tr.currentEntityNum, slots );
			}
		}
	}
}

/*
==================
R_SetupLightShadows

Front end, before the view of a scene with the lights of r_dlightMode 2:
picks those that get shadows, and queues what casts them
==================
*/
void R_SetupLightShadows( const viewParms_t *parms ) {
	float	scores[MAX_DLIGHTS], strengths[MAX_DLIGHTS];
	int		slots[MAX_DLIGHTS];

	if ( !tr.refdef.lightPass || !R_LightPassShadows() || parms->viewportWidth <= 0 || parms->viewportHeight <= 0 ) {
		return;
	}
	tr.viewParms = *parms;
	R_RotateForViewer();
	R_SetupFrustum();
	for ( int i = 0; i < tr.refdef.num_dlights; i++ ) {
		scores[i] = R_ShadowScore( &tr.refdef.dlights[i] );
	}
	const int picked = R_PickShadowLights( scores, tr.refdef.num_dlights, maps.lights, slots, strengths );
	if ( !picked ) {
		return;
	}
	for ( int i = 0; i < tr.refdef.num_dlights; i++ ) {
		lightShadow_t *shadow = &tr.refdef.dlights[i].shadow;

		if ( slots[i] >= 0 ) {
			shadow->slot = slots[i];
			shadow->strength = strengths[i];
			R_SetShadowOrigin( &tr.refdef.dlights[i], POINT_SPREAD );
			tr.shadowLights[slots[i]] = &tr.refdef.dlights[i];
			tr.refdef.shadowLights |= 1U << i;
		}
	}

	// the view decides the level of detail of the models, so that they
	// shadow themselves right, but not what is there: a body behind it may
	// cast its shadow in front
	const int first = tr.refdef.numDrawSurfs;

	R_SetupProjection();
	for ( int i = 0; i < 4; i++ ) {
		VectorClear( tr.viewParms.frustum[i].normal );
		tr.viewParms.frustum[i].dist = -1e9f;
		tr.viewParms.frustum[i].type = PLANE_NON_AXIAL;
		tr.viewParms.frustum[i].signbits = 0;
	}
	tr.viewParms.isPortal = qtrue;		// with the body of the player, without the view weapon
	tr.numShadowLights = picked;
	R_AddShadowWorld();
	R_AddShadowEntities();
	tr.numShadowLights = 0;

	R_RadixSort( tr.refdef.drawSurfs + first, tr.refdef.numDrawSurfs - first );

	drawSurfsCommand_t *cmd = (drawSurfsCommand_t *)R_GetCommandBuffer( sizeof( *cmd ) );
	if ( !cmd ) {
		tr.refdef.shadowLights = 0;		// the maps are those of another scene
		return;
	}
	cmd->commandId = RC_SHADOW_MAPS;
	cmd->drawSurfs = tr.refdef.drawSurfs + first;
	cmd->numDrawSurfs = tr.refdef.numDrawSurfs - first;
	cmd->refdef = tr.refdef;
	cmd->viewParms = tr.viewParms;
}

/*
=============================================================

	DRAWING (back end)

=============================================================
*/

// Draws what is seen in the sides of a light, as bits: indexes for each
static void RB_DrawShadowSides( int slot, int sides, const int *numIndexes, GLenum type, const void *const *indexes ) {
	const float	*origin = stream.lights[slot]->origin;

	qglMatrixMode( GL_MODELVIEW );
	qglLoadIdentity();
	qglTranslatef( -origin[0], -origin[1], -origin[2] );
	qglMatrixMode( GL_PROJECTION );
	for ( int side = 0; side < SHADOW_SIDES; side++ ) {
		float	matrix[16];
		int		column, row;

		if ( !( sides & ( 1 << side ) ) ) {
			continue;
		}
		R_ShadowSquare( slot, side, &column, &row );
		qglViewport( column * maps.size, row * maps.size, maps.size, maps.size );
		R_ShadowMatrix( side, maps.size, matrix );
		qglLoadMatrixf( matrix );
		qglDrawElements( GL_TRIANGLES, numIndexes[side], type, indexes[side] );
		backEnd.pc.c_drawCalls++;
		backEnd.pc.c_totalIndexes += numIndexes[side];
	}
}

static void RB_DrawShadowStream( void ) {
	if ( !stream.numVertexes ) {
		return;
	}
	// From memory, the driver would copy the vertexes for each of the draws
	if ( maps.vertexes ) {
		qglBindBuffer( GL_ARRAY_BUFFER, maps.vertexes );
		qglBufferData( GL_ARRAY_BUFFER, stream.numVertexes * sizeof( stream.xyz[0] ), stream.xyz, GL_STREAM_DRAW );
		qglVertexPointer( 3, GL_FLOAT, 0, NULL );
	} else {
		qglVertexPointer( 3, GL_FLOAT, 0, stream.xyz );
	}
	for ( int slot = 0; slot < SHADOW_MAX_LIGHTS; slot++ ) {
		const void	*indexes[SHADOW_SIDES];
		int			sides = 0;

		for ( int side = 0; side < SHADOW_SIDES; side++ ) {
			indexes[side] = stream.indexes[slot][side];
			sides |= ( stream.numIndexes[slot][side] != 0 ) << side;
		}
		if ( sides ) {
			RB_DrawShadowSides( slot, sides, stream.numIndexes[slot], GL_UNSIGNED_SHORT, indexes );
		}
	}
	if ( maps.vertexes ) {
		qglBindBuffer( GL_ARRAY_BUFFER, 0 );
	}
	stream.numVertexes = 0;
	Com_Memset( stream.numIndexes, 0, sizeof( stream.numIndexes ) );
}

// The batch in tess, in the world, and its box there. out has room for one
// more.
static void RB_ShadowVertexes( vec3_t *out, vec3_t mins, vec3_t maxs ) {
	const float	*origin = backEnd.ori.origin;
	const vec3_t	*axis = backEnd.ori.axis;
#if id386 || idx64
	const __m128	x = _mm_setr_ps( axis[0][0], axis[0][1], axis[0][2], 0.0f );
	const __m128	y = _mm_setr_ps( axis[1][0], axis[1][1], axis[1][2], 0.0f );
	const __m128	z = _mm_setr_ps( axis[2][0], axis[2][1], axis[2][2], 0.0f );
	const __m128	o = _mm_setr_ps( origin[0], origin[1], origin[2], 1.0f );
	__m128			least = _mm_set1_ps( 1e9f ), most = _mm_set1_ps( -1e9f );
	vec4_t			box;

	for ( int i = 0; i < tess.numVertexes; i++ ) {
		const __m128	in = _mm_loadu_ps( tess.xyz[i] );
		const __m128	p = _mm_add_ps(
			_mm_add_ps( _mm_mul_ps( x, _mm_shuffle_ps( in, in, _MM_SHUFFLE( 0, 0, 0, 0 ) ) ),
				_mm_mul_ps( y, _mm_shuffle_ps( in, in, _MM_SHUFFLE( 1, 1, 1, 1 ) ) ) ),
			_mm_add_ps( _mm_mul_ps( z, _mm_shuffle_ps( in, in, _MM_SHUFFLE( 2, 2, 2, 2 ) ) ), o ) );

		_mm_storeu_ps( out[i], p );
		least = _mm_min_ps( least, p );
		most = _mm_max_ps( most, p );
	}
	_mm_storeu_ps( box, least );
	VectorCopy( box, mins );
	_mm_storeu_ps( box, most );
	VectorCopy( box, maxs );
#else
	ClearBounds( mins, maxs );
	for ( int i = 0; i < tess.numVertexes; i++ ) {
		const float	*in = tess.xyz[i];

		for ( int j = 0; j < 3; j++ ) {
			out[i][j] = origin[j] + in[0] * axis[0][j] + in[1] * axis[1][j] + in[2] * axis[2][j];
		}
		AddPointToBounds( out[i], mins, maxs );
	}
#endif
}

// the indexes of tess, from the vertex base of the stream
static void RB_AddShadowIndexes( unsigned short *out, int base ) {
	int i = 0;

#if id386 || idx64
	const __m128i	add = _mm_set1_epi32( base );

	for ( ; i + 8 <= tess.numIndexes; i += 8 ) {
		const __m128i	a = _mm_loadu_si128( (const __m128i *)&tess.indexes[i] );
		const __m128i	b = _mm_loadu_si128( (const __m128i *)&tess.indexes[i + 4] );

		_mm_storeu_si128( (__m128i *)&out[i], _mm_packs_epi32( _mm_add_epi32( a, add ), _mm_add_epi32( b, add ) ) );
	}
#endif
	for ( ; i < tess.numIndexes; i++ ) {
		out[i] = (unsigned short)( base + tess.indexes[i] );
	}
}

// the sides of the lights of the batch that show something of its box
static void RB_ShadowBatchSides( const vec3_t mins, const vec3_t maxs, int *sides ) {
	for ( int slot = 0; slot < SHADOW_MAX_LIGHTS; slot++ ) {
		vec3_t from, to;

		sides[slot] = 0;
		if ( ( backEnd.shadowSlots & ( 1 << slot ) ) && stream.lights[slot] ) {
			VectorSubtract( mins, stream.lights[slot]->origin, from );
			VectorSubtract( maxs, stream.lights[slot]->origin, to );
			sides[slot] = R_ShadowBoxSides( from, to, maps.size );
		}
	}
}

// a batch with holes is drawn on its own, with its texture
static void RB_ShadowHoles( shaderStage_t *stage ) {
	static vec3_t	xyz[SHADER_MAX_VERTEXES + 1];
	int				sides[SHADOW_MAX_LIGHTS], numIndexes[SHADOW_SIDES];
	const void		*indexes[SHADOW_SIDES];
	vec3_t			mins, maxs;

	RB_ShadowVertexes( xyz, mins, maxs );
	RB_ShadowBatchSides( mins, maxs, sides );
	GL_State( GLS_DEPTHMASK_TRUE | ( stage->stateBits & GLS_ATEST_BITS ) );
	qglEnableClientState( GL_TEXTURE_COORD_ARRAY );
	qglTexCoordPointer( 2, GL_FLOAT, 0, R_BindShadowTexture( stage ) );
	qglVertexPointer( 3, GL_FLOAT, 0, xyz );
	for ( int side = 0; side < SHADOW_SIDES; side++ ) {
		numIndexes[side] = tess.numIndexes;
		indexes[side] = tess.indexes;
	}
	for ( int slot = 0; slot < SHADOW_MAX_LIGHTS; slot++ ) {
		if ( sides[slot] ) {
			RB_DrawShadowSides( slot, sides[slot], numIndexes, GL_INDEX_TYPE, indexes );
		}
	}
	qglDisableClientState( GL_TEXTURE_COORD_ARRAY );
	GL_State( GLS_DEPTHMASK_TRUE );
}

/*
==================
RB_ShadowBatch

Instead of the end of a batch, while the shadow maps are drawn
==================
*/
void RB_ShadowBatch( void ) {
	int		sides[SHADOW_MAX_LIGHTS];
	vec3_t	mins, maxs;

	if ( tess.shader->numDeforms ) {
		RB_DeformTessGeometry();
	}
	if ( tess.xstages[0]->stateBits & GLS_ATEST_BITS ) {
		RB_ShadowHoles( tess.xstages[0] );
		tess.numIndexes = 0;
		return;
	}
	bool full = stream.numVertexes + tess.numVertexes > STREAM_VERTEXES;
	for ( int slot = 0; slot < SHADOW_MAX_LIGHTS; slot++ ) {
		for ( int side = 0; side < SHADOW_SIDES; side++ ) {
			full |= stream.numIndexes[slot][side] + tess.numIndexes > STREAM_INDEXES;
		}
	}
	if ( full ) {
		RB_DrawShadowStream();
	}
	RB_ShadowVertexes( &stream.xyz[stream.numVertexes], mins, maxs );
	RB_ShadowBatchSides( mins, maxs, sides );
	for ( int slot = 0; slot < SHADOW_MAX_LIGHTS; slot++ ) {
		for ( int side = 0; side < SHADOW_SIDES; side++ ) {
			if ( sides[slot] & ( 1 << side ) ) {
				RB_AddShadowIndexes( &stream.indexes[slot][side][stream.numIndexes[slot][side]], stream.numVertexes );
				stream.numIndexes[slot][side] += tess.numIndexes;
			}
		}
	}
	stream.numVertexes += tess.numVertexes;
	tess.numIndexes = 0;
}

/*
==================
RB_ShadowMaps

RC_SHADOW_MAPS: draws the shadow maps of a scene, before its views
==================
*/
const void *RB_ShadowMaps( const void *data ) {
	const drawSurfsCommand_t	*cmd = (const drawSurfsCommand_t *)data;
	const double				time = cmd->refdef.floatTime;
	const unsigned				none = ~0U;
	unsigned					oldSort = none;

	// finish any 2D drawing if needed
	if ( tess.numIndexes ) {
		RB_EndSurface();
	}
	R_GPUTimerBegin( GPU_SHADOWS );
	backEnd.refdef = cmd->refdef;
	backEnd.viewParms = cmd->viewParms;
	Com_Memset( stream.lights, 0, sizeof( stream.lights ) );
	for ( int i = 0; i < backEnd.refdef.num_dlights; i++ ) {
		if ( backEnd.refdef.shadowLights & ( 1U << i ) ) {
			stream.lights[backEnd.refdef.dlights[i].shadow.slot] = &backEnd.refdef.dlights[i].shadow;
		}
	}

	qglBindFramebuffer( GL_FRAMEBUFFER, maps.fbo );
	// the next view, or the next picture, sets all of this again
	backEnd.projection2D = qfalse;
	glState.faceCulling = -1;
	qglDisable( GL_CULL_FACE );
	qglDisable( GL_CLIP_PLANE0 );
	qglDisableClientState( GL_COLOR_ARRAY );
	qglDisableClientState( GL_TEXTURE_COORD_ARRAY );
	qglColor4f( 1.0f, 1.0f, 1.0f, 1.0f );
	GL_State( GLS_DEPTHMASK_TRUE );
	qglScissor( 0, 0, maps.size * SHADOW_COLUMNS, maps.size * SHADOW_ROWS( maps.lights ) );
	qglClear( GL_DEPTH_BUFFER_BIT );
	// the slope of a surface within a texel
	qglEnable( GL_POLYGON_OFFSET_FILL );
	qglPolygonOffset( 1.5f, 4.0f );
	if ( maps.depthClamp ) {
		qglEnable( GL_DEPTH_CLAMP );	// what touches the light still hides the rest
	}

	for ( int i = 0; i < cmd->numDrawSurfs; i++ ) {
		const drawSurf_t *surf = &cmd->drawSurfs[i];

		if ( surf->sort != oldSort ) {
			if ( oldSort != none ) {
				RB_EndSurface();
			}
			oldSort = surf->sort;

			const int entityNum = surf->sort >> SHADOW_ENTITY_SHIFT;
			if ( entityNum == REFENTITYNUM_WORLD ) {
				backEnd.currentEntity = &tr.worldEntity;
				backEnd.refdef.floatTime = time;
				backEnd.ori = backEnd.viewParms.world;
			} else {
				backEnd.currentEntity = &backEnd.refdef.entities[entityNum];
				backEnd.refdef.floatTime = time - ( backEnd.currentEntity->intShaderTime ?
					0.001 * backEnd.currentEntity->e.shaderTime.i : backEnd.currentEntity->e.shaderTime.f );
				R_RotateForEntity( backEnd.currentEntity, &backEnd.viewParms, &backEnd.ori );
			}
			backEnd.shadowSlots = ( surf->sort >> SHADOW_SLOTS_SHIFT ) & ( ( 1 << SHADOW_MAX_LIGHTS ) - 1 );
			RB_BeginSurface( tr.sortedShaders[surf->sort & ( MAX_SHADERS - 1 )], 0 );
		}
		rb_surfaceTable[*surf->surface]( surf->surface );
	}
	if ( oldSort != none ) {
		RB_EndSurface();
	}
	backEnd.shadowSlots = 0;
	RB_DrawShadowStream();

	if ( maps.depthClamp ) {
		qglDisable( GL_DEPTH_CLAMP );
	}
	qglDisable( GL_POLYGON_OFFSET_FILL );
	qglMatrixMode( GL_MODELVIEW );
	backEnd.refdef.floatTime = time;
	backEnd.currentEntity = &tr.worldEntity;
	qglBindFramebuffer( GL_FRAMEBUFFER, R_PostFXFramebuffer() );
	R_GPUTimerEnd( GPU_SHADOWS );

	return (const void *)( cmd + 1 );
}
