// tr_postfx.cpp -- offscreen scene rendering and post-process effects
//
// r_fbo 1 renders each frame into a framebuffer object (multisampled when
// MSAA is on) and presents it with the post-process gamma pass, sampling the
// texture instead of copying the back buffer. On top of it:
//   r_hdr 1:   16-bit float scene, so additive light (sabers, bolts,
//              explosions) builds up above full brightness; presenting it
//              rolls highlights off smoothly instead of clipping them.
//   r_bloom 1: threshold bloom of the 3D view (not the HUD) through a chain of
//              downsampled buffers.
//   r_motionBlur 1: the 3D view is blended into a running average of the
//              previous ones, kept in a float target, with a weight from the
//              game time since the last view (tr_motionblur.cpp), so the
//              trails last as long at any frame rate. Bloom and HDR work on
//              the blended view; the HUD drawn over it stays sharp.
// The color grade (r_colorGrade and co.) also moves to the end of the 3D view,
// so it no longer tints the HUD. The dynamic glow draws its objects into a
// target of its own sharing the scene's depth and blurs between two small
// targets, instead of copying the screen around.
// r_renderScale draws whole frames, HUD included, at the window's size times
// the scale: glConfig.vidWidth/vidHeight become that render size for the
// renderer and the client (the VMs keep the window size), the gamma pass
// finishes the frame in a target of that size, where screenshots and videos
// read it, and the frame is scaled to the window just before the swap.
// Everything is off by default; with r_fbo 1 and no effect the image is the
// same as without it. Programs are ARB assembly, the level the gamma and glow
// passes already need, embedded in the code so they also work on pure servers.

#include "tr_local.h"
#include "tr_motionblur.h"
#include "tr_renderscale.h"

cvar_t	*r_fbo;
cvar_t	*r_hdr;
cvar_t	*r_bloom;
cvar_t	*r_bloomIntensity;
cvar_t	*r_bloomThreshold;
cvar_t	*r_exposure;
cvar_t	*r_renderScale;
cvar_t	*r_motionBlur;
cvar_t	*r_motionBlurTime;

static PFNGLGENFRAMEBUFFERSPROC						qglGenFramebuffers;
static PFNGLDELETEFRAMEBUFFERSPROC					qglDeleteFramebuffers;
static PFNGLBINDFRAMEBUFFERPROC						qglBindFramebuffer;
static PFNGLFRAMEBUFFERTEXTURE2DPROC				qglFramebufferTexture2D;
static PFNGLFRAMEBUFFERRENDERBUFFERPROC				qglFramebufferRenderbuffer;
static PFNGLCHECKFRAMEBUFFERSTATUSPROC				qglCheckFramebufferStatus;
static PFNGLGENRENDERBUFFERSPROC					qglGenRenderbuffers;
static PFNGLDELETERENDERBUFFERSPROC					qglDeleteRenderbuffers;
static PFNGLBINDRENDERBUFFERPROC					qglBindRenderbuffer;
static PFNGLRENDERBUFFERSTORAGEPROC					qglRenderbufferStorage;
static PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC		qglRenderbufferStorageMultisample;
static PFNGLBLITFRAMEBUFFERPROC						qglBlitFramebuffer;
static PFNGLCLAMPCOLORARBPROC						qglClampColorARB;

#define BLOOM_LEVELS	5

typedef struct {
	GLuint	fbo;
	GLuint	texture;	// rectangle texture
	int		width, height;
} renderTarget_t;

static struct {
	qboolean		available;		// extensions present
	qboolean		active;			// r_fbo and everything created
	qboolean		hdr;
	qboolean		bloom;
	qboolean		floatTextures;	// for the post target, whatever r_hdr
	qboolean		drawing;		// the frame goes to the offscreen target
	int				width, height;
	int				samples;
	GLenum			format;			// scene color format

	renderTarget_t	scene;			// single sampled, sampled by the post passes
	GLuint			msaaFbo;		// multisampled draw target when MSAA is on
	GLuint			msaaColor, msaaDepth;
	GLuint			sceneDepth;
	renderTarget_t	blur[BLOOM_LEVELS];	// bloom chain, half size and down
	renderTarget_t	post;			// the view composited (HDR, bloom), copied back through the grade
	renderTarget_t	blend;			// video motion blur: the average of the frames so far
	GLuint			blendCopy;		// the finished frame, copied from the back buffer
	qboolean		blendFailed;	// no 16 bit target to blend in, until the next restart
	renderTarget_t	motion;			// r_motionBlur: the blend of the views so far, made on first use
	qboolean		motionFresh;	// motion holds no view yet
	int				motionTime;		// game time of the last view, and how many were blended at
	int				motionRepeat;	// that time: together they pick the view's dither pattern
	qboolean		motionFailed;	// motion couldn't be made: no retry until the targets are made again

	// r_renderScale
	qboolean		scaled;			// frames are drawn at the render size, then scaled to the window
	float			renderScale;	// the scale asked for
	int				maxSize;		// largest render target the GL can make
	int				windowWidth, windowHeight;	// the window's drawable, where frames are shown
	int				shownWidth, shownHeight;	// the window size the targets were made for
	renderTarget_t	final;			// the finished frame at the render size
	qboolean		showPending;	// final holds a frame the window hasn't shown

	GLuint			tapProgram;		// 4 bilinear taps, threshold, scale
	GLuint			copyProgram;
	GLuint			toneMapProgram;	// HDR: exposure, bloom and highlight roll-off
	GLuint			gradeProgram;	// copy through the color grade LUT
	GLuint			motionProgram;	// the view, with its weight in the motion blur as alpha

	// dynamic glow, created on first use
	struct {
		qboolean	tried, ok;
		GLuint		objectsFbo;		// glowing objects, scene depth; draws into tr.screenGlow
		GLuint		objectsColor;	// with MSAA: multisampled color, resolved into tr.screenGlow
		GLuint		resolveFbo;
		GLuint		blurFbo[2];		// tr.blurImage and blurTexture, ping-pong
		GLuint		blurTexture;
		int			width, height;	// glow size they were made for
	} glow;
} pfx;

// r_motionBlur in the front end (R_PostFXMotionBlend): the views blended so far
static struct {
	motionBlurHistory_t	history;
	int					frame;		// tr.frameCount of the last view blended
	float				fraction;	// RE_SetFrameClock: of the game's milliseconds
	double				clock;		// and the time frames are shown at
} motionFront;

static const char *pfxTapFP =
	"!!ARBfp1.0\n"
	"PARAM off = program.env[0];\n"		// (dx, dy, -dx, -dy) in source texels
	"PARAM ts = program.env[1];\n"		// (threshold, scale, 0, 0)
	"PARAM area = program.env[2];\n"	// source texels written this frame: min s t, max s t
	"PARAM quarter = { 0.25, 0.25, 0.25, 0.25 };\n"
	"PARAM zero = { 0, 0, 0, 0 };\n"
	"PARAM one = { 1, 1, 1, 1 };\n"
	"TEMP t0, t1, t2, t3, sum;\n"
	"ADD t0.xy, fragment.texcoord[0], off.xyxx;\n"
	"ADD t1.xy, fragment.texcoord[0], off.zwzz;\n"
	"ADD t2.xy, fragment.texcoord[0], off.xwxx;\n"
	"ADD t3.xy, fragment.texcoord[0], off.zyzz;\n"
	"MAX t0.xy, t0, area.xyxx;\n"
	"MAX t1.xy, t1, area.xyxx;\n"
	"MAX t2.xy, t2, area.xyxx;\n"
	"MAX t3.xy, t3, area.xyxx;\n"
	"MIN t0.xy, t0, area.zwzz;\n"
	"MIN t1.xy, t1, area.zwzz;\n"
	"MIN t2.xy, t2, area.zwzz;\n"
	"MIN t3.xy, t3, area.zwzz;\n"
	"TEX t0, t0, texture[0], RECT;\n"
	"TEX t1, t1, texture[0], RECT;\n"
	"TEX t2, t2, texture[0], RECT;\n"
	"TEX t3, t3, texture[0], RECT;\n"
	"ADD sum, t0, t1;\n"
	"ADD sum, sum, t2;\n"
	"ADD sum, sum, t3;\n"
	"MUL sum, sum, quarter;\n"
	"SUB sum.xyz, sum, ts.x;\n"
	"MAX sum.xyz, sum, zero;\n"
	"MUL result.color.xyz, sum, ts.y;\n"
	"MOV result.color.w, one.x;\n"
	"END\n";

static const char *pfxCopyFP =
	"!!ARBfp1.0\n"
	"TEX result.color, fragment.texcoord[0], texture[0], RECT;\n"
	"END\n";

// r_motionBlur: blended over the previous views with GL_SRC_ALPHA,
// GL_ONE_MINUS_SRC_ALPHA, the view takes the weight it was given. The target
// has 11 bits of precision: with a small weight (slow motion, 1000 fps) the
// change rounds to nothing before the blend reaches the view, which would
// leave a ghost of the old one. So the view is dithered by the rounding step
// (interleaved gradient noise, another pattern for each view), and the blend
// gets there on average, within a fraction of a display level.
static const char *pfxMotionFP =
	"!!ARBfp1.0\n"
	"PARAM view = program.env[0];\n"	// (weight, dither relative to the color, pattern offset, 0)
	"PARAM noise = { 0.06711056, 0.00583715, 52.9829189, 0.5 };\n"
	"TEMP color, n;\n"
	"TEX color, fragment.texcoord[0], texture[0], RECT;\n"
	"ADD n, fragment.position, view.z;\n"
	"MUL n.x, n.x, noise.x;\n"
	"MAD n.x, n.y, noise.y, n.x;\n"
	"FRC n.x, n.x;\n"
	"MUL n.x, n.x, noise.z;\n"
	"FRC n.x, n.x;\n"
	"SUB n.x, n.x, noise.w;\n"
	"MUL n.x, n.x, view.y;\n"
	"MAD result.color.xyz, color, n.x, color;\n"
	"MOV result.color.w, view.x;\n"
	"END\n";

