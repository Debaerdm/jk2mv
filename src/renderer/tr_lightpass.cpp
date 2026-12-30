// tr_lightpass.cpp -- r_dlightMode 2: dynamic lights that light the room
//
// The classic lights (0) and the per-pixel ones (1) are spots of about the
// radius the game gives them: the light of a saber stops 60 units away, short
// of the walls of a corridor. Here
//   - the light of a saber comes from its whole blade and reaches
//     r_dlightReach times farther, with an inverse square falloff;
//   - it lights the texture of the surface, with relief and reflections made
//     from the texture itself (r_dlightRelief): the maps have no normal maps;
//   - models get the same light, per pixel, instead of one direction for
//     the whole model (R_SetupEntityLighting);
//   - a GLSL program takes LIGHTS_PER_PASS lights per draw: a fight of 16
//     sabers takes two draws of a surface, not 16.
// The front end picks the lights of each surface (R_LightPassSurface): those
// near its box, in front of it, and that can see one of the leaves it is in.
// The classic ways only look from the first leaf a surface is found in, which
// would show at this reach.
//
// Without GLSL 1.20 the per-pixel lights of r_dlightMode 1 are used.

#include "tr_local.h"

cvar_t	*r_dlightReach;
cvar_t	*r_dlightIntensity;
cvar_t	*r_dlightRelief;

#define LIGHTS_PER_PASS		8
#define LIGHTS_PER_PASS_STR	"8"

// of r_dlightIntensity 1, set on dark and bright maps: a saber fills a dark
// corridor, and still shows in a lit room
#define LIGHT_BRIGHTNESS	1.6f

// sabers of a scene whose blade is known: more than a full server has
#define MAX_BLADES			128

// macOS's <OpenGL/gl.h> covers GL 2.0 with the functions themselves and
// defines GL_VERSION_2_0, which leaves the PFN types of glext.h out
typedef GLuint ( APIENTRY *createShaderProc_t )( GLenum type );
typedef void ( APIENTRY *shaderSourceProc_t )( GLuint shader, GLsizei count, const char * const *string, const GLint *length );
typedef void ( APIENTRY *objectProc_t )( GLuint object );
typedef void ( APIENTRY *getObjectivProc_t )( GLuint object, GLenum pname, GLint *params );
typedef void ( APIENTRY *getInfoLogProc_t )( GLuint object, GLsizei size, GLsizei *length, char *log );
typedef GLuint ( APIENTRY *createProgramProc_t )( void );
typedef void ( APIENTRY *attachShaderProc_t )( GLuint program, GLuint shader );
typedef GLint ( APIENTRY *getUniformLocationProc_t )( GLuint program, const char *name );
typedef void ( APIENTRY *uniform1iProc_t )( GLint location, GLint v0 );
typedef void ( APIENTRY *uniform4fProc_t )( GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3 );
typedef void ( APIENTRY *uniform4fvProc_t )( GLint location, GLsizei count, const GLfloat *value );

static createShaderProc_t		qglCreateShader;
static shaderSourceProc_t		qglShaderSource;
static objectProc_t				qglCompileShader;
static objectProc_t				qglDeleteShader;
static getObjectivProc_t		qglGetShaderiv;
static getInfoLogProc_t			qglGetShaderInfoLog;
static createProgramProc_t		qglCreateProgram;
static attachShaderProc_t		qglAttachShader;
static objectProc_t				qglLinkProgram;
static objectProc_t				qglUseProgram;
static objectProc_t				qglDeleteProgram;
static getObjectivProc_t		qglGetProgramiv;
static getInfoLogProc_t			qglGetProgramInfoLog;
static getUniformLocationProc_t	qglGetUniformLocation;
static uniform1iProc_t			qglUniform1i;
static uniform4fProc_t			qglUniform4f;
static uniform4fvProc_t			qglUniform4fv;

