// tr_capture.cpp -- screenshots and video frames read back without waiting for
// the GPU (r_captureAsync)
//
// glReadPixels into memory makes the CPU wait until the GPU has finished the
// frame, after which the GPU sits idle while the CPU encodes and writes it.
// With pixel buffer objects (GL 2.1, or GL_ARB_pixel_buffer_object), the
// frame is copied into a buffer that the GPU fills on its own time, and the
// pixels are taken from it a little later, when the copy is done: video
// frames CAPTURE_LATENCY frames later, screenshots as soon as their copy is
// done (at the latest that many frames later, or when the renderer stops).
// The images are the ones a direct read gives; only the moment the files get
// them moves. Without pixel buffer objects, with r_captureAsync 0, or with
// every slot in use, a capture is read at once as before.
//
// Video frames go back to the client in the order they were drawn
// (tr_capturering.cpp), which writes the ones still in flight when the
// recording stops; MJPEG ones are encoded on worker threads on the way
// (see below). Screenshots are written here.

#include "tr_local.h"
#include "tr_capturering.h"

#include <condition_variable>
#include <mutex>
#include <thread>

cvar_t	*r_captureAsync;

// macOS's <OpenGL/gl.h> covers 1.5 with the functions themselves and defines
// GL_VERSION_1_5, which leaves the PFN types of glext.h out
typedef void ( APIENTRY *genBuffersProc_t )( GLsizei n, GLuint *buffers );
typedef void ( APIENTRY *deleteBuffersProc_t )( GLsizei n, const GLuint *buffers );
typedef void ( APIENTRY *bindBufferProc_t )( GLenum target, GLuint buffer );
typedef void ( APIENTRY *bufferDataProc_t )( GLenum target, GLsizeiptr size, const void *data, GLenum usage );
typedef void *( APIENTRY *mapBufferProc_t )( GLenum target, GLenum access );
typedef GLboolean ( APIENTRY *unmapBufferProc_t )( GLenum target );

static genBuffersProc_t		qglGenBuffers;
static deleteBuffersProc_t	qglDeleteBuffers;
static bindBufferProc_t		qglBindBuffer;
static bufferDataProc_t		qglBufferData;
static mapBufferProc_t		qglMapBuffer;
static unmapBufferProc_t		qglUnmapBuffer;
static PFNGLFENCESYNCPROC		qglFenceSync;
static PFNGLCLIENTWAITSYNCPROC	qglClientWaitSync;
static PFNGLDELETESYNCPROC		qglDeleteSync;

typedef struct {
	GLuint		buffer;			// pixel buffer object, made when first needed
	int			bufferSize;
	GLsync		fence;			// after the copy, with ARB_sync
	int			width, height;
	int			padding;		// rows padded to a multiple of it
	GLenum		format;			// GL_BGR, or GL_RGB for JPEG
	qboolean	shown;			// r_screenshotWindowSize: the window, not the frame
	int			size;			// bytes of the image
	int			quality;		// JPEG quality, 0 for raw pixels
	// screenshots
	char		name[MAX_OSPATH];
	qboolean	silent;
} capture_t;

static struct {
	qboolean		available;	// pixel buffer objects
	qboolean		fences;
	captureRing_t	ring;
	capture_t		slots[CAPTURE_SLOTS];
	int				frame;		// frames drawn since the renderer started
	byte			*pixels;	// a frame copied out of its buffer
	int				pixelsSize;
} cap;

static void *R_CaptureProc( const char *name ) {
	void *proc = WIN_GL_GetProcAddress( name );

	// ARB_vertex_buffer_object names on GL before 1.5
	return proc ? proc : WIN_GL_GetProcAddress( va( "%sARB", name ) );
}

