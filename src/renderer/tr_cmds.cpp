#include "tr_local.h"

volatile renderCommandList_t	*renderCommandList;

volatile qboolean	renderThreadActive;


/*
=====================
R_PerformanceCounters
=====================
*/
void R_PerformanceCounters( void ) {
	if ( !r_speeds->integer ) {
		// clear the counters even if we aren't printing
		Com_Memset( &tr.pc, 0, sizeof( tr.pc ) );
		Com_Memset( &backEnd.pc, 0, sizeof( backEnd.pc ) );
		return;
	}

	if (r_speeds->integer == 1) {
		const float texSize = R_SumOfUsedImages( qfalse )/(8*1048576.0f)*(r_texturebits->integer?r_texturebits->integer:glConfig.colorBits);
		ri.Printf (PRINT_ALL, "%i/%i shdrs/srfs %i leafs %i vrts %i/%i tris %.2fMB tex %.2f dc\n",
			backEnd.pc.c_shaders, backEnd.pc.c_surfaces, tr.pc.c_leafs, backEnd.pc.c_vertexes,
			backEnd.pc.c_indexes/3, backEnd.pc.c_totalIndexes/3,
			texSize, backEnd.pc.c_overDraw / (float)(glConfig.vidWidth * glConfig.vidHeight) );
	} else if (r_speeds->integer == 2) {
		ri.Printf (PRINT_ALL, "(patch) %i sin %i sclip  %i sout %i bin %i bclip %i bout\n",
			tr.pc.c_sphere_cull_patch_in, tr.pc.c_sphere_cull_patch_clip, tr.pc.c_sphere_cull_patch_out,
			tr.pc.c_box_cull_patch_in, tr.pc.c_box_cull_patch_clip, tr.pc.c_box_cull_patch_out );
		ri.Printf (PRINT_ALL, "(md3) %i sin %i sclip  %i sout %i bin %i bclip %i bout\n",
			tr.pc.c_sphere_cull_md3_in, tr.pc.c_sphere_cull_md3_clip, tr.pc.c_sphere_cull_md3_out,
			tr.pc.c_box_cull_md3_in, tr.pc.c_box_cull_md3_clip, tr.pc.c_box_cull_md3_out );
	} else if (r_speeds->integer == 3) {
		ri.Printf (PRINT_ALL, "viewcluster: %i\n", tr.viewCluster );
	} else if (r_speeds->integer == 4) {
		if ( backEnd.pc.c_dlightVertexes ) {
			ri.Printf (PRINT_ALL, "dlight srf:%i  culled:%i  verts:%i  tris:%i\n",
				tr.pc.c_dlightSurfaces, tr.pc.c_dlightSurfacesCulled,
				backEnd.pc.c_dlightVertexes, backEnd.pc.c_dlightIndexes / 3 );
		}
	}
	else if (r_speeds->integer == 5 )
	{
		ri.Printf( PRINT_ALL, "zFar: %.0f\n", tr.viewParms.zFar );
	}
	else if (r_speeds->integer == 6 )
	{
		ri.Printf( PRINT_ALL, "flare adds:%i tests:%i renders:%i\n",
			backEnd.pc.c_flareAdds, backEnd.pc.c_flareTests, backEnd.pc.c_flareRenders );
	}
	else if (r_speeds->integer == 8) {
		// driver work per frame, deterministic for a given timedemo
		ri.Printf (PRINT_ALL, "%i draws %i binds %i state changes %i shaders %i surfaces %i verts %i tris\n",
			backEnd.pc.c_drawCalls, backEnd.pc.c_binds, backEnd.pc.c_stateChanges, backEnd.pc.c_shaders,
			backEnd.pc.c_surfaces, backEnd.pc.c_vertexes, backEnd.pc.c_indexes / 3 );
	}
	else if (r_speeds->integer == 7) {
		const float texSize = R_SumOfUsedImages(qtrue) / (1048576.0f);
		const float backBuff= glConfig.vidWidth * glConfig.vidHeight * glConfig.colorBits / (8.0f * 1024*1024);
		const float depthBuff= glConfig.vidWidth * glConfig.vidHeight * glConfig.depthBits / (8.0f * 1024*1024);
		const float stencilBuff= glConfig.vidWidth * glConfig.vidHeight * glConfig.stencilBits / (8.0f * 1024*1024);
		ri.Printf (PRINT_ALL, "Tex MB %.2f + buffers %.2f MB = Total %.2fMB\n",
			texSize, backBuff*2+depthBuff+stencilBuff, texSize+backBuff*2+depthBuff+stencilBuff);
	}

	Com_Memset( &tr.pc, 0, sizeof( tr.pc ) );
	Com_Memset( &backEnd.pc, 0, sizeof( backEnd.pc ) );
}