static struct {
	qboolean	tried;			// to make the program, since the renderer started
	GLuint		program;
	GLint		eye, texel, options;
	GLint		lightStart, lightBlade, lightColor, lightCount;
} lp;

// ftransform: the same positions as the fixed function passes, which the
// GL_EQUAL depth test needs
static const char *lightPassVS =
	"#version 120\n"
	"varying vec3 position, normal;\n"
	"varying vec2 st;\n"
	"void main() {\n"
	"	gl_Position = ftransform();\n"
	"	position = gl_Vertex.xyz;\n"
	"	normal = gl_Normal;\n"
	"	st = gl_MultiTexCoord0.xy;\n"
	"}\n";

// all in the space of the entity. There is no early return before the last
// texture read: their levels of detail need the neighbor pixels.
static const char *lightPassFS =
	"#version 120\n"
	"#define LIGHTS " LIGHTS_PER_PASS_STR "\n"
	"varying vec3 position, normal;\n"
	"varying vec2 st;\n"
	"uniform sampler2D image;\n"
	"uniform vec4 eye;\n"						// w: 1 for a two-sided surface
	"uniform vec4 texel;\n"						// size of a texel, 1 / it
	"uniform vec4 options;\n"					// relief, reflections
	"uniform vec4 lightStart[LIGHTS];\n"		// w: 1 / reach
	"uniform vec4 lightBlade[LIGHTS];\n"		// w: 1 / core squared
	"uniform vec4 lightColor[LIGHTS];\n"
	"uniform int lightCount;\n"
	"\n"
	"float luminance( vec3 c ) { return dot( c, vec3( 0.299, 0.587, 0.114 ) ); }\n"
	"float height( vec2 uv ) { return luminance( texture2D( image, uv ).rgb ); }\n"
	"\n"
	// the normal tilted by the slope of the texture, taken as a height map.
	// The directions of s and t come from the derivatives across the screen,
	// so that no tangents are needed. A minified texture gets smooth.
	"vec3 relief( vec3 n ) {\n"
	"	vec2 pixel = fwidth( st );\n"
	"	vec2 d = max( texel.xy, 0.7 * pixel );\n"
	"	vec2 slope = vec2(\n"
	"		height( st + vec2( d.x, 0.0 ) ) - height( st - vec2( d.x, 0.0 ) ) +\n"
	"		0.5 * ( height( st + vec2( 2.0 * d.x, d.y ) ) - height( st - vec2( 2.0 * d.x, d.y ) ) ),\n"
	"		height( st + vec2( 0.0, d.y ) ) - height( st - vec2( 0.0, d.y ) ) +\n"
	"		0.5 * ( height( st + vec2( -d.x, 2.0 * d.y ) ) - height( st - vec2( -d.x, 2.0 * d.y ) ) ) );\n"
	"	slope *= options.x / ( 1.0 + 0.35 * max( pixel.x * texel.z, pixel.y * texel.w ) );\n"
	"	vec3 px = dFdx( position ), py = dFdy( position );\n"
	"	vec2 sx = dFdx( st ), sy = dFdy( st );\n"
	"	vec3 ax = cross( py, n ), ay = cross( n, px );\n"
	"	vec3 s = ax * sx.x + ay * sy.x, t = ax * sx.y + ay * sy.y;\n"
	"	float scale = inversesqrt( max( max( dot( s, s ), dot( t, t ) ), 1e-20 ) );\n"
	"	if ( dot( px, ax ) < 0.0 ) scale = -scale;\n"
	"	return normalize( n - scale * ( s * slope.x + t * slope.y ) );\n"
	"}\n"
	"\n"
	"void main() {\n"
	"	vec3 n = normalize( normal ), v = normalize( eye.xyz - position );\n"
	"	vec3 color = texture2D( image, st ).rgb;\n"
	"	vec3 m = options.x > 0.0 ? relief( n ) : n;\n"
	"	if ( eye.w > 0.5 && dot( n, v ) < 0.0 ) { n = -n; m = -m; }\n"
	"	float bright = luminance( color );\n"
	"	float gray = 1.0 - max( color.r, max( color.g, color.b ) ) + min( color.r, min( color.g, color.b ) );\n"
	// metal is gray and bright: it shines. Every surface shines at a low angle
	"	float gloss = 0.15 + smoothstep( 0.05, 0.55, bright ) * ( 0.3 + 0.7 * gray );\n"
	"	gloss *= options.y * ( 0.25 + 0.75 * pow( 1.0 - max( dot( m, v ), 0.0 ), 4.0 ) );\n"
	// half gray, or a blue light would leave a brown wall black
	"	vec3 diffuse = 2.0 * mix( color, vec3( bright ), 0.35 ) + 0.05;\n"
	"	vec3 r = reflect( -v, m ), sum = vec3( 0.0 );\n"
	"	for ( int i = 0; i < LIGHTS; i++ ) {\n"
	"		if ( i >= lightCount ) break;\n"
	"		vec3 a = lightStart[i].xyz - position, b = lightBlade[i].xyz;\n"
	"		float ab = dot( a, b ), bb = max( dot( b, b ), 1e-3 );\n"
	"		vec3 d = a + b * clamp( -ab / bb, 0.0, 1.0 );\n"			// to the closest point of the blade
	"		float d2 = max( dot( d, d ), 1.0 ), range = d2 * lightStart[i].w * lightStart[i].w;\n"
	"		if ( range >= 1.0 ) continue;\n"
	"		float fade = ( 1.0 - range * range ) * ( 1.0 - range * range ) / ( 1.0 + d2 * lightBlade[i].w );\n"
	"		vec3 middle = normalize( a + 0.5 * b );\n"
	"		float front = clamp( 1.0 + 6.0 * dot( n, middle ), 0.0, 1.0 );\n"
	"		float facing = 0.5 * ( max( dot( m, d ) * inversesqrt( d2 ), 0.0 ) + max( dot( m, middle ), 0.0 ) );\n"
	// the reflection of the blade: from its point closest to the reflected ray
	"		float br = dot( b, r );\n"
	"		vec3 q = normalize( a + b * clamp( ( br * dot( a, r ) - ab ) / max( bb - br * br, 1e-3 ), 0.0, 1.0 ) );\n"
	"		float h = max( dot( m, normalize( q + v ) ), 0.0 );\n"
	"		float shine = ( 0.5 * pow( h, 24.0 ) + 3.0 * pow( h, 220.0 ) ) * gloss * clamp( 6.0 * dot( n, q ), 0.0, 1.0 );\n"
	"		sum += lightColor[i].rgb * fade * ( diffuse * facing * front + shine );\n"
	"	}\n"
	"	gl_FragColor = vec4( sum, 1.0 );\n"
	"}\n";