void R_InitCapture( void ) {
	int major = 1, minor = 0;

	r_captureAsync = ri.Cvar_Get( "r_captureAsync", "1", CVAR_ARCHIVE | CVAR_GLOBAL );
	Com_Memset( &cap, 0, sizeof( cap ) );
	CaptureRing_Clear( &cap.ring );

	sscanf( glConfig.version_string, "%d.%d", &major, &minor );
	if ( major < 2 || ( major == 2 && minor < 1 ) ) {
		if ( !GL_CheckForExtension( "GL_ARB_pixel_buffer_object" ) && !GL_CheckForExtension( "GL_EXT_pixel_buffer_object" ) ) {
			return;
		}
	}
	qglGenBuffers = (genBuffersProc_t)R_CaptureProc( "glGenBuffers" );
	qglDeleteBuffers = (deleteBuffersProc_t)R_CaptureProc( "glDeleteBuffers" );
	qglBindBuffer = (bindBufferProc_t)R_CaptureProc( "glBindBuffer" );
	qglBufferData = (bufferDataProc_t)R_CaptureProc( "glBufferData" );
	qglMapBuffer = (mapBufferProc_t)R_CaptureProc( "glMapBuffer" );
	qglUnmapBuffer = (unmapBufferProc_t)R_CaptureProc( "glUnmapBuffer" );
	if ( !qglGenBuffers || !qglDeleteBuffers || !qglBindBuffer || !qglBufferData || !qglMapBuffer || !qglUnmapBuffer ) {
		return;
	}
	cap.available = qtrue;

	// a fence tells when a screenshot's copy is done, without waiting for it
	if ( GL_CheckForExtension( "GL_ARB_sync" ) || major > 3 || ( major == 3 && minor >= 2 ) ) {
		qglFenceSync = (PFNGLFENCESYNCPROC)WIN_GL_GetProcAddress( "glFenceSync" );
		qglClientWaitSync = (PFNGLCLIENTWAITSYNCPROC)WIN_GL_GetProcAddress( "glClientWaitSync" );
		qglDeleteSync = (PFNGLDELETESYNCPROC)WIN_GL_GetProcAddress( "glDeleteSync" );
		cap.fences = (qboolean)( qglFenceSync && qglClientWaitSync && qglDeleteSync );
	}
}

static qboolean R_CaptureAsyncOn( void ) {
	return (qboolean)( cap.available && r_captureAsync && r_captureAsync->integer && tr.registered );
}

// gfxinfo
void R_CaptureInfo( void ) {
	if ( !cap.available ) {
		ri.Printf( PRINT_ALL, "captures: read at once (no pixel buffer objects)\n" );
	} else {
		ri.Printf( PRINT_ALL, "captures: %s\n", r_captureAsync->integer ? "read back in the background" : "read at once (r_captureAsync 0)" );
	}
}

static void R_DeleteFence( capture_t *c ) {
	if ( c->fence ) {
		qglDeleteSync( c->fence );
		c->fence = 0;
	}
}

static void R_ReleaseCapture( int slot ) {
	R_DeleteFence( &cap.slots[slot] );
	CaptureRing_Release( &cap.ring, slot );
}

/*
===============================================================================

MJPEG VIDEO FRAMES ENCODED ON WORKER THREADS

libjpeg 9a takes about 30 ms to encode a 1280x720 frame, most of the time a
recording takes. Video frames read back from their pixel buffer are encoded
by a few threads while the game draws the next ones, and handed back to the
client in order. A frame due when every job is busy waits for the oldest
one, so the game runs at the encoders' pace instead of piling frames up;
the jobs' buffers stay under a memory budget. Without threads, a frame is
encoded when it is handed back.

===============================================================================
*/

#define CAPTURE_ENCODERS	4							// threads at most, one less than the cores
#define MAX_ENCODE_JOBS		( CAPTURE_ENCODERS + 2 )	// frames encoded or waiting their turn

typedef enum {
	JOB_FREE,
	JOB_QUEUED,		// waits for a thread
	JOB_ENCODING,
	JOB_DONE
} encodeState_t;

typedef struct {
	encodeState_t	state;
	unsigned		sequence;		// order of the frames
	int				width, height, quality;
	byte			*pixels;		// RGB, bottom-up rows without padding
	byte			*jpeg;
	int				bufferSize;		// of each
	int				jpegSize;		// -1: the frame couldn't be read
} encodeJob_t;

static struct {
	std::mutex				lock;		// the states of the jobs, stop
	std::condition_variable	work;		// to the threads: a job queued, or stop
	std::condition_variable	done;		// to the renderer: a job done
	std::thread				*threads[CAPTURE_ENCODERS];
	int						numThreads;
	bool					started;	// threads made, or tried
	bool					stop;
	encodeJob_t				jobs[MAX_ENCODE_JOBS];
	unsigned				sequence;
	bool					noMemory;	// not even for one job: frames are encoded at once
} enc;