/*
====================
R_IssueRenderCommands
====================
*/
int	c_blockedOnRender;
int	c_blockedOnMain;

void R_IssueRenderCommands( qboolean runPerformanceCounters ) {
	renderCommandList_t	*cmdList;

	cmdList = &backEndData->commands;
	assert(cmdList);
	// add an end-of-list command
	*(int *)(cmdList->cmds + cmdList->used) = RC_END_OF_LIST;

	// clear it out, in case this is a sync and not a buffer flip
	cmdList->used = 0;

	// at this point, the back end thread is idle, so it is ok
	// to look at it's performance counters
	if (runPerformanceCounters) {
		R_PerformanceCounters();
	}

	// actually start the commands going
	if (!tr.skipBackend) {
		// let it start on the new batch
		RB_ExecuteRenderCommands(cmdList->cmds);
	}

	// captures whose command didn't run won't be read
	R_CaptureIssued();
}


/*
====================
R_SyncRenderThread

Issue any pending commands and wait for them to complete.
====================
*/
void R_SyncRenderThread( void ) {
	if (!tr.registered) {
		return;
	}

	R_IssueRenderCommands(qfalse);
}

/*
============
R_GetCommandBufferReserved

make sure there is enough command space, waiting on the
render thread if needed.
============
*/
void *R_GetCommandBufferReserved( unsigned int bytes, int reservedBytes ) {
	renderCommandList_t	*cmdList;

	cmdList = &backEndData->commands;
	bytes = PAD( bytes, sizeof( void * ) );

	// always leave room for the end of list command
	if ( cmdList->used + bytes + sizeof( int ) + reservedBytes > MAX_RENDER_COMMANDS ) {
		if ( bytes > MAX_RENDER_COMMANDS - sizeof( int ) ) {
			ri.Error( ERR_FATAL, "R_GetCommandBuffer: bad size %i", bytes );
		}
		// if we run out of room, just start dropping commands
		return NULL;
	}

	cmdList->used += bytes;

	return cmdList->cmds + cmdList->used - bytes;
}

/*
============
R_GetCommandBuffer

returns NULL if there is not enough space for important commands
============
*/
void *R_GetCommandBuffer( unsigned int bytes ) {
	return R_GetCommandBufferReserved( bytes, PAD( sizeof ( swapBuffersCommand_t ), sizeof( void * ) ) );
}


/*
=============
R_AddDrawSurfCmd

=============
*/
void	R_AddDrawSurfCmd( drawSurf_t *drawSurfs, int numDrawSurfs ) {
	drawSurfsCommand_t	*cmd;

	cmd = (drawSurfsCommand_t *)R_GetCommandBuffer( sizeof( *cmd ) );
	if ( !cmd ) {
		return;
	}
	cmd->commandId = RC_DRAW_SURFS;

	cmd->drawSurfs = drawSurfs;
	cmd->numDrawSurfs = numDrawSurfs;

	cmd->refdef = tr.refdef;
	cmd->viewParms = tr.viewParms;
}