// 64^3 LUT, sampled at texel centers so it is exact on its entries
static const char *pfxGradeFP =
	"!!ARBfp1.0\n"
	"PARAM lut = { 0.984375, 0.0078125, 0, 0 };\n"	// 63/64, 0.5/64
	"TEMP c, t;\n"
	"TEX c, fragment.texcoord[0], texture[0], RECT;\n"
	"MAD_SAT t.xyz, c, lut.x, lut.y;\n"
	"TEX result.color.xyz, t, texture[1], 3D;\n"
	"MOV result.color.w, c.w;\n"
	"END\n";

// Scene times exposure plus bloom, then the highlights: x below the knee is
// kept, above it an exponential shoulder with slope 1 at the knee approaches
// the white point (the LUT input that saturates) instead of clipping
static const char *pfxToneMapFP =
	"!!ARBfp1.0\n"
	"PARAM tm = program.env[0];\n"		// (knee, white - knee, log2(e) / (white - knee), exposure)
	"PARAM bl = program.env[1];\n"		// (bloom scale, 0, 0, 0)
	"PARAM bc = program.env[2];\n"		// bloom texcoord = (texcoord - bc.xy) * bc.zw
	"PARAM area = program.env[3];\n"	// bloom texels written this frame
	"PARAM zero = { 0, 0, 0, 0 };\n"
	"PARAM one = { 1, 1, 1, 1 };\n"
	"TEMP c, b, d, e, s;\n"
	"TEX c, fragment.texcoord[0], texture[0], RECT;\n"
	"SUB b.xy, fragment.texcoord[0], bc;\n"
	"MUL b.xy, b, bc.zwzz;\n"
	"MAX b.xy, b, area.xyxx;\n"
	"MIN b.xy, b, area.zwzz;\n"
	"TEX b, b, texture[1], RECT;\n"
	"MUL c.xyz, c, tm.w;\n"
	"MAD c.xyz, b, bl.x, c;\n"
	"SUB d.xyz, c, tm.x;\n"
	"MAX e.xyz, d, zero;\n"
	"MUL s.xyz, e, -tm.z;\n"
	"EX2 s.x, s.x;\n"
	"EX2 s.y, s.y;\n"
	"EX2 s.z, s.z;\n"
	"SUB s.xyz, one, s;\n"
	"MAD s.xyz, s, tm.y, tm.x;\n"
	"CMP result.color.xyz, d, c, s;\n"
	"MOV result.color.w, c.w;\n"
	"END\n";

// a packed depth stencil renderbuffer, attached the way both
// ARB_framebuffer_object and EXT_packed_depth_stencil accept
static void R_AttachDepthStencil( GLuint renderbuffer ) {
	qglFramebufferRenderbuffer( GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, renderbuffer );
	qglFramebufferRenderbuffer( GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, renderbuffer );
}

// a failed creation attempt leaves GL errors that a retry must not inherit
static void R_ClearGLErrors( void ) {
	for ( int i = 0; i < 16 && qglGetError() != GL_NO_ERROR; i++ ) {
	}
}

static GLuint R_PostFXProgram( const char *text ) {
	GLuint	program = 0;
	GLint	errorPos = -1;

	qglGenProgramsARB( 1, &program );
	qglBindProgramARB( GL_FRAGMENT_PROGRAM_ARB, program );
	qglProgramStringARB( GL_FRAGMENT_PROGRAM_ARB, GL_PROGRAM_FORMAT_ASCII_ARB, (int)strlen( text ), text );
	qglGetIntegerv( GL_PROGRAM_ERROR_POSITION_ARB, &errorPos );
	if ( errorPos != -1 ) {
		ri.Printf( PRINT_WARNING, "post-process program error at %i: %s\n", errorPos,
			(const char *)qglGetString( GL_PROGRAM_ERROR_STRING_ARB ) );
		qglDeleteProgramsARB( 1, &program );
		return 0;
	}
	return program;
}