// the oldest job in state, or not free with JOB_FREE; the lock held
static encodeJob_t *R_OldestJob( encodeState_t state ) {
	encodeJob_t *oldest = NULL;

	for ( int i = 0; i < MAX_ENCODE_JOBS; i++ ) {
		encodeJob_t *job = &enc.jobs[i];

		if ( ( state == JOB_FREE ? job->state == JOB_FREE : job->state != state ) ) {
			continue;
		}
		if ( !oldest || (int)( job->sequence - oldest->sequence ) < 0 ) {
			oldest = job;
		}
	}
	return oldest;
}

static void R_EncodeThread( void ) {
	std::unique_lock<std::mutex> lock( enc.lock );

	for ( ;; ) {
		encodeJob_t *job = NULL;

		while ( !enc.stop && !( job = R_OldestJob( JOB_QUEUED ) ) ) {
			enc.work.wait( lock );
		}
		if ( enc.stop ) {
			return;
		}
		job->state = JOB_ENCODING;
		lock.unlock();
		// libjpeg keeps its state in cinfo and allocates with malloc
		const int size = (int)SaveJPGToBuffer( job->jpeg, job->bufferSize, job->quality, job->width, job->height,
			job->pixels, 0 );
		lock.lock();
		job->jpegSize = size;
		job->state = JOB_DONE;
		enc.done.notify_all();
	}
}

// at the first frame to encode: one thread less than the cores, at least one
static void R_StartEncoders( void ) {
	if ( enc.started ) {
		return;
	}
	enc.started = true;

	const unsigned	cores = std::thread::hardware_concurrency();
	const int		wanted = cores > 2 ? MIN( (int)cores - 1, CAPTURE_ENCODERS ) : 1;

	for ( int i = 0; i < wanted; i++ ) {
		try {
			enc.threads[enc.numThreads] = new std::thread( R_EncodeThread );
		} catch ( ... ) {
			break;		// fewer, or none: encoded when handed back
		}
		enc.numThreads++;
	}
}

static void R_StopEncoders( void ) {
	{
		std::lock_guard<std::mutex> guard( enc.lock );
		enc.stop = true;
	}
	enc.work.notify_all();
	for ( int i = 0; i < enc.numThreads; i++ ) {
		enc.threads[i]->join();
		delete enc.threads[i];
		enc.threads[i] = NULL;
	}
	enc.numThreads = 0;
	enc.started = false;
	enc.stop = false;
}

static qboolean R_EncodesPending( void ) {
	std::lock_guard<std::mutex> guard( enc.lock );

	return (qboolean)( R_OldestJob( JOB_FREE ) != NULL );
}

// the frames being encoded are dropped, after the ones a thread works on
static void R_DropEncodes( void ) {
	std::unique_lock<std::mutex> lock( enc.lock );

	for ( ;; ) {
		bool encoding = false;

		for ( int i = 0; i < MAX_ENCODE_JOBS; i++ ) {
			if ( enc.jobs[i].state == JOB_ENCODING ) {
				encoding = true;
			} else {
				enc.jobs[i].state = JOB_FREE;
			}
		}
		if ( !encoding ) {
			return;
		}
		enc.done.wait( lock );
	}
}

// jobs for frames of frameSize bytes: their buffers under a budget
static int R_EncodeJobs( int frameSize ) {
	const double budget = sizeof( void * ) > 4 ? 256.0 * 1024 * 1024 : 64.0 * 1024 * 1024;

	return Com_Clampi( 1, MAX_ENCODE_JOBS, (int)( budget / ( 2.0 * MAX( frameSize, 1 ) ) ) );
}

static qboolean R_CaptureCopy( capture_t *c, byte *dest, int destSize );

/*
==================
R_QueueEncode

The due MJPEG video frame of slot into a free job, out of its pixel buffer,
for the threads. qfalse when every job is busy, or without memory for one
more.
==================
*/
static qboolean R_AllocJob( encodeJob_t *job, int size ) {
	if ( job->bufferSize ) {
		ri.Free( job->pixels );
		ri.Free( job->jpeg );
	}
	job->bufferSize = 0;
	job->jpeg = NULL;
	job->pixels = (byte *)Z_TryMalloc( size, TAG_TEMP_WORKSPACE, qfalse );
	if ( job->pixels ) {
		job->jpeg = (byte *)Z_TryMalloc( size, TAG_TEMP_WORKSPACE, qfalse );
		if ( job->jpeg ) {
			job->bufferSize = size;
			return qtrue;
		}
		ri.Free( job->pixels );
		job->pixels = NULL;
	}
	return qfalse;
}