/*
=============
RE_SetColor

Passing NULL will set the color to white
=============
*/
void	RE_SetColor( const vec4_t rgba ) {
	setColorCommand_t	*cmd;

	cmd = (setColorCommand_t *)R_GetCommandBuffer( sizeof( *cmd ) );
	if ( !cmd ) {
		return;
	}
	cmd->commandId = RC_SET_COLOR;
	if ( !rgba ) {
		static const float colorWhite[4] = { 1, 1, 1, 1 };

		rgba = colorWhite;
	}

	cmd->color[0] = rgba[0];
	cmd->color[1] = rgba[1];
	cmd->color[2] = rgba[2];
	cmd->color[3] = rgba[3];
}


/*
=============
RE_StretchPic

x, y, w and h are in virtual screen coordinates
xadjust is 640 / virtual screen width
yadjust is 480 / virtual screen height
=============
*/
void RE_StretchPic ( float x, float y, float w, float h, float s1, float t1,
	float s2, float t2, qhandle_t hShader, float xadjust, float yadjust )
{
	stretchPicCommand_t	*cmd;

	cmd = (stretchPicCommand_t *)R_GetCommandBuffer( sizeof( *cmd ) );
	if ( !cmd ) {
		return;
	}
	cmd->commandId = RC_STRETCH_PIC;
	cmd->shader = R_GetShaderByHandle( hShader );
	cmd->x = x * xadjust;
	cmd->y = y * yadjust;
	cmd->w = w * xadjust;
	cmd->h = h * yadjust;
	cmd->s1 = s1;
	cmd->t1 = t1;
	cmd->s2 = s2;
	cmd->t2 = t2;
}

/*
=============
RE_RotatePic

x, y, w and h are in virtual screen coordinates
xadjust is 640 / virtual screen width
yadjust is 480 / virtual screen height
=============
*/
void RE_RotatePic ( float x, float y, float w, float h, float s1, float t1,
	float s2, float t2,float a, qhandle_t hShader, float xadjust, float yadjust ) {
	transformPicCommand_t	*cmd;
	float s, c;

	cmd = (transformPicCommand_t *) R_GetCommandBuffer( sizeof( *cmd ) );
	if ( !cmd ) {
		return;
	}

	a = DEG2RAD( a );
	s = sinf( a );
	c = cosf( a );

	cmd->commandId = RC_TRANSFORM_PIC;
	cmd->shader = R_GetShaderByHandle( hShader );
	cmd->m[0][0] = xadjust * w * c;
	cmd->m[0][1] = xadjust * h * -s;
	cmd->m[1][0] = yadjust * w * s;
	cmd->m[1][1] = yadjust * h * c;
	// rotate around top-right corner
	cmd->x = xadjust * x - cmd->m[0][0] + xadjust * w;
	cmd->y = yadjust * y - cmd->m[1][0];
	cmd->s1 = s1;
	cmd->t1 = t1;
	cmd->s2 = s2;
	cmd->t2 = t2;
}

/*
=============
RE_RotatePic2

x, y, w and h are in virtual screen coordinates
xadjust is 640 / virtual screen width
yadjust is 480 / virtual screen height
=============
*/
void RE_RotatePic2 ( float x, float y, float w, float h, float s1, float t1,
	float s2, float t2,float a, qhandle_t hShader, float xadjust, float yadjust ) {
	transformPicCommand_t	*cmd;
	float s, c;

	cmd = (transformPicCommand_t *) R_GetCommandBuffer( sizeof( *cmd ) );
	if ( !cmd ) {
		return;
	}

	a = DEG2RAD( a );
	s = sinf( a );
	c = cosf( a );

	cmd->commandId = RC_TRANSFORM_PIC;
	cmd->shader = R_GetShaderByHandle( hShader );
	cmd->m[0][0] = xadjust * w * c;
	cmd->m[0][1] = xadjust * h * -s;
	cmd->m[1][0] = yadjust * w * s;
	cmd->m[1][1] = yadjust * h * c;
	cmd->x = xadjust * x - 0.5f * (cmd->m[0][0] + cmd->m[0][1]);
	cmd->y = yadjust * y - 0.5f * (cmd->m[1][0] + cmd->m[1][1]);
	cmd->s1 = s1;
	cmd->t1 = t1;
	cmd->s2 = s2;
	cmd->t2 = t2;
}