static void R_LightPassLog( const char *what, GLuint object, getInfoLogProc_t getInfoLog ) {
	char log[1024] = "";

	getInfoLog( object, sizeof( log ), NULL, log );
	ri.Printf( PRINT_WARNING, "r_dlightMode 2: %s: %s\n", what, log );
}

static GLuint R_LightPassShader( GLenum type, const char *text ) {
	const GLuint	shader = qglCreateShader( type );
	GLint			compiled = 0;

	qglShaderSource( shader, 1, &text, NULL );
	qglCompileShader( shader );
	qglGetShaderiv( shader, GL_COMPILE_STATUS, &compiled );
	if ( !compiled ) {
		R_LightPassLog( type == GL_VERTEX_SHADER ? "vertex shader" : "fragment shader", shader, qglGetShaderInfoLog );
		qglDeleteShader( shader );
		return 0;
	}
	return shader;
}

static qboolean R_LightPassFunctions( void ) {
#define LP_PROC( name ) if ( !( q##name = ( decltype( q##name ) )WIN_GL_GetProcAddress( #name ) ) ) return qfalse
	LP_PROC( glCreateShader );
	LP_PROC( glShaderSource );
	LP_PROC( glCompileShader );
	LP_PROC( glDeleteShader );
	LP_PROC( glGetShaderiv );
	LP_PROC( glGetShaderInfoLog );
	LP_PROC( glCreateProgram );
	LP_PROC( glAttachShader );
	LP_PROC( glLinkProgram );
	LP_PROC( glUseProgram );
	LP_PROC( glDeleteProgram );
	LP_PROC( glGetProgramiv );
	LP_PROC( glGetProgramInfoLog );
	LP_PROC( glGetUniformLocation );
	LP_PROC( glUniform1i );
	LP_PROC( glUniform4f );
	LP_PROC( glUniform4fv );
#undef LP_PROC
	return qtrue;
}