static qboolean R_QueueEncode( int slot ) {
	capture_t	*c = &cap.slots[slot];
	const int	jobs = R_EncodeJobs( c->size );
	encodeJob_t	*job = NULL;

	{
		std::lock_guard<std::mutex> guard( enc.lock );

		// one that has its buffers first
		for ( int i = 0; i < jobs; i++ ) {
			if ( enc.jobs[i].state == JOB_FREE && ( !job || enc.jobs[i].bufferSize > job->bufferSize ) ) {
				job = &enc.jobs[i];
			}
		}
	}
	// free: no thread looks at it until it is queued
	if ( !job || ( job->bufferSize < c->size && !R_AllocJob( job, c->size ) ) ) {
		return qfalse;
	}
	const qboolean read = R_CaptureCopy( c, job->pixels, job->bufferSize );

	job->width = c->width;
	job->height = c->height;
	job->quality = c->quality;
	job->jpegSize = -1;
	R_ReleaseCapture( slot );

	R_StartEncoders();
	if ( read && !enc.numThreads ) {
		job->jpegSize = (int)SaveJPGToBuffer( job->jpeg, job->bufferSize, job->quality, job->width, job->height,
			job->pixels, 0 );
	}
	{
		std::lock_guard<std::mutex> guard( enc.lock );

		job->sequence = enc.sequence++;
		job->state = read && enc.numThreads ? JOB_QUEUED : JOB_DONE;
	}
	enc.work.notify_one();
	return qtrue;
}

/*
==================
R_HandBackEncoded

The oldest frame being encoded, into buffer once done, waited for with
wait: returns its size, 0 when it isn't done yet, -1 when it couldn't be
read.
==================
*/
static int R_HandBackEncoded( byte *buffer, int bufSize, qboolean wait ) {
	std::unique_lock<std::mutex> lock( enc.lock );
	encodeJob_t *job = R_OldestJob( JOB_FREE );

	if ( !job ) {
		return 0;
	}
	while ( job->state != JOB_DONE ) {
		if ( !wait ) {
			return 0;
		}
		enc.done.wait( lock );
	}
	lock.unlock();

	// done: no thread touches it again
	int size = job->jpegSize;

	if ( size > bufSize ) {
		size = -1;
	} else if ( size > 0 ) {
		Com_Memcpy( buffer, job->jpeg, size );
	}
	lock.lock();
	job->state = JOB_FREE;
	return size;
}

// nothing in flight: the buffers go until the next capture
static void R_CaptureTrim( void ) {
	for ( int i = 0; i < CAPTURE_SLOTS; i++ ) {
		if ( cap.ring.slots[i].state != CAPTURE_FREE ) {
			return;
		}
	}
	if ( R_EncodesPending() ) {
		return;
	}
	for ( int i = 0; i < MAX_ENCODE_JOBS; i++ ) {
		encodeJob_t *job = &enc.jobs[i];

		if ( job->bufferSize ) {
			ri.Free( job->pixels );
			ri.Free( job->jpeg );
			job->pixels = job->jpeg = NULL;
			job->bufferSize = 0;
		}
	}
	for ( int i = 0; i < CAPTURE_SLOTS; i++ ) {
		capture_t *c = &cap.slots[i];

		if ( c->buffer ) {
			qglDeleteBuffers( 1, &c->buffer );
			c->buffer = 0;
			c->bufferSize = 0;
		}
	}
	if ( cap.pixels ) {
		ri.Free( cap.pixels );
		cap.pixels = NULL;
		cap.pixelsSize = 0;
	}
}

// the slot's buffer, size bytes; qfalse when the GL can't make it
static qboolean R_CaptureBuffer( capture_t *c, int size ) {
	if ( c->buffer && c->bufferSize == size ) {
		return qtrue;
	}
	if ( !c->buffer ) {
		qglGenBuffers( 1, &c->buffer );
	}
	qglBindBuffer( GL_PIXEL_PACK_BUFFER, c->buffer );
	qglBufferData( GL_PIXEL_PACK_BUFFER, size, NULL, GL_STREAM_READ );
	const qboolean ok = (qboolean)( qglGetError() != GL_OUT_OF_MEMORY );
	qglBindBuffer( GL_PIXEL_PACK_BUFFER, 0 );
	c->bufferSize = ok ? size : 0;
	return ok;
}