/*
====================
RE_BeginFrame

If running in stereo, RE_BeginFrame will be called twice
for each RE_EndFrame
====================
*/
void RE_BeginFrame( stereoFrame_t stereoFrame, qboolean skipBackend ) {
	// the second eye draws the same frame: its surfaces must stay
	if ( stereoFrame != STEREO_RIGHT ) {
		R_ResetRenderableSurfaces();
	}

	drawBufferCommand_t	*cmd;

	if ( !tr.registered ) {
		return;
	}
	glState.finishCalled = qfalse;

	tr.frameCount++;
	tr.frameSceneNum = 0;

	tr.skipBackend = (qboolean)(r_skipBackEnd->integer || skipBackend);

	//
	// do overdraw measurement
	//
	if ( r_measureOverdraw->integer )
	{
		if ( glConfig.stencilBits < 4 )
		{
			ri.Printf( PRINT_ALL, "Warning: not enough stencil bits to measure overdraw: %d\n", glConfig.stencilBits );
			ri.Cvar_Set( "r_measureOverdraw", "0" );
			r_measureOverdraw->modified = qfalse;
		}
		else if ( R_PostFXActive() )
		{
			// the scene's stencil is in the offscreen target
			ri.Printf( PRINT_ALL, "Warning: r_measureOverdraw doesn't work with r_fbo\n" );
			ri.Cvar_Set( "r_measureOverdraw", "0" );
			r_measureOverdraw->modified = qfalse;
		}
		else if ( r_shadows->integer == 2 )
		{
			ri.Printf( PRINT_ALL, "Warning: stencil shadows and overdraw measurement are mutually exclusive\n" );
			ri.Cvar_Set( "r_measureOverdraw", "0" );
			r_measureOverdraw->modified = qfalse;
		}
		else
		{
			R_SyncRenderThread();
			qglEnable( GL_STENCIL_TEST );
			qglStencilMask( ~0U );
			qglClearStencil( 0U );
			qglStencilFunc( GL_ALWAYS, 0U, ~0U );
			qglStencilOp( GL_KEEP, GL_INCR, GL_INCR );
		}
		r_measureOverdraw->modified = qfalse;
	}
	else
	{
		// this is only reached if it was on and is now off
		if ( r_measureOverdraw->modified ) {
			R_SyncRenderThread();
			qglDisable( GL_STENCIL_TEST );
		}
		r_measureOverdraw->modified = qfalse;
	}

	//
	// texturemode stuff
	//
	if ( r_textureMode->modified || r_ext_texture_filter_anisotropic->modified) {
		R_SyncRenderThread();
		GL_TextureMode( r_textureMode->string );
		r_textureMode->modified = qfalse;
		r_ext_texture_filter_anisotropic->modified = qfalse;
	}

	if ( r_dlightMode->modified || r_dlightShadows->modified ) {
		R_SyncRenderThread();
		R_UpdateLightPass();
	}

	if ( glConfig.textureLODBiasAvailable && r_textureLODBias->modified ) {
		qglTexEnvf(GL_TEXTURE_FILTER_CONTROL_EXT, GL_TEXTURE_LOD_BIAS_EXT, r_textureLODBias->value );
		r_textureLODBias->modified = qfalse;
	}

	//
	// gamma stuff
	//
	if ( r_gamma->modified || r_colorGrade->modified || r_saturation->modified ||
		r_contrast->modified || r_vibrance->modified || r_colorGradeSplit->modified ) {
		r_gamma->modified = qfalse;
		r_colorGrade->modified = qfalse;
		r_saturation->modified = qfalse;
		r_contrast->modified = qfalse;
		r_vibrance->modified = qfalse;
		r_colorGradeSplit->modified = qfalse;

		R_SyncRenderThread();
		R_SetColorMappings();
	}

	//
	// console font stuff
	//
	if ( r_consoleFont->modified ) {
		r_consoleFont->modified = qfalse;

		if ( r_consoleFont->integer == 1 )
			R_RemapShader("gfx/2d/charsgrid_med", "gfx/2d/code_new_roman", 0);
		else if ( r_consoleFont->integer == 2 )
			R_RemapShader("gfx/2d/charsgrid_med", "gfx/2d/mplus_1m_bold", 0);
		else
			R_RemapShader("gfx/2d/charsgrid_med", "gfx/2d/charsgrid_med", 0);
	}

	// check for errors
	if ( !r_ignoreGLErrors->integer ) {
		int	err;

		R_SyncRenderThread();
		if ( ( err = qglGetError() ) != GL_NO_ERROR ) {
			ri.Error( ERR_FATAL, "RE_BeginFrame() - glGetError() failed (0x%x)!", err );
		}
	}

	//
	// draw buffer stuff
	//
	cmd = (drawBufferCommand_t *)R_GetCommandBuffer( sizeof( *cmd ) );
	if ( !cmd ) {
		return;
	}
	cmd->commandId = RC_DRAW_BUFFER;

	if ( glConfig.stereoEnabled ) {
		if ( stereoFrame == STEREO_LEFT ) {
			cmd->buffer = (int)GL_BACK_LEFT;
		} else if ( stereoFrame == STEREO_RIGHT ) {
			cmd->buffer = (int)GL_BACK_RIGHT;
		} else {
			ri.Error( ERR_FATAL, "RE_BeginFrame: Stereo is enabled, but stereoFrame was %i", stereoFrame );
		}
	} else {
		if ( stereoFrame != STEREO_CENTER ) {
			ri.Error( ERR_FATAL, "RE_BeginFrame: Stereo is disabled, but stereoFrame was %i", stereoFrame );
		}
		if ( !Q_stricmp( r_drawBuffer->string, "GL_FRONT" ) ) {
			cmd->buffer = (int)GL_FRONT;
		} else {
			cmd->buffer = (int)GL_BACK;
		}
	}
}