static qboolean R_CreateTarget( renderTarget_t *rt, int width, int height, GLenum format, GLuint depth ) {
	rt->width = width;
	rt->height = height;
	rt->texture = R_AllocTextureName();

	qglBindTexture( GL_TEXTURE_RECTANGLE_ARB, rt->texture );
	qglTexImage2D( GL_TEXTURE_RECTANGLE_ARB, 0, format, width, height, 0, GL_RGBA,
		( format == GL_RGBA16F || format == GL_RGB16F ) ? GL_FLOAT : GL_UNSIGNED_BYTE, NULL );
	qglTexParameteri( GL_TEXTURE_RECTANGLE_ARB, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
	qglTexParameteri( GL_TEXTURE_RECTANGLE_ARB, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
	qglTexParameteri( GL_TEXTURE_RECTANGLE_ARB, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE );
	qglTexParameteri( GL_TEXTURE_RECTANGLE_ARB, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE );

	qglGenFramebuffers( 1, &rt->fbo );
	qglBindFramebuffer( GL_FRAMEBUFFER, rt->fbo );
	qglFramebufferTexture2D( GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_RECTANGLE_ARB, rt->texture, 0 );
	if ( depth ) {
		R_AttachDepthStencil( depth );
	}
	return (qboolean)( qglCheckFramebufferStatus( GL_FRAMEBUFFER ) == GL_FRAMEBUFFER_COMPLETE );
}

static void R_DestroyGlowTargets( void ) {
	GLuint fbos[] = { pfx.glow.objectsFbo, pfx.glow.resolveFbo, pfx.glow.blurFbo[0], pfx.glow.blurFbo[1] };

	for ( size_t i = 0; i < ARRAY_LEN( fbos ); i++ ) {
		if ( fbos[i] ) {
			qglDeleteFramebuffers( 1, &fbos[i] );
		}
	}
	if ( pfx.glow.objectsColor ) {
		qglDeleteRenderbuffers( 1, &pfx.glow.objectsColor );
	}
	if ( pfx.glow.blurTexture ) {
		qglDeleteTextures( 1, &pfx.glow.blurTexture );
	}
	Com_Memset( &pfx.glow, 0, sizeof( pfx.glow ) );
}

static void R_DestroyBlendTargets( void ) {
	if ( pfx.blend.fbo ) {
		qglDeleteFramebuffers( 1, &pfx.blend.fbo );
		qglDeleteTextures( 1, &pfx.blend.texture );
	}
	if ( pfx.blendCopy ) {
		qglDeleteTextures( 1, &pfx.blendCopy );
	}
	Com_Memset( &pfx.blend, 0, sizeof( pfx.blend ) );
	pfx.blendCopy = 0;
}

static void R_DestroyMotionTarget( void ) {
	if ( pfx.motion.fbo ) {
		qglDeleteFramebuffers( 1, &pfx.motion.fbo );
	}
	if ( pfx.motion.texture ) {
		qglDeleteTextures( 1, &pfx.motion.texture );
	}
	Com_Memset( &pfx.motion, 0, sizeof( pfx.motion ) );
}

static void R_DestroyTargets( void ) {
	if ( !qglDeleteFramebuffers ) {
		return;
	}
	R_DestroyGlowTargets();
	R_DestroyBlendTargets();
	R_DestroyMotionTarget();
	pfx.motionFailed = qfalse;
	if ( pfx.scene.fbo ) {
		qglDeleteFramebuffers( 1, &pfx.scene.fbo );
		qglDeleteTextures( 1, &pfx.scene.texture );
	}
	for ( int i = 0; i < BLOOM_LEVELS; i++ ) {
		if ( pfx.blur[i].fbo ) {
			qglDeleteFramebuffers( 1, &pfx.blur[i].fbo );
			qglDeleteTextures( 1, &pfx.blur[i].texture );
		}
	}
	if ( pfx.post.fbo ) {
		qglDeleteFramebuffers( 1, &pfx.post.fbo );
		qglDeleteTextures( 1, &pfx.post.texture );
	}
	if ( pfx.final.fbo ) {
		qglDeleteFramebuffers( 1, &pfx.final.fbo );
		qglDeleteTextures( 1, &pfx.final.texture );
	}
	if ( pfx.msaaFbo ) {
		qglDeleteFramebuffers( 1, &pfx.msaaFbo );
		qglDeleteRenderbuffers( 1, &pfx.msaaColor );
		qglDeleteRenderbuffers( 1, &pfx.msaaDepth );
	}
	if ( pfx.sceneDepth ) {
		qglDeleteRenderbuffers( 1, &pfx.sceneDepth );
	}
	Com_Memset( &pfx.scene, 0, sizeof( pfx.scene ) );
	Com_Memset( pfx.blur, 0, sizeof( pfx.blur ) );
	Com_Memset( &pfx.post, 0, sizeof( pfx.post ) );
	Com_Memset( &pfx.final, 0, sizeof( pfx.final ) );
	pfx.msaaFbo = pfx.msaaColor = pfx.msaaDepth = pfx.sceneDepth = 0;
	pfx.showPending = qfalse;
}

static qboolean R_CreateTargetsFormat( GLenum format ) {
	pfx.format = format;
	pfx.width = glConfig.vidWidth;
	pfx.height = glConfig.vidHeight;
	pfx.shownWidth = pfx.scaled ? pfx.windowWidth : pfx.width;
	pfx.shownHeight = pfx.scaled ? pfx.windowHeight : pfx.height;
	pfx.samples = tr.msaaSamples > 1 ? tr.msaaSamples : 0;

	if ( pfx.samples ) {
		// draw into multisampled storage, resolve into the scene texture
		qglGenRenderbuffers( 1, &pfx.msaaColor );
		qglBindRenderbuffer( GL_RENDERBUFFER, pfx.msaaColor );
		qglRenderbufferStorageMultisample( GL_RENDERBUFFER, pfx.samples, format, pfx.width, pfx.height );
		qglGenRenderbuffers( 1, &pfx.msaaDepth );
		qglBindRenderbuffer( GL_RENDERBUFFER, pfx.msaaDepth );
		qglRenderbufferStorageMultisample( GL_RENDERBUFFER, pfx.samples, GL_DEPTH24_STENCIL8, pfx.width, pfx.height );

		qglGenFramebuffers( 1, &pfx.msaaFbo );
		qglBindFramebuffer( GL_FRAMEBUFFER, pfx.msaaFbo );
		qglFramebufferRenderbuffer( GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, pfx.msaaColor );
		R_AttachDepthStencil( pfx.msaaDepth );
		if ( qglCheckFramebufferStatus( GL_FRAMEBUFFER ) != GL_FRAMEBUFFER_COMPLETE ) {
			return qfalse;
		}
		if ( !R_CreateTarget( &pfx.scene, pfx.width, pfx.height, format, 0 ) ) {
			return qfalse;
		}
	} else {
		qglGenRenderbuffers( 1, &pfx.sceneDepth );
		qglBindRenderbuffer( GL_RENDERBUFFER, pfx.sceneDepth );
		qglRenderbufferStorage( GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, pfx.width, pfx.height );
		if ( !R_CreateTarget( &pfx.scene, pfx.width, pfx.height, format, pfx.sceneDepth ) ) {
			return qfalse;
		}
	}
	qglClearColor( 0.0f, 0.0f, 0.0f, 1.0f );
	qglClear( GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT );

	if ( pfx.bloom ) {
		// from half the window's size, so the bloom keeps its size on the
		// screen at any r_renderScale (R_BloomChain)
		int w = pfx.shownWidth, h = pfx.shownHeight;

		for ( int i = 0; i < BLOOM_LEVELS; i++ ) {
			w = MAX( 1, w / 2 );
			h = MAX( 1, h / 2 );
			// the blur chain holds no alpha
			if ( !R_CreateTarget( &pfx.blur[i], w, h, pfx.hdr ? GL_RGBA16F : GL_RGBA8, 0 ) ) {
				return qfalse;
			}
		}
	}
	// 16 bits when possible: the grade gets stored again after it
	if ( !( pfx.floatTextures && R_CreateTarget( &pfx.post, pfx.width, pfx.height, GL_RGBA16F, 0 ) ) ) {
		if ( pfx.post.fbo ) {
			qglDeleteFramebuffers( 1, &pfx.post.fbo );
			qglDeleteTextures( 1, &pfx.post.texture );
			Com_Memset( &pfx.post, 0, sizeof( pfx.post ) );
		}
		if ( !R_CreateTarget( &pfx.post, pfx.width, pfx.height, GL_RGBA8, 0 ) ) {
			return qfalse;
		}
	}
	// r_renderScale: the gamma pass finishes the frame in it
	if ( pfx.scaled && !R_CreateTarget( &pfx.final, pfx.width, pfx.height, GL_RGBA8, 0 ) ) {
		return qfalse;
	}
	return qtrue;
}

// The scene keeps an alpha channel only if the window has one, so blends
// with the destination alpha work as they do on screen: without alpha bits
// it reads as 1. Float RGB isn't always renderable, then RGBA is used.
static qboolean R_CreateTargets( void ) {
	GLint alphaBits = 0;

	qglBindFramebuffer( GL_FRAMEBUFFER, 0 );
	qglGetIntegerv( GL_ALPHA_BITS, &alphaBits );

	const GLenum preferred = pfx.hdr ? ( alphaBits ? GL_RGBA16F : GL_RGB16F ) : ( alphaBits ? GL_RGBA8 : GL_RGB8 );
	if ( R_CreateTargetsFormat( preferred ) ) {
		return qtrue;
	}
	R_DestroyTargets();
	R_ClearGLErrors();
	if ( preferred == GL_RGB16F || preferred == GL_RGB8 ) {
		return R_CreateTargetsFormat( pfx.hdr ? GL_RGBA16F : GL_RGBA8 );
	}
	return qfalse;
}

/*
==================
R_ApplyRenderScale

After each WIN_UpdateGLConfig, which puts the window's drawable size in
glConfig.vidWidth/vidHeight. With r_renderScale they become the render size,
which the renderer and the client then work at (2D included), and the
drawable size is kept here to show the frames. displayScale stays the
window's: the console converts its text size with re.GetRenderScale.
==================
*/
void R_ApplyRenderScale( void ) {
	pfx.windowWidth = glConfig.vidWidth;
	pfx.windowHeight = glConfig.vidHeight;
	if ( !pfx.scaled || pfx.windowWidth <= 0 || pfx.windowHeight <= 0 ) {
		return;
	}
	R_RenderScaleSize( pfx.windowWidth, pfx.windowHeight, pfx.renderScale, pfx.maxSize,
		&glConfig.vidWidth, &glConfig.vidHeight );
}

// r_renderScale on, before the targets are made at the render size
static void R_StartRenderScale( float scale ) {
	GLint renderbufferSize = 0, rectangleSize = 0, viewportSize[2] = { 0, 0 };

	// the scene is in renderbuffers and rectangle textures, drawn through
	// viewports of the full size
	qglGetIntegerv( GL_MAX_RENDERBUFFER_SIZE, &renderbufferSize );
	qglGetIntegerv( GL_MAX_RECTANGLE_TEXTURE_SIZE_ARB, &rectangleSize );
	qglGetIntegerv( GL_MAX_VIEWPORT_DIMS, viewportSize );
	pfx.maxSize = 0;
	const GLint limits[] = { renderbufferSize, rectangleSize, viewportSize[0], viewportSize[1] };
	for ( size_t i = 0; i < ARRAY_LEN( limits ); i++ ) {
		if ( limits[i] > 0 && ( !pfx.maxSize || limits[i] < pfx.maxSize ) ) {
			pfx.maxSize = limits[i];
		}
	}

	pfx.renderScale = scale;
	pfx.scaled = qtrue;
	R_ApplyRenderScale();
}

// the targets couldn't be made at the render size: r_renderScale off, and
// another try at the window's size
static qboolean R_RetryWithoutScale( void ) {
	ri.Printf( PRINT_WARNING, "r_renderScale: couldn't create the render targets at %ix%i, rendering at the window size\n",
		glConfig.vidWidth, glConfig.vidHeight );
	R_DestroyTargets();
	R_ClearGLErrors();
	pfx.scaled = qfalse;
	glConfig.vidWidth = pfx.windowWidth;
	glConfig.vidHeight = pfx.windowHeight;
	return R_CreateTargets();
}

/*
==================
R_InitPostFX

Called at the end of R_Init, after the shaders (gamma program) exist
==================
*/
void R_InitPostFX( void ) {
	r_fbo = ri.Cvar_Get( "r_fbo", "0", CVAR_ARCHIVE | CVAR_GLOBAL | CVAR_LATCH );
	r_hdr = ri.Cvar_Get( "r_hdr", "0", CVAR_ARCHIVE | CVAR_GLOBAL | CVAR_LATCH );
	r_bloom = ri.Cvar_Get( "r_bloom", "0", CVAR_ARCHIVE | CVAR_GLOBAL | CVAR_LATCH );
	r_bloomIntensity = ri.Cvar_Get( "r_bloomIntensity", "0.5", CVAR_ARCHIVE | CVAR_GLOBAL );
	r_bloomThreshold = ri.Cvar_Get( "r_bloomThreshold", "0.75", CVAR_ARCHIVE | CVAR_GLOBAL );
	r_exposure = ri.Cvar_Get( "r_exposure", "1", CVAR_ARCHIVE | CVAR_GLOBAL );
	r_renderScale = ri.Cvar_Get( "r_renderScale", "1", CVAR_ARCHIVE | CVAR_GLOBAL | CVAR_LATCH );
	// not latched: the blend target is made on first use, and freed when off
	r_motionBlur = ri.Cvar_Get( "r_motionBlur", "0", CVAR_ARCHIVE | CVAR_GLOBAL );
	r_motionBlurTime = ri.Cvar_Get( "r_motionBlurTime", "12", CVAR_ARCHIVE | CVAR_GLOBAL );
	r_motionBlur->modified = qtrue;		// says again if it can't work with this renderer

	Com_Memset( &pfx, 0, sizeof( pfx ) );
	R_MotionBlurReset( &motionFront.history );
	motionFront.frame = -1;
	// InitOpenGL left the window's drawable size in glConfig
	R_ApplyRenderScale();
	const float renderScale = R_RenderScaleValue( r_renderScale->value );

	if ( !r_fbo->integer ) {
		if ( renderScale != 1.0f ) {
			ri.Printf( PRINT_WARNING, "r_renderScale: needs r_fbo 1\n" );
		}
		return;
	}

	const qboolean core = (qboolean)( GL_CheckForExtension( "GL_ARB_framebuffer_object" ) );
	if ( !core && !( GL_CheckForExtension( "GL_EXT_framebuffer_object" ) && GL_CheckForExtension( "GL_EXT_framebuffer_blit" ) &&
		GL_CheckForExtension( "GL_EXT_framebuffer_multisample" ) && GL_CheckForExtension( "GL_EXT_packed_depth_stencil" ) ) ) {
		ri.Printf( PRINT_WARNING, "r_fbo: framebuffer objects are not supported\n" );
		return;
	}
	if ( r_gammamethod->integer != GAMMA_POSTPROCESSING || !tr.gammaPixelShader ) {
		ri.Printf( PRINT_WARNING, "r_fbo: needs the post-process gamma (r_gammamethod 2)\n" );
		return;
	}
	if ( glConfig.stereoEnabled ) {
		ri.Printf( PRINT_WARNING, "r_fbo: not available in stereo\n" );
		return;
	}

#define PFX_PROC( name, ext ) q##name = ( decltype( q##name ) )WIN_GL_GetProcAddress( core ? #name : #name ext )
	PFX_PROC( glGenFramebuffers, "EXT" );
	PFX_PROC( glDeleteFramebuffers, "EXT" );
	PFX_PROC( glBindFramebuffer, "EXT" );
	PFX_PROC( glFramebufferTexture2D, "EXT" );
	PFX_PROC( glFramebufferRenderbuffer, "EXT" );
	PFX_PROC( glCheckFramebufferStatus, "EXT" );
	PFX_PROC( glGenRenderbuffers, "EXT" );
	PFX_PROC( glDeleteRenderbuffers, "EXT" );
	PFX_PROC( glBindRenderbuffer, "EXT" );
	PFX_PROC( glRenderbufferStorage, "EXT" );
	PFX_PROC( glRenderbufferStorageMultisample, "EXT" );
	PFX_PROC( glBlitFramebuffer, "EXT" );
#undef PFX_PROC
	qglClampColorARB = (PFNGLCLAMPCOLORARBPROC)WIN_GL_GetProcAddress( "glClampColorARB" );

	if ( !qglGenFramebuffers || !qglBindFramebuffer || !qglFramebufferTexture2D || !qglFramebufferRenderbuffer ||
		!qglCheckFramebufferStatus || !qglGenRenderbuffers || !qglBindRenderbuffer || !qglRenderbufferStorage ||
		!qglRenderbufferStorageMultisample || !qglBlitFramebuffer || !qglDeleteFramebuffers || !qglDeleteRenderbuffers ) {
		ri.Printf( PRINT_WARNING, "r_fbo: missing framebuffer functions\n" );
		return;
	}
	pfx.available = qtrue;

	int major = 1;
	sscanf( glConfig.version_string, "%d", &major );
	// the RGBA16F formats come with ARB_texture_float or GL 3.0
	pfx.floatTextures = (qboolean)( GL_CheckForExtension( "GL_ARB_texture_float" ) || major >= 3 );
	pfx.hdr = (qboolean)( r_hdr->integer && pfx.floatTextures );
	if ( r_hdr->integer && !pfx.hdr ) {
		ri.Printf( PRINT_WARNING, "r_hdr: float textures are not supported\n" );
	}
	pfx.bloom = (qboolean)!!r_bloom->integer;

	pfx.tapProgram = R_PostFXProgram( pfxTapFP );
	pfx.copyProgram = R_PostFXProgram( pfxCopyFP );
	pfx.toneMapProgram = R_PostFXProgram( pfxToneMapFP );
	pfx.gradeProgram = R_PostFXProgram( pfxGradeFP );
	pfx.motionProgram = R_PostFXProgram( pfxMotionFP );
	if ( !pfx.tapProgram || !pfx.copyProgram || !pfx.toneMapProgram || !pfx.gradeProgram ) {
		pfx.bloom = qfalse;
		pfx.hdr = qfalse;
	}

	// the tap program shows the frames of r_renderScale in the window
	if ( renderScale != 1.0f ) {
		if ( pfx.tapProgram ) {
			R_StartRenderScale( renderScale );
		} else {
			ri.Printf( PRINT_WARNING, "r_renderScale: the post-process programs failed\n" );
		}
	}

	// a scale above 1 may be more than the GPU can hold, it goes first; below
	// 1 the size isn't the problem, and a GPU without float targets keeps it
	qboolean created = R_CreateTargets();
	if ( !created && pfx.scaled && pfx.renderScale > 1.0f ) {
		created = R_RetryWithoutScale();
	}
	if ( !created && pfx.hdr ) {
		ri.Printf( PRINT_WARNING, "r_hdr: can't render to float textures\n" );
		R_DestroyTargets();
		R_ClearGLErrors();
		pfx.hdr = qfalse;
		created = R_CreateTargets();
	}
	if ( !created && pfx.scaled ) {
		created = R_RetryWithoutScale();
	}
	if ( !created ) {
		ri.Printf( PRINT_WARNING, "r_fbo: couldn't create the render targets\n" );
		R_DestroyTargets();
		R_ClearGLErrors();
		qglBindFramebuffer( GL_FRAMEBUFFER, 0 );
		return;
	}

	if ( pfx.hdr && qglClampColorARB ) {
		// keep additive light above 1.0 in the float scene
		qglClampColorARB( GL_CLAMP_FRAGMENT_COLOR_ARB, GL_FALSE );
	}

	qglBindFramebuffer( GL_FRAMEBUFFER, 0 );
	pfx.active = qtrue;
	if ( pfx.hdr || pfx.scaled ) {
		// the glow pass copies the scene into sceneImage and draws it back,
		// and the glow images have the render size
		R_UpdateImages();
	}
	// the color grade moves from the gamma LUT to the end of the view
	R_SetColorMappings();
	ri.Printf( PRINT_ALL, "...rendering offscreen (%ix%i%s%s%s%s)\n", pfx.width, pfx.height,
		pfx.samples ? va( ", MSAA %ix", pfx.samples ) : "", pfx.hdr ? ", HDR" : "", pfx.bloom ? ", bloom" : "",
		pfx.scaled ? va( ", scaled to %ix%i", pfx.windowWidth, pfx.windowHeight ) : "" );
}

void R_ShutdownPostFX( void ) {
	if ( !pfx.available ) {
		return;
	}
	qglBindFramebuffer( GL_FRAMEBUFFER, 0 );
	R_DestroyTargets();
	const GLuint programs[] = { pfx.tapProgram, pfx.copyProgram, pfx.toneMapProgram, pfx.gradeProgram, pfx.motionProgram };
	for ( size_t i = 0; i < ARRAY_LEN( programs ); i++ ) {
		if ( programs[i] ) {
			qglDeleteProgramsARB( 1, &programs[i] );
		}
	}
	Com_Memset( &pfx, 0, sizeof( pfx ) );
}

// window resized: recreate the targets at the new size. Without room for
// r_renderScale, the render size goes back to the window's.
void R_ResizePostFX( void ) {
	if ( !pfx.active || ( pfx.width == glConfig.vidWidth && pfx.height == glConfig.vidHeight ) ) {
		return;
	}
	qglBindFramebuffer( GL_FRAMEBUFFER, 0 );
	R_DestroyTargets();
	qboolean created = R_CreateTargets();
	if ( !created && pfx.scaled ) {
		created = R_RetryWithoutScale();
	}
	if ( !created ) {
		ri.Printf( PRINT_WARNING, "r_fbo: couldn't resize the render targets, rendering to the window\n" );
		R_DestroyTargets();
		R_ClearGLErrors();
		pfx.active = qfalse;
		qglBindFramebuffer( GL_FRAMEBUFFER, 0 );
		// the grade goes back into the gamma LUT
		R_SetColorMappings();
		return;
	}
	qglBindFramebuffer( GL_FRAMEBUFFER, 0 );
}

// the color grade is applied at the end of the 3D view (R_SetColorMappings)
qboolean R_PostFXGradesView( void ) {
	return pfx.active;
}

qboolean R_PostFXActive( void ) {
	return pfx.active;
}

// format of tr.sceneImage, which the glow pass fills with copies of the scene
GLenum R_PostFXSceneFormat( void ) {
	return pfx.active && pfx.hdr ? GL_RGBA16F : GL_RGBA8;
}

/*
==================
R_PostFXBindScene

Frame start (RB_DrawBuffer): the back buffer of mono rendering is replaced by
the offscreen target. Returns qfalse to draw to the window as usual. With
r_renderScale every frame goes through it, r_drawBuffer GL_FRONT included.
==================
*/
qboolean R_PostFXBindScene( GLenum buffer ) {
	if ( pfx.motion.fbo && !r_motionBlur->integer ) {
		R_DestroyMotionTarget();	// r_motionBlur turned off: nothing kept for it
	}
	if ( !pfx.active || ( buffer != GL_BACK && !pfx.scaled ) ) {
		pfx.drawing = qfalse;
		return qfalse;
	}
	qglBindFramebuffer( GL_FRAMEBUFFER, pfx.samples ? pfx.msaaFbo : pfx.scene.fbo );
	qglDrawBuffer( GL_COLOR_ATTACHMENT0 );
	qglReadBuffer( GL_COLOR_ATTACHMENT0 );
	pfx.drawing = qtrue;
	return qtrue;
}

// the frame hasn't reached the window yet
qboolean R_PostFXPending( void ) {
	return pfx.drawing;
}

// what the scene is drawn to, 0 for the window: for a pass with its own target
GLuint R_PostFXFramebuffer( void ) {
	return !pfx.drawing ? 0 : pfx.samples ? pfx.msaaFbo : pfx.scene.fbo;
}

static qboolean R_FramebufferComplete( void ) {
	return (qboolean)( qglCheckFramebufferStatus( GL_FRAMEBUFFER ) == GL_FRAMEBUFFER_COMPLETE );
}

// render targets of the dynamic glow, on the glow images (R_BindGlowImages)
static qboolean R_CreateGlowTargets( void ) {
	const GLuint depth = pfx.samples ? pfx.msaaDepth : pfx.sceneDepth;

	pfx.glow.width = tr.glowWidth;
	pfx.glow.height = tr.glowHeight;

	qglGenFramebuffers( 1, &pfx.glow.objectsFbo );
	qglBindFramebuffer( GL_FRAMEBUFFER, pfx.glow.objectsFbo );
	if ( pfx.samples ) {
		// 8 bits per channel, as the classic glow copies them from the
		// window: 16 bit samples would cost 236 MB at 8x MSAA in 1440p. The
		// resolve wants the same format in tr.screenGlow; the blur targets
		// keep 16 bits.
		qglBindTexture( GL_TEXTURE_RECTANGLE_ARB, tr.screenGlow );
		qglTexImage2D( GL_TEXTURE_RECTANGLE_ARB, 0, GL_RGBA8, pfx.width, pfx.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL );
		qglGenRenderbuffers( 1, &pfx.glow.objectsColor );
		qglBindRenderbuffer( GL_RENDERBUFFER, pfx.glow.objectsColor );
		qglRenderbufferStorageMultisample( GL_RENDERBUFFER, pfx.samples, GL_RGBA8, pfx.width, pfx.height );
		qglFramebufferRenderbuffer( GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, pfx.glow.objectsColor );
	} else {
		qglFramebufferTexture2D( GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_RECTANGLE_ARB, tr.screenGlow, 0 );
	}
	R_AttachDepthStencil( depth );
	if ( !R_FramebufferComplete() ) {
		return qfalse;
	}
	if ( pfx.samples ) {
		qglGenFramebuffers( 1, &pfx.glow.resolveFbo );
		qglBindFramebuffer( GL_FRAMEBUFFER, pfx.glow.resolveFbo );
		qglFramebufferTexture2D( GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_RECTANGLE_ARB, tr.screenGlow, 0 );
		if ( !R_FramebufferComplete() ) {
			return qfalse;
		}
	}

	pfx.glow.blurTexture = R_AllocTextureName();
	qglBindTexture( GL_TEXTURE_RECTANGLE_ARB, pfx.glow.blurTexture );
	qglTexImage2D( GL_TEXTURE_RECTANGLE_ARB, 0, GL_RGBA16, tr.glowWidth, tr.glowHeight, 0, GL_RGBA, GL_UNSIGNED_SHORT, NULL );
	qglTexParameteri( GL_TEXTURE_RECTANGLE_ARB, GL_TEXTURE_MIN_FILTER, GL_LINEAR );
	qglTexParameteri( GL_TEXTURE_RECTANGLE_ARB, GL_TEXTURE_MAG_FILTER, GL_LINEAR );
	// GL_CLAMP like tr.blurImage, not GL_CLAMP_TO_EDGE: the taps near the
	// screen edges blend in the black border, so the glow fades there as
	// with the classic copies instead of piling up
	qglTexParameteri( GL_TEXTURE_RECTANGLE_ARB, GL_TEXTURE_WRAP_S, GL_CLAMP );
	qglTexParameteri( GL_TEXTURE_RECTANGLE_ARB, GL_TEXTURE_WRAP_T, GL_CLAMP );

	const GLuint blurTextures[2] = { tr.blurImage, pfx.glow.blurTexture };
	for ( int i = 0; i < 2; i++ ) {
		qglGenFramebuffers( 1, &pfx.glow.blurFbo[i] );
		qglBindFramebuffer( GL_FRAMEBUFFER, pfx.glow.blurFbo[i] );
		qglFramebufferTexture2D( GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_RECTANGLE_ARB, blurTextures[i], 0 );
		if ( !R_FramebufferComplete() ) {
			return qfalse;
		}
	}
	return qtrue;
}

/*
==================
R_PostFXGlowBegin

Dynamic glow with r_fbo (RB_DrawSurfs): binds the glow objects' target,
which shares the scene depth, cleared. Returns qfalse for the classic path
with copies (not drawing offscreen, or the targets can't be made).
==================
*/
qboolean R_PostFXGlowBegin( void ) {
	if ( !pfx.drawing ) {
		return qfalse;
	}
	if ( pfx.glow.tried && ( pfx.glow.width != tr.glowWidth || pfx.glow.height != tr.glowHeight ) ) {
		R_DestroyGlowTargets();		// glow size changed
	}
	if ( !pfx.glow.tried ) {
		pfx.glow.ok = R_CreateGlowTargets();
		if ( !pfx.glow.ok ) {
			ri.Printf( PRINT_WARNING, "r_fbo: couldn't create the glow targets, using copies\n" );
			// nothing half made is kept, and the GL errors of the attempt
			// don't reach RE_BeginFrame (fatal with r_ignoreGLErrors 0)
			R_DestroyGlowTargets();
			R_ClearGLErrors();
			pfx.glow.width = tr.glowWidth;
			pfx.glow.height = tr.glowHeight;
		}
		pfx.glow.tried = qtrue;
	}
	if ( !pfx.glow.ok ) {
		qglBindFramebuffer( GL_FRAMEBUFFER, pfx.samples ? pfx.msaaFbo : pfx.scene.fbo );
		return qfalse;
	}
	qglBindFramebuffer( GL_FRAMEBUFFER, pfx.glow.objectsFbo );
	// all of it, not just the view the scissor is set to: the blur reads
	// the whole target, older glow would stay around a smaller view
	qglScissor( 0, 0, pfx.width, pfx.height );
	qglClearColor( 0.0f, 0.0f, 0.0f, 0.0f );
	qglClear( GL_COLOR_BUFFER_BIT );
	return qtrue;
}

// glowing objects drawn: resolve them into tr.screenGlow with MSAA, the
// whole target or only area (x, y, width, height), all the blur reads of a
// mirror or portal view
void R_PostFXGlowObjectsDone( const int *area ) {
	if ( pfx.samples ) {
		const int x = area ? area[0] : 0, y = area ? area[1] : 0;
		const int w = area ? area[2] : pfx.width, h = area ? area[3] : pfx.height;

		// the scissor would limit the blit to the view
		qglScissor( x, y, w, h );
		qglBindFramebuffer( GL_READ_FRAMEBUFFER, pfx.glow.objectsFbo );
		qglBindFramebuffer( GL_DRAW_FRAMEBUFFER, pfx.glow.resolveFbo );
		qglBlitFramebuffer( x, y, x + w, y + h, x, y, x + w, y + h, GL_COLOR_BUFFER_BIT, GL_NEAREST );
	}
}

// binds the target of a blur pass, chosen so the last pass ends in
// tr.blurImage, and returns its texture, the source of the next pass
GLuint R_PostFXGlowBlurTarget( int pass, int passes ) {
	const int target = ( passes - 1 - pass ) & 1;	// 0: tr.blurImage

	qglBindFramebuffer( GL_FRAMEBUFFER, pfx.glow.blurFbo[target] );
	qglViewport( 0, 0, tr.glowWidth, tr.glowHeight );
	qglScissor( 0, 0, tr.glowWidth, tr.glowHeight );
	return target ? pfx.glow.blurTexture : tr.blurImage;
}

// back to the scene for the glow overlay
void R_PostFXGlowEnd( void ) {
	qglBindFramebuffer( GL_FRAMEBUFFER, pfx.samples ? pfx.msaaFbo : pfx.scene.fbo );
}

// copies the multisampled image into the scene texture
static void R_ResolveScene( int x, int y, int w, int h ) {
	if ( !pfx.samples ) {
		return;
	}
	qglBindFramebuffer( GL_READ_FRAMEBUFFER, pfx.msaaFbo );
	qglBindFramebuffer( GL_DRAW_FRAMEBUFFER, pfx.scene.fbo );
	qglBlitFramebuffer( x, y, x + w, y + h, x, y, x + w, y + h, GL_COLOR_BUFFER_BIT, GL_NEAREST );
}

/*
==================
R_PostFXCopyFrameArea

glCopyTexSubImage2D of an area of the frame being drawn into the same area
of the bound rectangle texture (glow pass). Multisampled framebuffers can't
be copied from: the area is resolved into the scene target first.
==================
*/
void R_PostFXCopyFrameArea( int x, int y, int width, int height ) {
	if ( pfx.drawing && pfx.samples ) {
		R_ResolveScene( x, y, width, height );
		qglBindFramebuffer( GL_READ_FRAMEBUFFER, pfx.scene.fbo );
		qglCopyTexSubImage2D( GL_TEXTURE_RECTANGLE_ARB, 0, x, y, x, y, width, height );
		qglBindFramebuffer( GL_FRAMEBUFFER, pfx.msaaFbo );
		return;
	}
	qglCopyTexSubImage2D( GL_TEXTURE_RECTANGLE_ARB, 0, x, y, x, y, width, height );
}

void R_PostFXCopyFrame( int width, int height ) {
	R_PostFXCopyFrameArea( 0, 0, width, height );
}

// draws a source rectangle over the whole current viewport
static void R_DrawQuad( float s0, float t0, float s1, float t1 ) {
	backEnd.pc.c_drawCalls++;
	qglBegin( GL_QUADS );
	qglTexCoord2f( s0, t0 );
	qglVertex2f( -1.0f, -1.0f );
	qglTexCoord2f( s0, t1 );
	qglVertex2f( -1.0f, 1.0f );
	qglTexCoord2f( s1, t1 );
	qglVertex2f( 1.0f, 1.0f );
	qglTexCoord2f( s1, t0 );
	qglVertex2f( 1.0f, -1.0f );
	qglEnd();
}

// one 4-tap pass from a rectangle texture into the current target
static void R_TapPass( GLuint source, float s0, float t0, float s1, float t1, float offset, float threshold, float scale ) {
	qglBindTexture( GL_TEXTURE_RECTANGLE_ARB, source );
	backEnd.pc.c_binds++;
	qglProgramEnvParameter4fARB( GL_FRAGMENT_PROGRAM_ARB, 0, offset, offset, -offset, -offset );
	qglProgramEnvParameter4fARB( GL_FRAGMENT_PROGRAM_ARB, 1, threshold, scale, 0.0f, 0.0f );
	// the taps stay inside the source rectangle: the rest of the texture
	// may hold an older, larger view
	qglProgramEnvParameter4fARB( GL_FRAGMENT_PROGRAM_ARB, 2, s0 + 0.5f, t0 + 0.5f, s1 - 0.5f, t1 - 0.5f );
	R_DrawQuad( s0, t0, s1, t1 );
}

static void R_SetTarget( GLuint fbo, int x, int y, int w, int h ) {
	qglBindFramebuffer( GL_FRAMEBUFFER, fbo );
	qglViewport( x, y, w, h );
	qglScissor( x, y, w, h );
}

// state for the full screen passes, through the gamma vertex program which
// passes clip space positions as they are
static void R_BeginPasses( void ) {
	GL_State( GLS_DEPTHTEST_DISABLE );
	qglDisable( GL_CLIP_PLANE0 );
	GL_Cull( CT_TWO_SIDED );
	GL_SelectTexture( 0 );
	qglDisable( GL_TEXTURE_2D );
	qglEnable( GL_TEXTURE_RECTANGLE_ARB );
	qglEnable( GL_VERTEX_PROGRAM_ARB );
	qglBindProgramARB( GL_VERTEX_PROGRAM_ARB, tr.gammaVertexShader );
	qglEnable( GL_FRAGMENT_PROGRAM_ARB );
}

static void R_EndPasses( void ) {
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );
	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_TEXTURE_RECTANGLE_ARB );
	qglEnable( GL_TEXTURE_2D );
	qglBindFramebuffer( GL_FRAMEBUFFER, pfx.samples ? pfx.msaaFbo : pfx.scene.fbo );
}