/*
==================
R_StartCapture

Asks for the frame being drawn to be copied into a free slot, once the back
end gets there (RB_ReadPixels). Returns the slot, or -1 to read it at once.
==================
*/
static int R_StartCapture( int kind, int width, int height, int padding, GLenum format, qboolean shown, int quality ) {
	if ( !R_CaptureAsyncOn() || width <= 0 || height <= 0 ) {
		return -1;
	}
	const int slot = CaptureRing_Start( &cap.ring, kind, cap.frame );
	if ( slot < 0 ) {
		return -1;
	}

	capture_t *c = &cap.slots[slot];
	const int size = PAD( width * 3, padding ) * height;
	readPixelsCommand_t *cmd = NULL;

	if ( R_CaptureBuffer( c, size ) ) {
		cmd = (readPixelsCommand_t *)R_GetCommandBuffer( sizeof( *cmd ) );
	}
	if ( !cmd ) {
		R_ReleaseCapture( slot );
		return -1;
	}
	c->width = width;
	c->height = height;
	c->padding = padding;
	c->format = format;
	c->shown = shown;
	c->size = size;
	c->quality = quality;
	c->name[0] = '\0';
	c->silent = qfalse;

	cmd->commandId = RC_READ_PIXELS;
	cmd->buffer = NULL;
	cmd->bufSize = size;
	cmd->padding = padding;
	cmd->format = format;
	cmd->shown = shown;
	cmd->capture = slot;
	return slot;
}

/*
==================
RB_ReadCapture

Back end (RB_ReadPixels), the frame finished: starts the copy into the
slot's buffer, which the GPU makes once it has drawn the frame.
==================
*/
void RB_ReadCapture( int slot, int width, int height ) {
	if ( slot < 0 || slot >= CAPTURE_SLOTS || cap.ring.slots[slot].state != CAPTURE_QUEUED ) {
		return;
	}

	capture_t *c = &cap.slots[slot];

	if ( width != c->width || height != c->height ) {
		return;		// can't be: the size changed in the middle of a frame
	}
	qglBindBuffer( GL_PIXEL_PACK_BUFFER, c->buffer );
	qglPixelStorei( GL_PACK_ALIGNMENT, c->padding );
	qglReadPixels( 0, 0, width, height, c->format, GL_UNSIGNED_BYTE, NULL );
	qglBindBuffer( GL_PIXEL_PACK_BUFFER, 0 );
	if ( cap.fences ) {
		c->fence = qglFenceSync( GL_SYNC_GPU_COMMANDS_COMPLETE, 0 );
	}
	CaptureRing_Reading( &cap.ring, slot );
}

/*
==================
R_CaptureIssued

After the back end ran the render commands (R_IssueRenderCommands), or
didn't: a capture still waiting for its command was skipped with them.
==================
*/
void R_CaptureIssued( void ) {
	for ( int i = 0; i < CAPTURE_SLOTS; i++ ) {
		const captureSlot_t *s = &cap.ring.slots[i];

		if ( s->state != CAPTURE_QUEUED ) {
			continue;
		}
		if ( s->kind != CAPTURE_VIDEO ) {
			ri.Printf( PRINT_WARNING, "Couldn't write %s: the frame wasn't drawn\n", cap.slots[i].name );
		} else {
			ri.Printf( PRINT_WARNING, "video: a frame wasn't drawn\n" );
		}
		R_ReleaseCapture( i );
	}
}

// the GPU is done copying the slot's frame
static qboolean R_CaptureDone( capture_t *c ) {
	if ( !c->fence ) {
		return qfalse;
	}
	const GLenum status = qglClientWaitSync( c->fence, 0, 0 );
	return (qboolean)( status == GL_ALREADY_SIGNALED || status == GL_CONDITION_SATISFIED );
}