/*
=============
RE_EndFrame

This must be called when drawing is done after RE_BeginFrame
=============
*/
void RE_EndFrame( void ) {
	if (r_gammamethod->integer == GAMMA_POSTPROCESSING) {
		RE_GammaCorrection();
	}
}

/*
=============
RE_SwapBuffers

Returns the time spent in the front end and in the back end, in microseconds
=============
*/
void RE_SwapBuffers( int *frontEndUsec, int *backEndUsec ) {
	swapBuffersCommand_t	*cmd;

	if ( !tr.registered ) {
		return;
	}

	if (tr.screenshotTGA) {
		tr.screenshotTGA = qfalse;
		RE_TakeScreenshotTGA(tr.screenshotTGAName, tr.screenshotTGASilent);
	}

	if (tr.screenshotPNG) {
		tr.screenshotPNG = qfalse;
		RE_TakeScreenshotPNG(tr.screenshotPNGName, tr.screenshotPNGSilent);
	}

	if (tr.screenshotJPEG) {
		tr.screenshotJPEG = qfalse;
		RE_TakeScreenshotJPEG(tr.screenshotJPEGName, tr.screenshotJPEGQuality, tr.screenshotJPEGSilent);
	}

	if (tr.levelshot) {
		tr.levelshot = qfalse;
		RE_TakeLevelshot(tr.levelshotName);
	}

	cmd = (swapBuffersCommand_t *)R_GetCommandBufferReserved( sizeof( *cmd ), 0 );
	if (!cmd) {
		return;
	}

	cmd->commandId = RC_SWAP_BUFFERS;
	R_IssueRenderCommands( qtrue );

	// screenshots of earlier frames whose pixels are there
	R_CaptureFrameEnd();

	R_InitNextFrame();

	if ( frontEndUsec ) {
		*frontEndUsec = tr.frontEndUsec;
	}
	tr.frontEndUsec = 0;
	if ( backEndUsec ) {
		*backEndUsec = backEnd.pc.usec;
	}
	backEnd.pc.usec = 0;
}