/*
==================
R_BloomChain

Blurs the parts of the view (in source, the scene's texture or the motion
blur's blend) brighter than the threshold into blur[0]: threshold and halve,
halve down the chain, then add each level to the one above on the way back
up. Returns the size used in blur[0].

The chain starts from half the view's size in window pixels, so with
r_renderScale the bloom keeps its size on the screen. Above scale 1 the view
is first brought to the window's size in the post target (free until the
tone mapping), and the chain is the one of scale 1; below, the first level
covers each texel's footprint in the smaller view.
==================
*/
static void R_BloomChain( GLuint source, int x, int y, int w, int h, float threshold, int *bloomW, int *bloomH ) {
	const int	shownW = R_RenderScaleShownSide( w, pfx.width, pfx.shownWidth );
	const int	shownH = R_RenderScaleShownSide( h, pfx.height, pfx.shownHeight );
	int			levelW[BLOOM_LEVELS], levelH[BLOOM_LEVELS];
	float		offset = 1.0f;	// one source texel apart, so the bilinear taps cover 4x4 texels

	qglBindProgramARB( GL_FRAGMENT_PROGRAM_ARB, pfx.tapProgram );
	if ( shownW < w ) {
		R_SetTarget( pfx.post.fbo, 0, 0, shownW, shownH );
		R_TapPass( source, x, y, x + w, y + h, R_RenderScaleBoxOffset( (float)w / shownW ), 0.0f, 1.0f );
		source = pfx.post.texture;
		x = y = 0;
		w = shownW;
		h = shownH;
	}
	for ( int i = 0; i < BLOOM_LEVELS; i++ ) {
		levelW[i] = MAX( 1, ( i ? levelW[i - 1] : shownW ) / 2 );
		levelH[i] = MAX( 1, ( i ? levelH[i - 1] : shownH ) / 2 );

		R_SetTarget( pfx.blur[i].fbo, 0, 0, levelW[i], levelH[i] );
		if ( i == 0 ) {
			if ( shownW > w ) {
				offset = R_RenderScaleBoxOffset( (float)w / levelW[0] );
			}
			R_TapPass( source, x, y, x + w, y + h, offset, threshold, 1.0f );
		} else {
			R_TapPass( pfx.blur[i - 1].texture, 0, 0, levelW[i - 1], levelH[i - 1], 1.0f, 0.0f, 1.0f );
		}
	}

	qglEnable( GL_BLEND );
	qglBlendFunc( GL_ONE, GL_ONE );
	for ( int i = BLOOM_LEVELS - 1; i > 0; i-- ) {
		R_SetTarget( pfx.blur[i - 1].fbo, 0, 0, levelW[i - 1], levelH[i - 1] );
		R_TapPass( pfx.blur[i].texture, 0, 0, levelW[i], levelH[i], 0.5f, 0.0f, 1.0f );
	}
	qglDisable( GL_BLEND );

	*bloomW = levelW[0];
	*bloomH = levelH[0];
}