/*
==================
R_CaptureCopy

The slot's image, as glReadPixels would have read it into memory, copied
into dest (destSize bytes), with the hardware gamma applied as R_ReadFrame
does. Mapping the buffer waits for the copy if it isn't done. Returns
qfalse when the buffer couldn't be read.
==================
*/
static qboolean R_CaptureCopy( capture_t *c, byte *dest, int destSize ) {
	if ( c->size > destSize ) {
		return qfalse;
	}
	R_DeleteFence( c );
	qglBindBuffer( GL_PIXEL_PACK_BUFFER, c->buffer );
	const byte *data = (const byte *)qglMapBuffer( GL_PIXEL_PACK_BUFFER, GL_READ_ONLY );
	if ( data ) {
		Com_Memcpy( dest, data, c->size );
		qglUnmapBuffer( GL_PIXEL_PACK_BUFFER );
	}
	qglBindBuffer( GL_PIXEL_PACK_BUFFER, 0 );
	if ( !data ) {
		return qfalse;
	}
	if ( r_gammamethod->integer == GAMMA_HARDWARE ) {
		R_GammaCorrect( dest, c->size );
	}
	return qtrue;
}

// the slot's image in cap.pixels, NULL if it couldn't be read
static byte *R_CapturePixels( capture_t *c ) {
	if ( cap.pixelsSize < c->size ) {
		if ( cap.pixels ) {
			ri.Free( cap.pixels );
		}
		cap.pixels = R_CaptureAlloc( c->size, c->width, c->height );
		cap.pixelsSize = cap.pixels ? c->size : 0;
	}
	return cap.pixels && R_CaptureCopy( c, cap.pixels, cap.pixelsSize ) ? cap.pixels : NULL;
}

/*
==================
R_CaptureScreenshot

screenshot, screenshot_png, screenshot_tga (RE_SwapBuffers): reads the frame
in the background and writes the file once it is there. Returns qfalse to
take it at once instead.
==================
*/
qboolean R_CaptureScreenshot( screenshotType_t type, const char *name, qboolean silent, int quality,
	int width, int height, qboolean shown ) {
	const int slot = R_StartCapture( type, width, height, 1, type == SCREENSHOT_JPEG ? GL_RGB : GL_BGR, shown,
		type == SCREENSHOT_JPEG ? quality : 0 );

	if ( slot < 0 ) {
		return qfalse;
	}
	Q_strncpyz( cap.slots[slot].name, name, sizeof( cap.slots[slot].name ) );
	cap.slots[slot].silent = silent;
	return qtrue;
}

static void R_WriteCapturedScreenshot( int slot ) {
	capture_t	*c = &cap.slots[slot];
	byte		*pixels = R_CapturePixels( c );

	if ( pixels ) {
		R_SaveScreenshot( (screenshotType_t)cap.ring.slots[slot].kind, c->name, c->silent, c->quality,
			pixels, c->width, c->height );
	} else {
		ri.Printf( PRINT_WARNING, "Couldn't write %s: the frame couldn't be read\n", c->name );
	}
	R_ReleaseCapture( slot );
}

// screenshots whose copy is done, or CAPTURE_LATENCY frames old, or all of
// them with flush, oldest first
static void R_WriteScreenshots( qboolean flush ) {
	for ( ;; ) {
		int oldest = -1;

		for ( int i = 0; i < CAPTURE_SLOTS; i++ ) {
			const captureSlot_t *s = &cap.ring.slots[i];

			if ( s->state != CAPTURE_READING || s->kind == CAPTURE_VIDEO ) {
				continue;
			}
			if ( !flush && cap.frame - s->frame < CAPTURE_LATENCY && !R_CaptureDone( &cap.slots[i] ) ) {
				continue;
			}
			if ( oldest < 0 || (int)( s->sequence - cap.ring.slots[oldest].sequence ) < 0 ) {
				oldest = i;
			}
		}
		if ( oldest < 0 ) {
			return;
		}
		R_WriteCapturedScreenshot( oldest );
	}
}

// RE_SwapBuffers, the frame issued to the back end
void R_CaptureFrameEnd( void ) {
	if ( !cap.available ) {
		return;
	}
	cap.frame++;
	R_WriteScreenshots( qfalse );
	R_CaptureTrim();
}