/*
=============
R_ReadFrame

Reads the finished frame into buffer: bottom-up rows of format (GL_BGR or
GL_RGB), each padded to padding bytes. With shown, the window as the frame is
shown in it instead (r_renderScale, see R_ScreenshotSize). Returns the data
size.
=============
*/
static int R_ReadFrame( byte *buffer, int bufSize, int padding, GLenum format, qboolean shown )
{
	readPixelsCommand_t	*cmd;
	int		width = glConfig.vidWidth, height = glConfig.vidHeight;
	int		size;

	if( !tr.registered ) {
		return 0;
	}

	cmd = (readPixelsCommand_t *)R_GetCommandBuffer( sizeof( *cmd ) );
	if( !cmd ) {
		return 0;
	}

	if ( shown ) {
		R_PostFXWindowSize( &width, &height );
	}
	size = PAD(width * 3, padding) * height;

	// Get raw pixels from backend
	cmd->commandId = RC_READ_PIXELS;

	cmd->buffer = buffer;
	cmd->bufSize = bufSize;
	cmd->padding = padding;
	cmd->format = format;
	cmd->shown = shown;
	cmd->capture = -1;

	R_SyncRenderThread();
	//

	if (r_gammamethod->integer == GAMMA_HARDWARE)
		R_GammaCorrect(buffer, size);

	return size;
}

/*
=============
RE_CaptureFrameRAW

Capture current frame buffer as raw BGR data. Returns data size.
=============
*/
int RE_CaptureFrameRaw( byte *buffer, int bufSize, int padding )
{
	return R_ReadFrame( buffer, bufSize, padding, GL_BGR, qfalse );
}

/*
=============
R_CaptureAlloc

The capture buffers come from the heap, not from the hunk's temp
memory: with r_renderScale a frame can take more than the hunk has free. And
more than a 32 bit process can find: then the capture fails with a warning
rather than the game with a fatal Z_Malloc error.
=============
*/
byte *R_CaptureAlloc( int size, int width, int height )
{
	byte	*buffer = (byte *)Z_TryMalloc( size, TAG_TEMP_WORKSPACE, qfalse );

	if ( !buffer ) {
		ri.Printf( PRINT_WARNING, "not enough memory to capture a %ix%i frame\n", width, height );
	}
	return buffer;
}

// the motion JPEG video reads each frame into the same buffer rather than
// allocate the frame size on every frame; freed when the recording ends
// (CL_CloseAVI) and, in case, when the renderer shuts down
static byte	*videoCaptureBuffer;
static int	videoCaptureSize;

void R_ShutdownCaptureBuffers( void )
{
	if ( videoCaptureBuffer ) {
		Z_Free( videoCaptureBuffer );
	}
	videoCaptureBuffer = NULL;
	videoCaptureSize = 0;
}

/*
=============
RE_CaptureFrameJPEG

Capture current frame buffer as JPEG image. Returns the JPEG size; 0 if the
frame couldn't be read (no room left for the command in the frame's command
list, as when a full console fills it at a high resolution), -1 without
memory for the capture buffer (R_CaptureAlloc said so), which is kept for
the next frame.
=============
*/
int RE_CaptureFrameJPEG( byte *buffer, int bufSize, int quality )
{
	const int	width = glConfig.vidWidth, height = glConfig.vidHeight;
	const int	memcount = width * height * 3;

	if( !tr.registered ) {
		return 0;
	}

	if ( videoCaptureSize < memcount ) {
		R_ShutdownCaptureBuffers();
		videoCaptureBuffer = R_CaptureAlloc( memcount, width, height );
		videoCaptureSize = videoCaptureBuffer ? memcount : 0;
	}
	if ( !videoCaptureBuffer ) {
		return -1;
	}

	if ( !R_ReadFrame( videoCaptureBuffer, memcount, 1, GL_RGB, qfalse ) ) {
		return 0;
	}
	return (int)SaveJPGToBuffer( buffer, bufSize, quality, width, height, videoCaptureBuffer, 0 );
}