static qboolean R_MakeLightPass( void ) {
	int major = 1, minor = 0;

	sscanf( glConfig.version_string, "%d.%d", &major, &minor );
	if ( major * 10 + minor < 21 || !R_LightPassFunctions() ) {
		ri.Printf( PRINT_WARNING, "r_dlightMode 2: needs OpenGL 2.1\n" );
		return qfalse;
	}
	// report the errors of the steps before as theirs
	GL_CheckErrors();

	const GLuint vertex = R_LightPassShader( GL_VERTEX_SHADER, lightPassVS );
	const GLuint fragment = vertex ? R_LightPassShader( GL_FRAGMENT_SHADER, lightPassFS ) : 0;
	GLint linked = 0;

	if ( fragment ) {
		lp.program = qglCreateProgram();
		qglAttachShader( lp.program, vertex );
		qglAttachShader( lp.program, fragment );
		qglLinkProgram( lp.program );
		qglGetProgramiv( lp.program, GL_LINK_STATUS, &linked );
		if ( !linked ) {
			R_LightPassLog( "program", lp.program, qglGetProgramInfoLog );
			qglDeleteProgram( lp.program );
			lp.program = 0;
		}
		qglDeleteShader( fragment );
	}
	if ( vertex ) {
		qglDeleteShader( vertex );
	}
	if ( !linked ) {
		return qfalse;
	}
	lp.eye = qglGetUniformLocation( lp.program, "eye" );
	lp.texel = qglGetUniformLocation( lp.program, "texel" );
	lp.options = qglGetUniformLocation( lp.program, "options" );
	lp.lightStart = qglGetUniformLocation( lp.program, "lightStart" );
	lp.lightBlade = qglGetUniformLocation( lp.program, "lightBlade" );
	lp.lightColor = qglGetUniformLocation( lp.program, "lightColor" );
	lp.lightCount = qglGetUniformLocation( lp.program, "lightCount" );
	qglUseProgram( lp.program );
	qglUniform1i( qglGetUniformLocation( lp.program, "image" ), 0 );
	qglUseProgram( 0 );
	GL_CheckErrors();
	return qtrue;
}

/*
==================
R_UpdateLightPass

At the start of the renderer, and between frames when r_dlightMode changes:
the program is made the first time the mode is asked for
==================
*/
void R_UpdateLightPass( void ) {
	r_dlightMode->modified = qfalse;
	if ( r_dlightMode->integer != 2 || lp.tried ) {
		return;
	}
	lp.tried = qtrue;
	if ( !R_MakeLightPass() ) {
		ri.Printf( PRINT_WARNING, "r_dlightMode 2 isn't available, the per-pixel lights (1) are used\n" );
	}
}

void R_InitLightPass( void ) {
	r_dlightReach = ri.Cvar_Get( "r_dlightReach", "3", CVAR_ARCHIVE | CVAR_GLOBAL );
	r_dlightIntensity = ri.Cvar_Get( "r_dlightIntensity", "1", CVAR_ARCHIVE | CVAR_GLOBAL );
	r_dlightRelief = ri.Cvar_Get( "r_dlightRelief", "1", CVAR_ARCHIVE | CVAR_GLOBAL );
	Com_Memset( &lp, 0, sizeof( lp ) );
	R_UpdateLightPass();
}