// adds blur[0] to the view, leaving the destination alpha alone
static void R_AddBloom( int x, int y, int w, int h, int bloomW, int bloomH ) {
	R_SetTarget( pfx.samples ? pfx.msaaFbo : pfx.scene.fbo, x, y, w, h );
	qglBindProgramARB( GL_FRAGMENT_PROGRAM_ARB, pfx.tapProgram );
	qglEnable( GL_BLEND );
	qglBlendFunc( GL_ONE, GL_ONE );
	qglColorMask( GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE );
	R_TapPass( pfx.blur[0].texture, 0, 0, bloomW, bloomH, 0.5f, 0.0f,
		Com_Clamp( 0.0f, 4.0f, r_bloomIntensity->value ) / BLOOM_LEVELS );
	qglColorMask( GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE );
	qglDisable( GL_BLEND );
}

// LUT input that comes out white: identityLight raised to the gamma (see
// R_SetColorMappings), the base of the bloom threshold and the HDR roll-off
static float R_PostFXWhite( void ) {
	return powf( tr.identityLight, Com_Clamp( 0.5f, 3.0f, r_gamma->value ) );
}

/*
==================
RE_SetFrameClock

r_motionBlur: what refdef times don't tell about the next frame, see
refexport_t
==================
*/
void RE_SetFrameClock( float gameFraction, float frameMsec ) {
	motionFront.fraction = gameFraction;
	motionFront.clock += frameMsec;
}