/*
=============
RE_RenderWorldEffects
=============
*/
void RE_RenderWorldEffects( void )
{
	worldEffectsCommand_t	*cmd;

	if( !tr.registered ) {
		return;
	}

	cmd = (worldEffectsCommand_t *)R_GetCommandBuffer( sizeof( *cmd ) );
	if( !cmd ) {
		return;
	}

	cmd->commandId = RC_WORLD_EFFECTS;
}

/*
=============
RE_GammaCorrection
=============
*/
void RE_GammaCorrection( void )
{
	gammaCorrectionCommand_t	*cmd;

	if( !tr.registered ) {
		return;
	}

	cmd = (gammaCorrectionCommand_t *)R_GetCommandBuffer( sizeof( *cmd ) );
	if( !cmd ) {
		return;
	}

	cmd->commandId = RC_GAMMA_CORRECTION;
	// one frame only
	cmd->blendSubframe = tr.blendSubframe;
	cmd->blendSubframes = tr.blendSubframes;
	tr.blendSubframes = 0;
}

/*
=============
RE_SetFrameBlend

Video motion blur: the frame about to be drawn goes into the average of
subframes frames, shown (and captured) with the last one
=============
*/
qboolean RE_SetFrameBlend( int subframe, int subframes ) {
	if ( !R_PostFXCanBlendFrames() ) {
		return qfalse;
	}
	tr.blendSubframe = subframe;
	tr.blendSubframes = subframes;
	return qtrue;
}

/*
=============
R_ScreenshotSize

The size of the screenshots: the frame's, the render size with
r_renderScale, or with r_screenshotWindowSize the window's, as the frame is
shown in it. Returns qtrue in that last case.
=============
*/
static qboolean R_ScreenshotSize( int *width, int *height )
{
	*width = glConfig.vidWidth;
	*height = glConfig.vidHeight;
	return (qboolean)( r_screenshotWindowSize->integer && R_PostFXWindowSize( width, height ) );
}

/*
=============
R_SaveScreenshot

Encodes and writes a screenshot read from the frame: bottom-up rows without
padding, BGR, or RGB for JPEG (at quality)
=============
*/
void R_SaveScreenshot( screenshotType_t type, const char *name, qboolean silent, int quality,
	byte *pixels, int width, int height )
{
	const int	size = width * height * 3;
	qboolean	written = qfalse;

	if ( type == SCREENSHOT_PNG ) {
		written = R_SavePNG( name, pixels, width, height );
	} else if ( type == SCREENSHOT_JPEG ) {
		byte *out = R_CaptureAlloc( size, width, height );

		if ( out ) {
			ri.FS_WriteFile( name, out, (int)SaveJPGToBuffer( out, size, quality, width, height, pixels, 0 ) );
			ri.Free( out );
			written = qtrue;
		}
	} else {
		byte *out = R_CaptureAlloc( size + 18, width, height );

		if ( out ) {
			Com_Memset( out, 0, 18 );
			out[2] = 2;		// uncompressed type
			out[12] = width & 255;
			out[13] = width >> 8;
			out[14] = height & 255;
			out[15] = height >> 8;
			out[16] = 24;	// pixel size
			Com_Memcpy( out + 18, pixels, size );
			ri.FS_WriteFile( name, out, size + 18 );
			ri.Free( out );
			written = qtrue;
		}
	}

	if ( !written ) {
		ri.Printf( PRINT_WARNING, "Couldn't write %s\n", name );
	} else if ( !silent ) {
		ri.Printf( PRINT_ALL, "Wrote %s\n", name );
	}
}