/*
==================
RE_CaptureFrameAsync

Video capture: starts reading the frame being drawn in the background, as
RE_CaptureFrameRaw (jpegQuality 0, rows padded to padding) or
RE_CaptureFrameJPEG would read it at once. qfalse when it can't: read it
with those, after RE_ReadCapturedFrame flushed the frames in flight.
==================
*/
qboolean RE_CaptureFrameAsync( int padding, int jpegQuality ) {
	const qboolean jpeg = (qboolean)( jpegQuality > 0 );

	if ( jpeg && enc.noMemory ) {
		return qfalse;
	}
	return (qboolean)( R_StartCapture( CAPTURE_VIDEO, glConfig.vidWidth, glConfig.vidHeight, jpeg ? 1 : padding,
		jpeg ? GL_RGB : GL_BGR, qfalse, jpeg ? jpegQuality : 0 ) >= 0 );
}

/*
==================
RE_ReadCapturedFrame

The next video frame started by RE_CaptureFrameAsync, in the order they
were drawn: raw pixels once CAPTURE_LATENCY newer frames are in flight
behind it, a JPEG once encoded, or with flush (end of the recording)
whatever is left, waited for. Into buffer; returns its size, 0 when no
frame is ready, or -1 for a frame that couldn't be read (the caller repeats
the previous one, so the video keeps its length).
==================
*/
int RE_ReadCapturedFrame( byte *buffer, int bufSize, qboolean flush ) {
	if ( !cap.available ) {
		return 0;
	}
	for ( ;; ) {
		const int slot = CaptureRing_DueVideo( &cap.ring, CAPTURE_LATENCY, flush );

		if ( slot >= 0 && cap.ring.slots[slot].state == CAPTURE_QUEUED ) {
			// asked for in this frame, which stops the recording before the
			// back end ran: run it now, as RE_CaptureFrameRaw would
			R_SyncRenderThread();
			if ( cap.ring.slots[slot].state != CAPTURE_READING ) {
				R_CaptureIssued();
				return -1;
			}
		}
		const qboolean jpeg = (qboolean)( slot >= 0 && cap.slots[slot].quality > 0 );

		// MJPEG: to the encoders, while a job is free
		if ( jpeg && R_QueueEncode( slot ) ) {
			continue;
		}

		// the frames being encoded come first, in order: waited for at the end
		// of the recording, or when a frame waits for a free job
		if ( R_EncodesPending() ) {
			const int size = R_HandBackEncoded( buffer, bufSize, (qboolean)( flush || jpeg ) );

			if ( size < 0 ) {
				ri.Printf( PRINT_WARNING, "video: a frame couldn't be read\n" );
			}
			return size;
		}
		if ( slot < 0 ) {
			if ( flush ) {
				R_CaptureTrim();
			}
			return 0;
		}
		if ( jpeg ) {
			// no memory for a single job: the next frames are read and encoded
			// at once, which takes one buffer less, or ends the recording
			ri.Printf( PRINT_WARNING, "video: not enough memory to encode frames in the background\n" );
			enc.noMemory = true;
			R_ReleaseCapture( slot );
			return -1;
		}

		// raw pixels, straight into buffer
		capture_t	*c = &cap.slots[slot];
		int			size = -1;

		if ( R_CaptureCopy( c, buffer, bufSize ) ) {
			size = c->size;
		} else {
			ri.Printf( PRINT_WARNING, "video: a frame couldn't be read\n" );
		}
		R_ReleaseCapture( slot );
		return size;
	}
}

// video frames in flight are dropped (a new recording, or the old one gone)
void RE_DiscardCapturedFrames( void ) {
	for ( int slot; ( slot = CaptureRing_Oldest( &cap.ring, CAPTURE_VIDEO ) ) >= 0; ) {
		R_ReleaseCapture( slot );
	}
	R_DropEncodes();
	enc.noMemory = false;
	R_CaptureTrim();
}

/*
==================
R_ShutdownCapture

RE_Shutdown, before the GL objects go: the screenshots in flight are
written. The client writes its video frames before the renderer stops
(CL_CloseAVI); any left are dropped.
==================
*/
void R_ShutdownCapture( void ) {
	if ( !cap.available ) {
		return;
	}
	// a screenshot still waiting for its command can't be read anymore
	R_CaptureIssued();
	R_WriteScreenshots( qtrue );
	if ( CaptureRing_Count( &cap.ring, CAPTURE_VIDEO ) || R_EncodesPending() ) {
		ri.Printf( PRINT_WARNING, "video: frames in flight dropped\n" );
	}
	RE_DiscardCapturedFrames();
	R_StopEncoders();
	Com_Memset( &cap, 0, sizeof( cap ) );
}