/*
==================
R_PostFXMotionBlend

r_motionBlur, from RE_RenderScene: the weight of the view about to be drawn
in the blend of the previous ones (R_MotionBlurWeight, from the game time
since the last one), or -1 to draw it as it is. Only the first world view
of a frame is blended, the cgame's main view: another one (a mod's picture
in picture) is drawn sharp rather than mixed with what lies under it.

While cl_aviMotionBlur blends engine frames into each video frame, the
video's own blur replaces this one: its frames already average the whole
interval between two video frames, like a real shutter, and the trail of
this blend on top would make the video blurrier than either setting asks.
Videos without it get this blur as it is seen, the same trail at any frame
rate since the weight follows the game time, which videos step evenly.
==================
*/
float R_PostFXMotionBlend( const trRefdef_t *refdef ) {
	if ( r_motionBlur->modified ) {
		r_motionBlur->modified = qfalse;
		if ( r_motionBlur->integer && !pfx.active ) {
			ri.Printf( PRINT_WARNING, r_fbo->integer ? "r_motionBlur: offscreen rendering (r_fbo) didn't start\n"
				: "r_motionBlur: needs r_fbo 1\n" );
		}
	}
	// off, a frame that cl_aviMotionBlur blends, or one that isn't drawn
	// (minimized window): the next blend starts over
	if ( !r_motionBlur->integer || !pfx.active || tr.blendSubframes > 1 || tr.skipBackend ) {
		R_MotionBlurReset( &motionFront.history );
		return -1.0f;
	}
	if ( ( refdef->rdflags & RDF_NOWORLDMODEL ) || motionFront.frame == tr.frameCount ) {
		return -1.0f;
	}
	motionFront.frame = tr.frameCount;

	motionBlurView_t view;
	view.time = refdef->time;
	view.fraction = motionFront.fraction;
	view.clock = motionFront.clock;
	VectorCopy( refdef->vieworg, view.origin );
	VectorCopy( refdef->viewaxis[0], view.forward );
	view.x = refdef->x;
	view.y = refdef->y;
	view.width = refdef->width;
	view.height = refdef->height;
	return R_MotionBlurWeight( &motionFront.history, &view, r_motionBlurTime->value );
}