/*
=============
R_TakeScreenshot

screenshot, screenshot_png and screenshot_tga, at the end of the frame
(RE_SwapBuffers). With r_captureAsync the frame is read in the background
and the file written a frame or two later (R_CaptureScreenshot); otherwise,
or when that can't be done, it is read at once.
=============
*/
static void R_TakeScreenshot( screenshotType_t type, const char *name, qboolean silent, int quality )
{
	int				width, height;
	const qboolean	shown = R_ScreenshotSize( &width, &height );

	if ( R_CaptureScreenshot( type, name, silent, quality, width, height, shown ) ) {
		return;
	}

	const int	size = width * height * 3;
	byte		*pixels = R_CaptureAlloc( size, width, height );

	if ( !pixels ) {
		return;
	}
	if ( R_ReadFrame( pixels, size, 1, type == SCREENSHOT_JPEG ? GL_RGB : GL_BGR, shown ) ) {
		R_SaveScreenshot( type, name, silent, quality, pixels, width, height );
	} else {
		ri.Printf( PRINT_WARNING, "couldn't read the frame, %s not written\n", name );
	}
	ri.Free( pixels );
}

void RE_TakeScreenshotJPEG( const char *filename, int quality, qboolean silent )
{
	R_TakeScreenshot( SCREENSHOT_JPEG, filename, silent, quality );
}

void RE_TakeScreenshotPNG( const char *filename, qboolean silent )
{
	R_TakeScreenshot( SCREENSHOT_PNG, filename, silent, 0 );
}

void RE_TakeScreenshotTGA( const char *filename, qboolean silent )
{
	R_TakeScreenshot( SCREENSHOT_TGA, filename, silent, 0 );
}

/*
=============
RE_TakeLevelshot
=============
*/
void RE_TakeLevelshot( const char *filename )
{
	int		width = glConfig.vidWidth;
	int		height = glConfig.vidHeight;
	byte	*captureBuffer;
	byte	*buffer;
	int		captureBufferSize;
	int		bufferSize;
	byte	*src;
	byte	*dst;
	int		x, y;
	int		r, g, b;
	float	xScale, yScale;
	int		xx, yy;

	const int LEVELSHOTSIZE = 256;

	captureBufferSize = width * height * 3;
	captureBuffer = R_CaptureAlloc(captureBufferSize, width, height);
	if ( !captureBuffer ) {
		return;
	}
	bufferSize = LEVELSHOTSIZE * LEVELSHOTSIZE*3 + 18;
	buffer = (byte *)ri.Malloc(bufferSize, TAG_TEMP_WORKSPACE, qfalse);

	RE_CaptureFrameRaw(captureBuffer, captureBufferSize, 1);

	Com_Memset (buffer, 0, 18);
	buffer[2] = 2;		// uncompressed type
	buffer[12] = LEVELSHOTSIZE & 255;
	buffer[13] = LEVELSHOTSIZE >> 8;
	buffer[14] = LEVELSHOTSIZE & 255;
	buffer[15] = LEVELSHOTSIZE >> 8;
	buffer[16] = 24;	// pixel size

	// resample from source
	xScale = width / (4.0*LEVELSHOTSIZE);
	yScale = height / (3.0*LEVELSHOTSIZE);
	for ( y = 0 ; y < LEVELSHOTSIZE ; y++ ) {
		for ( x = 0 ; x < LEVELSHOTSIZE ; x++ ) {
			r = g = b = 0;
			for ( yy = 0 ; yy < 3 ; yy++ ) {
				for ( xx = 0 ; xx < 4 ; xx++ ) {
					src = captureBuffer + 3 * ( width * (int)( (y*3+yy)*yScale ) + (int)( (x*4+xx)*xScale ) );
					b += src[0];
					g += src[1];
					r += src[2];
				}
			}
			dst = buffer + 18 + 3 * ( y * LEVELSHOTSIZE + x );
			dst[0] = b / 12;
			dst[1] = g / 12;
			dst[2] = r / 12;
		}
	}

	ri.FS_WriteFile(filename, buffer, bufferSize );

	ri.Printf( PRINT_ALL, "Wrote %s\n", filename );

	ri.Free( buffer );
	ri.Free( captureBuffer );
}