void R_ShutdownLightPass( void ) {
	if ( lp.program ) {
		qglDeleteProgram( lp.program );
	}
	Com_Memset( &lp, 0, sizeof( lp ) );
}

/*
==================
R_SetupLightPass

Front end, once the scene has its lights: whether they are drawn this way,
and where each one shines from
==================
*/
void R_SetupLightPass( trRefdef_t *refdef ) {
	vec3_t	starts[MAX_BLADES], blades[MAX_BLADES];
	int		numBlades = 0;

	refdef->lightPass = (qboolean)( r_dlightMode->integer == 2 && lp.program && !r_newDLights->integer &&
		refdef->num_dlights > 0 && !( refdef->rdflags & RDF_NOWORLDMODEL ) && tr.world );
	if ( !refdef->lightPass ) {
		return;
	}

	for ( int i = 0; i < refdef->num_entities && numBlades < MAX_BLADES; i++ ) {
		const refEntity_t *ent = &refdef->entities[i].e;

		if ( ent->reType == RT_SABER_GLOW && ent->saberLength > 0.0f ) {
			VectorCopy( ent->origin, starts[numBlades] );
			VectorScale( ent->axis[0], ent->saberLength, blades[numBlades] );
			numBlades++;
		}
	}
	// a surface has bits for this many. r_dlightPriority picks the best ones,
	// without it the first ones are kept, as R_AddWorldSurfaces does
	refdef->num_dlights = MIN( refdef->num_dlights, MAX_DLIGHTS );
	ClearBounds( refdef->lightBounds[0], refdef->lightBounds[1] );
	for ( int i = 0; i < refdef->num_dlights; i++ ) {
		dlight_t	*dl = &refdef->dlights[i];
		const int	blade = R_LightBladeIndex( dl->origin, starts, blades, numBlades );

		R_LightShape( &dl->shape, dl->origin, blade >= 0 ? starts[blade] : NULL, blade >= 0 ? blades[blade] : NULL,
			dl->radius, Com_Clamp( 1.0f, 10.0f, r_dlightReach->value ) );
		dl->cluster = R_LightPassCluster( dl );
		R_AddLightBounds( &dl->shape, refdef->lightBounds );
	}
}