/*
==================
R_MotionBlurPass

r_motionBlur, at the end of the main 3D view: the view, resolved in the scene
texture, goes into the blend of the previous ones with its weight. The blend
has a target of its own, 16-bit float (16-bit integer without float
textures): in 8 bits a small weight would round to no change, and old images
would never fade out. Returns the texture holding the blended view, which the
next passes read instead of the scene's, or the scene's without a blend.
==================
*/
static GLuint R_MotionBlurPass( int x, int y, int w, int h, float weight ) {
	if ( pfx.motion.fbo && ( pfx.motion.width != pfx.width || pfx.motion.height != pfx.height ) ) {
		R_DestroyMotionTarget();
	}
	if ( !pfx.motion.fbo ) {
		if ( pfx.motionFailed || !pfx.motionProgram ) {
			return pfx.scene.texture;
		}
		if ( !( pfx.floatTextures && R_CreateTarget( &pfx.motion, pfx.width, pfx.height, GL_RGBA16F, 0 ) ) ) {
			R_DestroyMotionTarget();
			R_ClearGLErrors();
			if ( !R_CreateTarget( &pfx.motion, pfx.width, pfx.height, GL_RGBA16, 0 ) ) {
				// once: the GL errors of a failed attempt each frame would
				// end the game under r_ignoreGLErrors 0
				ri.Printf( PRINT_WARNING, "r_motionBlur: couldn't create the blend target\n" );
				R_DestroyMotionTarget();
				R_ClearGLErrors();
				pfx.motionFailed = qtrue;
				return pfx.scene.texture;
			}
		}
		pfx.motionFresh = qtrue;
	}
	if ( pfx.motionFresh ) {
		weight = 1.0f;
		pfx.motionFresh = qfalse;
	}

	R_SetTarget( pfx.motion.fbo, x, y, w, h );
	qglBindTexture( GL_TEXTURE_RECTANGLE_ARB, pfx.scene.texture );
	pfx.motionRepeat = backEnd.refdef.time == pfx.motionTime ? pfx.motionRepeat + 1 : 0;
	pfx.motionTime = backEnd.refdef.time;
	if ( weight < 1.0f ) {
		// the rounding step of a half float is 1/2048 to 1/1024 of its value,
		// and the blend scales the dither by the weight. Patterns follow the
		// game time, so they are the same each time a video is recorded.
		const float	dither = MIN( 4.0f, 1.0f / ( 1024.0f * MAX( weight, 1e-6f ) ) );
		const int	pattern = ( pfx.motionTime + 13 * pfx.motionRepeat ) & 63;

		qglBindProgramARB( GL_FRAGMENT_PROGRAM_ARB, pfx.motionProgram );
		qglProgramEnvParameter4fARB( GL_FRAGMENT_PROGRAM_ARB, 0, weight, dither, 5.588238f * pattern, 0.0f );
		qglEnable( GL_BLEND );
		qglBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );
		R_DrawQuad( x, y, x + w, y + h );
		qglDisable( GL_BLEND );
	} else {
		qglBindProgramARB( GL_FRAGMENT_PROGRAM_ARB, pfx.copyProgram );
		R_DrawQuad( x, y, x + w, y + h );
	}
	return pfx.motion.texture;
}

/*
==================
R_PostFXEndView

End of the main 3D view (RB_DrawSurfs), before the HUD is drawn over it:
motion blur, bloom, the HDR tone mapping and the color grade. Except for a
plain bloom, the view is composited into the post target (it can't be read
and written in place) and copied back through the grade. motionBlend is the
view's weight in the motion blur (R_PostFXMotionBlend), -1 without it.
==================
*/
void R_PostFXEndView( int x, int y, int w, int h, float motionBlend ) {
	// r_bloom 2 blooms the whole frame at present time instead (debugging)
	const qboolean bloom = (qboolean)( pfx.bloom && r_bloom->integer != 2 );
	const qboolean grade = (qboolean)( tr.gradeInView && tr.gradeLUTImage );
	const qboolean motion = (qboolean)( motionBlend >= 0.0f );
	const float white = R_PostFXWhite();
	const GLuint target = pfx.samples ? pfx.msaaFbo : pfx.scene.fbo;
	int bloomW = 0, bloomH = 0;

	if ( !pfx.drawing || ( !bloom && !pfx.hdr && !grade && !motion ) || w <= 0 || h <= 0 ) {
		return;
	}

	R_ResolveScene( x, y, w, h );
	R_BeginPasses();
	// the passes below read the blended view, so its trails bloom and roll
	// off like the rest. It goes back into the scene without its alpha: the
	// scene keeps its own, for blends of the HUD with the destination alpha
	const GLuint source = motion ? R_MotionBlurPass( x, y, w, h, motionBlend ) : pfx.scene.texture;
	const qboolean blended = (qboolean)( source != pfx.scene.texture );
	if ( bloom ) {
		R_BloomChain( source, x, y, w, h, Com_Clamp( 0.0f, 1.0f, r_bloomThreshold->value ) * white, &bloomW, &bloomH );
	}

	if ( !pfx.hdr && !grade ) {
		if ( blended ) {
			R_SetTarget( target, x, y, w, h );
			qglBindProgramARB( GL_FRAGMENT_PROGRAM_ARB, pfx.copyProgram );
			qglBindTexture( GL_TEXTURE_RECTANGLE_ARB, source );
			qglColorMask( GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE );
			R_DrawQuad( x, y, x + w, y + h );
			qglColorMask( GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE );
		}
		if ( bloom ) {
			R_AddBloom( x, y, w, h, bloomW, bloomH );
		}
		R_EndPasses();
		return;
	}

	// scene (times the exposure in HDR) plus bloom, highlights rolled off
	// in HDR; without HDR the knee is out of reach
	R_SetTarget( pfx.post.fbo, x, y, w, h );
	qglBindProgramARB( GL_FRAGMENT_PROGRAM_ARB, pfx.toneMapProgram );
	if ( pfx.hdr ) {
		const float knee = white * 0.8f;
		const float range = white - knee;

		qglProgramEnvParameter4fARB( GL_FRAGMENT_PROGRAM_ARB, 0, knee, range, 1.4426950f / range,
			Com_Clamp( 0.25f, 4.0f, r_exposure->value ) );
	} else {
		qglProgramEnvParameter4fARB( GL_FRAGMENT_PROGRAM_ARB, 0, 1.0e6f, 1.0f, 1.0f, 1.0f );
	}
	qglProgramEnvParameter4fARB( GL_FRAGMENT_PROGRAM_ARB, 1,
		bloom ? Com_Clamp( 0.0f, 4.0f, r_bloomIntensity->value ) / BLOOM_LEVELS : 0.0f, 0.0f, 0.0f, 0.0f );
	qglProgramEnvParameter4fARB( GL_FRAGMENT_PROGRAM_ARB, 2, x, y, bloom ? bloomW / (float)w : 0.0f, bloom ? bloomH / (float)h : 0.0f );
	qglProgramEnvParameter4fARB( GL_FRAGMENT_PROGRAM_ARB, 3, 0.5f, 0.5f, MAX( 0.5f, bloomW - 0.5f ), MAX( 0.5f, bloomH - 0.5f ) );
	GL_SelectTexture( 1 );
	qglEnable( GL_TEXTURE_RECTANGLE_ARB );
	qglBindTexture( GL_TEXTURE_RECTANGLE_ARB, bloom ? pfx.blur[0].texture : source );
	GL_SelectTexture( 0 );
	qglBindTexture( GL_TEXTURE_RECTANGLE_ARB, source );
	R_DrawQuad( x, y, x + w, y + h );
	GL_SelectTexture( 1 );
	qglDisable( GL_TEXTURE_RECTANGLE_ARB );

	// back into the scene, through the grade (r_colorGradeSplit: right half)
	const int split = grade && tr.gradeSplit ? w / 2 : 0;

	qglBindTexture( GL_TEXTURE_3D, grade ? tr.gradeLUTImage : 0 );
	GL_SelectTexture( 0 );
	qglBindTexture( GL_TEXTURE_RECTANGLE_ARB, pfx.post.texture );
	if ( blended ) {
		qglColorMask( GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE );
	}
	if ( split ) {
		R_SetTarget( target, x, y, split, h );
		qglBindProgramARB( GL_FRAGMENT_PROGRAM_ARB, pfx.copyProgram );
		R_DrawQuad( x, y, x + split, y + h );
	}
	R_SetTarget( target, x + split, y, w - split, h );
	qglBindProgramARB( GL_FRAGMENT_PROGRAM_ARB, grade ? pfx.gradeProgram : pfx.copyProgram );
	R_DrawQuad( x + split, y, x + w, y + h );
	if ( blended ) {
		qglColorMask( GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE );
	}
	if ( split ) {
		// the divider, across this view only: the HUD and menus aren't graded
		R_SetTarget( target, x + split - 1, y, 2, h );
		qglClearColor( 1.0f, 1.0f, 1.0f, 1.0f );
		qglClear( GL_COLOR_BUFFER_BIT );
	}
	R_EndPasses();
}