/*
==================
RB_LightPass

Adds the lights of the batch in tess to what its stages drew, where the
classic passes do (ProjectDlightTexture): the vertex array is set and locked.
image is bound, with its coordinates in texCoords; NULL for a surface with
nothing but effects, which gets the light of a gray wall.
==================
*/
void RB_LightPass( const image_t *image, const vec2_t *texCoords ) {
	static glIndex_t	hitIndexes[SHADER_MAX_INDEXES];
	static byte			clipBits[SHADER_MAX_VERTEXES];
	const qboolean		world = (qboolean)( backEnd.currentEntity == &tr.worldEntity );
	const float			relief = image ? Com_Clamp( 0.0f, 4.0f, r_dlightRelief->value ) : 0.0f;
	const float			brightness = LIGHT_BRIGHTNESS * Com_Clamp( 0.0f, 8.0f, r_dlightIntensity->value ) *
		tr.identityLight * ( image ? 1.0f : 0.5f );
	const float			*eye = backEnd.ori.viewOrigin;
	vec4_t				start[LIGHTS_PER_PASS], blade[LIGHTS_PER_PASS], color[LIGHTS_PER_PASS];
	vec3_t				bounds[2];		// of what the lights of the pass reach
	int					count = 0;

	if ( !image ) {
		GL_Bind( tr.whiteImage );
	}
	qglEnableClientState( GL_TEXTURE_COORD_ARRAY );
	qglTexCoordPointer( 2, GL_FLOAT, 0, texCoords );
	qglEnableClientState( GL_NORMAL_ARRAY );
	qglNormalPointer( GL_FLOAT, sizeof( tess.normal[0] ), tess.normal );

	qglUseProgram( lp.program );
	qglUniform4f( lp.eye, eye[0], eye[1], eye[2], tess.shader->cullType == CT_TWO_SIDED ? 1.0f : 0.0f );
	const float width = image ? (float)MAX( 1, image->width ) : 1.0f, height = image ? (float)MAX( 1, image->height ) : 1.0f;
	qglUniform4f( lp.texel, 1.0f / width, 1.0f / height, width, height );
	qglUniform4f( lp.options, 1.6f * relief, MIN( relief, 1.0f ), 0.0f, 0.0f );
	// GL_EQUAL: no light where an alpha tested surface isn't drawn
	GL_State( GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE | GLS_DEPTHFUNC_EQUAL );
	backEnd.pc.c_dlightVertexes += tess.numVertexes;

	for ( int l = 0; l < backEnd.refdef.num_dlights; l++ ) {
		if ( tess.dlightBits & ( 1U << l ) ) {
			const dlight_t	*dl = &backEnd.refdef.dlights[l];
			lightShape_t	shape;

			R_LocalLightShape( &dl->shape, backEnd.ori.origin, backEnd.ori.axis, &shape );
			if ( !count ) {
				ClearBounds( bounds[0], bounds[1] );
			}
			R_AddLightBounds( &shape, bounds );
			VectorCopy( shape.start, start[count] );
			start[count][3] = 1.0f / MAX( shape.reach, 1.0f );
			VectorCopy( shape.blade, blade[count] );
			blade[count][3] = 1.0f / MAX( Square( shape.core ), 1.0f );
			VectorScale( dl->color, brightness, color[count] );
			color[count][3] = 0.0f;
			count++;
		}
		// the last pass takes what is left, maybe less than a full one
		if ( !count || ( count < LIGHTS_PER_PASS && l < backEnd.refdef.num_dlights - 1 ) ) {
			continue;
		}

		const glIndex_t	*indexes = tess.indexes;
		int				numIndexes = tess.numIndexes;

		// large walls and floors: only the triangles near the lights. Models
		// are lit as a whole.
		if ( world ) {
			for ( int i = 0; i < tess.numVertexes; i++ ) {
				const float *xyz = tess.xyz[i];

				clipBits[i] = ( xyz[0] < bounds[0][0] ) | ( xyz[0] > bounds[1][0] ) << 1 |
					( xyz[1] < bounds[0][1] ) << 2 | ( xyz[1] > bounds[1][1] ) << 3 |
					( xyz[2] < bounds[0][2] ) << 4 | ( xyz[2] > bounds[1][2] ) << 5;
			}
			numIndexes = 0;
			for ( int i = 0; i < tess.numIndexes; i += 3 ) {
				const glIndex_t a = tess.indexes[i], b = tess.indexes[i + 1], c = tess.indexes[i + 2];

				if ( !( clipBits[a] & clipBits[b] & clipBits[c] ) ) {
					hitIndexes[numIndexes++] = a;
					hitIndexes[numIndexes++] = b;
					hitIndexes[numIndexes++] = c;
				}
			}
			indexes = hitIndexes;
		}
		if ( numIndexes ) {
			qglUniform1i( lp.lightCount, count );
			qglUniform4fv( lp.lightStart, count, start[0] );
			qglUniform4fv( lp.lightBlade, count, blade[0] );
			qglUniform4fv( lp.lightColor, count, color[0] );
			R_DrawElements( numIndexes, indexes );
			backEnd.pc.c_totalIndexes += numIndexes;
			backEnd.pc.c_dlightIndexes += numIndexes;
		}
		count = 0;
	}

	qglUseProgram( 0 );
	qglDisableClientState( GL_NORMAL_ARRAY );
}