// where the gamma pass finishes the frame, and screenshots and videos read
// it: the window, or with r_renderScale the final target
static void R_BindPresentTarget( void ) {
	const GLenum buffer = pfx.scaled ? GL_COLOR_ATTACHMENT0 : GL_BACK;

	qglBindFramebuffer( GL_FRAMEBUFFER, pfx.scaled ? pfx.final.fbo : 0 );
	qglDrawBuffer( buffer );
	qglReadBuffer( buffer );
}

/*
==================
R_PostFXPresent

End of frame (gamma pass), instead of copying the back buffer: resolves the
scene, goes back to the window (or the final target) and binds the scene
texture on unit 0. Returns the fragment program drawing it through the gamma
LUT, or 0 when the frame wasn't drawn offscreen.
==================
*/
GLuint R_PostFXPresent( void ) {
	if ( !pfx.drawing ) {
		return 0;
	}

	R_ResolveScene( 0, 0, pfx.width, pfx.height );
	if ( pfx.bloom && r_bloom->integer == 2 ) {
		int bloomW, bloomH;

		R_BeginPasses();
		R_BloomChain( pfx.scene.texture, 0, 0, pfx.width, pfx.height, 0.0f, &bloomW, &bloomH );
		R_AddBloom( 0, 0, pfx.width, pfx.height, bloomW, bloomH );
		R_EndPasses();
		R_ResolveScene( 0, 0, pfx.width, pfx.height );
	}
	pfx.drawing = qfalse;

	R_BindPresentTarget();
	pfx.showPending = pfx.scaled;
	qglViewport( 0, 0, glConfig.vidWidth, glConfig.vidHeight );
	qglScissor( 0, 0, glConfig.vidWidth, glConfig.vidHeight );

	GL_SelectTexture( 0 );
	qglBindTexture( GL_TEXTURE_RECTANGLE_ARB, pfx.scene.texture );
	return tr.gammaPixelShader;
}

/*
==================
R_PostFXShowFrame

r_renderScale, just before the swap: draws the finished frame, which the
gamma pass left in the final target, over the window. Shrinking, the four
taps of each window pixel average the render pixels under it (each 2x2 block
at scale 2), where one bilinear tap would skip some of them between 1 and 2;
enlarging, they are one bilinear tap. A quad rather than a blit, which
couldn't filter that way, and scaled blits into a multisampled window are an
error.
==================
*/
void R_PostFXShowFrame( void ) {
	if ( !pfx.showPending ) {
		return;
	}
	pfx.showPending = qfalse;

	const float ratio = (float)pfx.final.width / pfx.windowWidth;

	R_GPUTimerBegin( GPU_POST );
	R_BeginPasses();
	R_SetTarget( 0, 0, 0, pfx.windowWidth, pfx.windowHeight );
	qglDrawBuffer( GL_BACK );
	qglReadBuffer( GL_BACK );
	qglBindProgramARB( GL_FRAGMENT_PROGRAM_ARB, pfx.tapProgram );
	R_TapPass( pfx.final.texture, 0.0f, 0.0f, (float)pfx.final.width, (float)pfx.final.height,
		ratio > 1.0f ? R_RenderScaleBoxOffset( ratio ) : 0.0f, 0.0f, 1.0f );
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );
	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_TEXTURE_RECTANGLE_ARB );
	qglEnable( GL_TEXTURE_2D );
	// the next frame may start with a clear, which the scissor limits
	qglViewport( 0, 0, glConfig.vidWidth, glConfig.vidHeight );
	qglScissor( 0, 0, glConfig.vidWidth, glConfig.vidHeight );
	R_GPUTimerEnd( GPU_POST );
}

// r_renderScale: the size of the window the frames are shown in. Returns
// qfalse, leaving the size alone, when they are drawn at the window's size.
qboolean R_PostFXWindowSize( int *width, int *height ) {
	if ( !pfx.scaled ) {
		return qfalse;
	}
	*width = pfx.windowWidth;
	*height = pfx.windowHeight;
	return qtrue;
}

/*
==================
R_PostFXBindCapture

Screenshots and videos (RB_ReadPixels) read the frame where the gamma pass
finished it: the window, or with r_renderScale the final target. With shown
(r_screenshotWindowSize) they read the window instead, once the frame is
shown in it, which the swap then doesn't do again.
==================
*/
void R_PostFXBindCapture( qboolean shown ) {
	if ( !pfx.scaled ) {
		return;
	}
	if ( shown ) {
		R_PostFXShowFrame();
		qglBindFramebuffer( GL_FRAMEBUFFER, 0 );
		qglReadBuffer( GL_BACK );
	} else {
		R_BindPresentTarget();
	}
}

// r_renderScale as applied: pixels of the frame per pixel of the window's
// drawable, 1 when off. Things sized in pixels keep their size on the screen
// with it (re.GetRenderScale for the client).
float R_PostFXRenderScale( void ) {
	return pfx.scaled && pfx.windowHeight > 0 ? (float)pfx.height / pfx.windowHeight : 1.0f;
}

// gfxinfo
void R_PostFXRenderScaleInfo( void ) {
	if ( pfx.scaled ) {
		ri.Printf( PRINT_ALL, "render scale: %.2f, shown at %d x %d\n", R_PostFXRenderScale(),
			pfx.windowWidth, pfx.windowHeight );
	} else if ( r_renderScale && R_RenderScaleValue( r_renderScale->value ) != 1.0f ) {
		ri.Printf( PRINT_ALL, "render scale: off\n" );
	}
}

/*
==================
R_PostFXBlendFrame

Video motion blur (cl_aviMotionBlur), at the end of the gamma pass: the
finished frame in the back buffer (or the final target) is added with weight
1 / subframes to a float target, cleared on the first frame of each blend;
the last frame puts the average back, where the video capture reads it.
==================
*/
qboolean R_PostFXCanBlendFrames( void ) {
	return (qboolean)( pfx.active && !pfx.blendFailed );
}

void R_PostFXBlendFrame( int subframe, int subframes ) {
	const int w = glConfig.vidWidth, h = glConfig.vidHeight;

	if ( !pfx.active || pfx.blendFailed || subframes < 2 ) {
		return;
	}
	if ( pfx.blend.fbo && ( pfx.blend.width != w || pfx.blend.height != h ) ) {
		R_DestroyBlendTargets();
	}
	if ( !pfx.blend.fbo ) {
		// at least 16 bits: in 8 each frame's share would be rounded, and at
		// 32 frames dark colors would come out black
		if ( !( pfx.floatTextures && R_CreateTarget( &pfx.blend, w, h, GL_RGBA16F, 0 ) ) ) {
			R_DestroyBlendTargets();
			if ( !R_CreateTarget( &pfx.blend, w, h, GL_RGBA16, 0 ) ) {
				// no 8 bit fallback (see above), and no new attempt on
				// every frame: the frames go out unblended, one in
				// subframes, and the next recording starts without blur
				ri.Printf( PRINT_WARNING, "cl_aviMotionBlur: can't render to a 16 bit target, "
					"recording without motion blur\n" );
				R_DestroyBlendTargets();
				R_ClearGLErrors();
				pfx.blendFailed = qtrue;
				R_BindPresentTarget();
				return;
			}
		}
		pfx.blendCopy = R_AllocTextureName();
		qglBindTexture( GL_TEXTURE_RECTANGLE_ARB, pfx.blendCopy );
		qglTexImage2D( GL_TEXTURE_RECTANGLE_ARB, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL );
		qglTexParameteri( GL_TEXTURE_RECTANGLE_ARB, GL_TEXTURE_MIN_FILTER, GL_NEAREST );
		qglTexParameteri( GL_TEXTURE_RECTANGLE_ARB, GL_TEXTURE_MAG_FILTER, GL_NEAREST );
		R_BindPresentTarget();
	}

	// the finished frame, from the window's back buffer or the final target
	GL_SelectTexture( 0 );
	qglBindTexture( GL_TEXTURE_RECTANGLE_ARB, pfx.blendCopy );
	qglCopyTexSubImage2D( GL_TEXTURE_RECTANGLE_ARB, 0, 0, 0, 0, 0, w, h );

	R_BeginPasses();
	R_SetTarget( pfx.blend.fbo, 0, 0, w, h );
	if ( subframe <= 0 ) {
		qglClearColor( 0.0f, 0.0f, 0.0f, 0.0f );
		qglClear( GL_COLOR_BUFFER_BIT );
	}
	qglBindProgramARB( GL_FRAGMENT_PROGRAM_ARB, pfx.tapProgram );
	qglEnable( GL_BLEND );
	qglBlendFunc( GL_ONE, GL_ONE );
	R_TapPass( pfx.blendCopy, 0, 0, w, h, 0.0f, 0.0f, 1.0f / subframes );
	qglDisable( GL_BLEND );

	// back to the window or the final target, with the average on the last frame
	R_BindPresentTarget();
	qglViewport( 0, 0, w, h );
	qglScissor( 0, 0, w, h );
	if ( subframe >= subframes - 1 ) {
		qglBindProgramARB( GL_FRAGMENT_PROGRAM_ARB, pfx.copyProgram );
		qglBindTexture( GL_TEXTURE_RECTANGLE_ARB, pfx.blend.texture );
		R_DrawQuad( 0, 0, w, h );
	}
	qglDisable( GL_FRAGMENT_PROGRAM_ARB );
	qglDisable( GL_VERTEX_PROGRAM_ARB );
	qglDisable( GL_TEXTURE_RECTANGLE_ARB );
	qglEnable( GL_TEXTURE_2D );
}
