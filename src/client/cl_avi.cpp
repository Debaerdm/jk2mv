/*
===========================================================================
Copyright (C) 2005-2006 Tim Angus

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
along with Quake III Arena source code; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/

#include <atomic>
#include <thread>

#include "client.h"
#include "snd_local.h"
#include "cl_videoclock.h"
#include "cl_wav.h"
#include "../sys/sys_spawn.h"

#define INDEX_FILE_EXTENSION ".index.dat"

#define MAX_RIFF_CHUNKS 16

typedef struct audioFormat_s
{
	int rate;
	int format;
	int channels;
	int bits;

	int sampleSize;
	int64_t totalBytes;
} audioFormat_t;

typedef struct aviFileData_s
{
	qboolean      fileOpen;
	fileHandle_t  f;
	char          fileName[ MAX_QPATH ];
	int           fileSize;
	int           moviOffset;
	int           moviSize;

	fileHandle_t  idxF;
	int           numIndices;

	int           frameRate;
	int           framePeriod;
	int           width, height;
	int           numVideoFrames;
	int           maxRecordSize;
	qboolean      motionJpeg;
	qboolean      isFifo;

	qboolean      audio;
	audioFormat_t a;
	int           numAudioFrames;

	int           chunkStack[ MAX_RIFF_CHUNKS ];
	int           chunkStackTop;

	byte			*frameBuffer;
	int			frameBufferSize;

	// video_mp4: raw frames piped to ffmpeg, audio to a temporary WAV file
	qboolean		mp4;
	sysPipe_t		*mp4Pipe;
	char			mp4Final[MAX_OSPATH];	// OS path of the finished video
	char			mp4Video[MAX_OSPATH];	// OS path ffmpeg encodes to
	char			mp4VideoQ[MAX_QPATH];	// same, game path (temporary when there is audio)
	char			wavName[MAX_QPATH];
	fileHandle_t	wavF;
	char			ffmpeg[MAX_OSPATH];		// the program that started
	char			logName[MAX_QPATH];		// ffmpeg's messages, kept when it fails
	char			logOS[MAX_OSPATH];

	// cl_aviMotionBlur: engine frames blended into each video frame
	int				blendFrames;
	int				blendIndex;

	// r_captureAsync: frames read back in the background, written later
	int				framesInFlight;
	int				lastFrameSize;	// of the frame in frameBuffer
	qboolean		closing;		// CL_CloseAVI writing the frames in flight
} aviFileData_t;

static aviFileData_t afd;

#define MAX_AVI_BUFFER 2048

// AVI files have the start of pixel lines 4 byte-aligned
#define AVI_LINE_PADDING 4

static byte buffer[ MAX_AVI_BUFFER ];
static int  bufIndex;

/*
  ===============
  SafeFS_Write
  ===============
*/
static ID_INLINE void SafeFS_Write( const void *buffer, int len, fileHandle_t f )
{
	if( FS_Write( buffer, len, f ) < len )
		Com_Error( ERR_DROP, "Failed to write avi file" );
}

/*
  ===============
  WRITE_STRING
  ===============
*/
static ID_INLINE void WRITE_STRING( const char *s )
{
	Com_Memcpy( &buffer[ bufIndex ], s, strlen( s ) );
	bufIndex += strlen( s );
}

/*
  ===============
  WRITE_4BYTES
  ===============
*/
static ID_INLINE void WRITE_4BYTES( int32_t x )
{
	x = LittleLong( x );
	Com_Memcpy( &buffer[ bufIndex ], &x, 4 );
	bufIndex += 4;
}

/*
  ===============
  WRITE_2BYTES
  ===============
*/
static ID_INLINE void WRITE_2BYTES( int16_t x )
{
	x = LittleShort( x );
	Com_Memcpy( &buffer[ bufIndex ], &x, 2 );
	bufIndex += 2;
}

/*
  ===============
  START_CHUNK
  ===============
*/
static ID_INLINE void START_CHUNK( const char *s )
{
	if( afd.chunkStackTop == MAX_RIFF_CHUNKS )
	{
		Com_Error( ERR_DROP, "ERROR: Top of chunkstack breached" );
	}

	afd.chunkStack[ afd.chunkStackTop ] = bufIndex;
	afd.chunkStackTop++;
	WRITE_STRING( s );
	WRITE_4BYTES( 0 );
}

/*
  ===============
  END_CHUNK
  ===============
*/
static ID_INLINE void END_CHUNK( void )
{
	int endIndex = bufIndex;

	if( afd.chunkStackTop <= 0 )
	{
		Com_Error( ERR_DROP, "ERROR: Bottom of chunkstack breached" );
	}

	afd.chunkStackTop--;
	bufIndex = afd.chunkStack[ afd.chunkStackTop ];
	bufIndex += 4;
	WRITE_4BYTES( endIndex - bufIndex - 4 );
	bufIndex = endIndex;
	bufIndex = PAD( bufIndex, 2 );
}

/*
  ===============
  CL_AVIIndexFileName
  ===============
*/
static const char *CL_AVIIndexFileName( const char *fileName )
{
	return va( "%s" INDEX_FILE_EXTENSION, fileName );
}

/*
  ===============
  CL_WriteAVIIndexEntry
  ===============
*/
static void CL_WriteAVIIndexEntry( const char *chunkId, int flags, int chunkOffset, int size )
{
	bufIndex = 0;
	WRITE_STRING( chunkId );
	WRITE_4BYTES( flags );
	WRITE_4BYTES( chunkOffset );
	WRITE_4BYTES( size );
	SafeFS_Write( buffer, 16, afd.idxF );

	afd.numIndices++;
}

/*
  ===============
  CL_CaptureAVIFrame
  ===============
*/
static int CL_CaptureAVIFrame( void )
{
	if ( afd.motionJpeg ) {
		return re.CaptureFrameJPEG( afd.frameBuffer, afd.frameBufferSize, cl_aviMotionJpegQuality->integer );
	}

	// ffmpeg's rawvideo input expects rows without padding
	return re.CaptureFrameRaw( afd.frameBuffer, afd.frameBufferSize, afd.mp4 ? 1 : AVI_LINE_PADDING );
}

/*
  ===============
  CL_WriteAVIHeader
  ===============
*/
void CL_WriteAVIHeader( void )
{
	bufIndex = 0;
	afd.chunkStackTop = 0;

	START_CHUNK( "RIFF" );
	{
		WRITE_STRING( "AVI " );
		{
			START_CHUNK( "LIST" );
			{
				WRITE_STRING( "hdrl" );
				WRITE_STRING( "avih" );
				WRITE_4BYTES( 56 );                     //"avih" "chunk" size
				WRITE_4BYTES( afd.framePeriod );        //dwMicroSecPerFrame
				WRITE_4BYTES( afd.maxRecordSize *
					afd.frameRate );                    //dwMaxBytesPerSec
				WRITE_4BYTES( 0 );                      //dwReserved1
				WRITE_4BYTES( 0x110 );                  //dwFlags bits HAS_INDEX and IS_INTERLEAVED
				WRITE_4BYTES( afd.numVideoFrames );     //dwTotalFrames
				WRITE_4BYTES( 0 );                      //dwInitialFrame

				if( afd.audio )                         //dwStreams
					WRITE_4BYTES( 2 );
				else
					WRITE_4BYTES( 1 );

				WRITE_4BYTES( afd.maxRecordSize );      //dwSuggestedBufferSize
				WRITE_4BYTES( afd.width );              //dwWidth
				WRITE_4BYTES( afd.height );             //dwHeight
				WRITE_4BYTES( 0 );                      //dwReserved[ 0 ]
				WRITE_4BYTES( 0 );                      //dwReserved[ 1 ]
				WRITE_4BYTES( 0 );                      //dwReserved[ 2 ]
				WRITE_4BYTES( 0 );                      //dwReserved[ 3 ]

				START_CHUNK( "LIST" );
				{
					WRITE_STRING( "strl" );
					WRITE_STRING( "strh" );
					WRITE_4BYTES( 56 );                   //"strh" "chunk" size
					WRITE_STRING( "vids" );

					if( afd.motionJpeg )
						WRITE_STRING( "MJPG" );
					else
						WRITE_4BYTES( 0 );                  // BI_RGB

					WRITE_4BYTES( 0 );                    //dwFlags
					WRITE_4BYTES( 0 );                    //dwPriority
					WRITE_4BYTES( 0 );                    //dwInitialFrame

					WRITE_4BYTES( 1 );                    //dwTimescale
					WRITE_4BYTES( afd.frameRate );        //dwDataRate
					WRITE_4BYTES( 0 );                    //dwStartTime
					WRITE_4BYTES( afd.numVideoFrames );   //dwDataLength

					WRITE_4BYTES( afd.maxRecordSize );    //dwSuggestedBufferSize
					WRITE_4BYTES( -1 );                   //dwQuality
					WRITE_4BYTES( 0 );                    //dwSampleSize
					WRITE_2BYTES( 0 );                    //rcFrame
					WRITE_2BYTES( 0 );                    //rcFrame
					WRITE_2BYTES( afd.width );            //rcFrame
					WRITE_2BYTES( afd.height );           //rcFrame

					WRITE_STRING( "strf" );
					WRITE_4BYTES( 40 );                   //"strf" "chunk" size
					WRITE_4BYTES( 40 );                   //biSize
					WRITE_4BYTES( afd.width );            //biWidth
					WRITE_4BYTES( afd.height );           //biHeight
					WRITE_2BYTES( 1 );                    //biPlanes
					WRITE_2BYTES( 24 );                   //biBitCount

					if( afd.motionJpeg )                  //biCompression
					{
						WRITE_STRING( "MJPG" );
						WRITE_4BYTES( afd.width *
							afd.height );                   //biSizeImage
					}
					else
					{
						WRITE_4BYTES( 0 );                  // BI_RGB
						WRITE_4BYTES( afd.width *
							afd.height * 3 );               //biSizeImage
					}

					WRITE_4BYTES( 0 );                    //biXPelsPetMeter
					WRITE_4BYTES( 0 );                    //biYPelsPetMeter
					WRITE_4BYTES( 0 );                    //biClrUsed
					WRITE_4BYTES( 0 );                    //biClrImportant
				}
				END_CHUNK( );

				if( afd.audio )
				{
					START_CHUNK( "LIST" );
					{
						WRITE_STRING( "strl" );
						WRITE_STRING( "strh" );
						WRITE_4BYTES( 56 );                 //"strh" "chunk" size
						WRITE_STRING( "auds" );
						WRITE_4BYTES( 0 );                  //FCC
						WRITE_4BYTES( 0 );                  //dwFlags
						WRITE_4BYTES( 0 );                  //dwPriority
						WRITE_4BYTES( 0 );                  //dwInitialFrame

						WRITE_4BYTES( afd.a.sampleSize );   //dwTimescale
						WRITE_4BYTES( afd.a.sampleSize *
							afd.a.rate );                   //dwDataRate
						WRITE_4BYTES( 0 );                  //dwStartTime
						WRITE_4BYTES( (int32_t)( afd.a.totalBytes /
							afd.a.sampleSize ) );           //dwDataLength

						WRITE_4BYTES( 0 );                  //dwSuggestedBufferSize
						WRITE_4BYTES( -1 );                 //dwQuality
						WRITE_4BYTES( afd.a.sampleSize );   //dwSampleSize
						WRITE_2BYTES( 0 );                  //rcFrame
						WRITE_2BYTES( 0 );                  //rcFrame
						WRITE_2BYTES( 0 );                  //rcFrame
						WRITE_2BYTES( 0 );                  //rcFrame

						WRITE_STRING( "strf" );
						WRITE_4BYTES( 18 );                 //"strf" "chunk" size
						WRITE_2BYTES( afd.a.format );       //wFormatTag
						WRITE_2BYTES( afd.a.channels );     //nChannels
						WRITE_4BYTES( afd.a.rate );         //nSamplesPerSec
						WRITE_4BYTES( afd.a.sampleSize *
							afd.a.rate );                   //nAvgBytesPerSec
						WRITE_2BYTES( afd.a.sampleSize );   //nBlockAlign
						WRITE_2BYTES( afd.a.bits );         //wBitsPerSample
						WRITE_2BYTES( 0 );                  //cbSize
					}
					END_CHUNK( );
				}
			}
			END_CHUNK( );

			afd.moviOffset = bufIndex;

			START_CHUNK( "LIST" );
			{
				WRITE_STRING( "movi" );
			}
		}
	}
}

/*
  ===============
  CL_ChooseVideoAudio

  Audio is captured from the software mixer only
  ===============
*/
static void CL_ChooseVideoAudio( void )
{
	afd.a.rate = dma.speed;
	afd.a.format = WAV_FORMAT_PCM;
	afd.a.channels = dma.channels;
	afd.a.bits = dma.samplebits;
	afd.a.sampleSize = ( afd.a.bits / 8 ) * afd.a.channels;

	// the MP4 path carries the fractional samples over and stays in sync
	if( afd.a.rate % afd.frameRate && !afd.mp4 )
	{
		int suggestRate = afd.frameRate;

		while( ( afd.a.rate % suggestRate ) && suggestRate >= 1 )
			suggestRate--;

		Com_Printf( S_COLOR_YELLOW "WARNING: cl_aviFrameRate is not a divisor "
			"of the audio rate, suggest %d\n", suggestRate );
	}

	if( !Cvar_VariableIntegerValue( "s_initsound" ) )
	{
		afd.audio = qfalse;
	}
	else if( !Cvar_VariableIntegerValue( "s_UseOpenAL" ) )
	{
		if( afd.a.bits != 16 || afd.a.channels != 2 )
		{
			Com_Printf( S_COLOR_YELLOW "WARNING: Audio format of %d bit/%d channels not supported\n",
				afd.a.bits, afd.a.channels );
			afd.audio = qfalse;
		}
		else
			afd.audio = qtrue;
	}
	else
	{
		afd.audio = qfalse;
		Com_Printf( S_COLOR_YELLOW "WARNING: Audio capture is not supported "
			"with OpenAL. Set s_useOpenAL to 0 for audio capture\n" );
	}
}

/*
  ===============
  CL_CreateAVIFiles

  The video file and its temporary index, named fileName
  ===============
*/
static qboolean CL_CreateAVIFiles( const char *fileName )
{
	if( ( afd.f = FS_FOpenFileWrite( fileName ) ) <= 0 )
		return qfalse;

	if( ( afd.idxF = FS_FOpenFileWrite( CL_AVIIndexFileName( fileName ) ) ) <= 0 )
	{
		FS_FCloseFile( afd.f );
		return qfalse;
	}

	Q_strncpyz( afd.fileName, fileName, MAX_QPATH );
	afd.isFifo = FS_IsFifo( afd.fileName );
	return qtrue;
}

/*
  ===============
  CL_StartAVIData

  Space for the header, written for real when the file is finished, and the
  start of the index, in the files CL_CreateAVIFiles opened
  ===============
*/
static void CL_StartAVIData( void )
{
	afd.fileSize = 0;
	afd.moviSize = 0;
	afd.numIndices = 0;
	afd.numVideoFrames = 0;
	afd.numAudioFrames = 0;
	afd.maxRecordSize = 0;
	afd.a.totalBytes = 0;

	// This doesn't write a real header, but allocates the
	// correct amount of space at the beginning of the file
	CL_WriteAVIHeader( );

	SafeFS_Write( buffer, bufIndex, afd.f );
	afd.fileSize = bufIndex;

	bufIndex = 0;
	START_CHUNK( "idx1" );
	SafeFS_Write( buffer, bufIndex, afd.idxF );

	afd.moviSize = 4; // For the "movi"
}

static void CL_FreeVideoFrameBuffer( void )
{
	if ( afd.frameBuffer ) {
		Z_Free( afd.frameBuffer );
		afd.frameBuffer = NULL;
	}
	afd.frameBufferSize = 0;
}

/*
  ===============
  CL_OpenAVIForWriting

  Creates an AVI file and gets it into a state where
  writing the actual data can begin
  ===============
*/
qboolean CL_OpenAVIForWriting( const char *fileName )
{
	if( afd.fileOpen )
		return qfalse;

	Com_Memset( &afd, 0, sizeof( aviFileData_t ) );

	// Don't start if a framerate has not been chosen
	if( cl_aviFrameRate->integer <= 0 )
	{
		Com_Printf( S_COLOR_RED "cl_aviFrameRate must be >= 1\n" );
		return qfalse;
	}

	// a frame of the render size, which r_renderScale can make too big for
	// a 32 bit process: no recording rather than a fatal error
	afd.frameBufferSize = PAD(cls.glconfig.vidWidth * 3, AVI_LINE_PADDING) * cls.glconfig.vidHeight;
	afd.frameBuffer = (byte *)Z_TryMalloc( afd.frameBufferSize, TAG_AVI );
	if( !afd.frameBuffer )
	{
		Com_Printf( S_COLOR_RED "video: not enough memory for %ix%i frames\n",
			cls.glconfig.vidWidth, cls.glconfig.vidHeight );
		return qfalse;
	}

	if( !CL_CreateAVIFiles( fileName ) )
	{
		CL_FreeVideoFrameBuffer();
		return qfalse;
	}

	afd.frameRate = cl_aviFrameRate->integer;
	CL_StartVideoBlend();
	afd.framePeriod = (int)( 1000000.0f / afd.frameRate );
	afd.width = cls.glconfig.vidWidth;
	afd.height = cls.glconfig.vidHeight;

	if( cl_aviMotionJpeg->integer )
		afd.motionJpeg = qtrue;
	else
		afd.motionJpeg = qfalse;

	CL_ChooseVideoAudio();
	CL_StartAVIData();

	// nothing in flight from an earlier recording can come in
	if( re.DiscardCapturedFrames )
		re.DiscardCapturedFrames();
	afd.fileOpen = qtrue;

	return qtrue;
}

/*
===============================================================================

MP4 VIDEO THROUGH FFMPEG

The program is always "ffmpeg" from the PATH or the game directory, started
without a shell with arguments built here: game modules can run console
commands, so nothing they can set may choose what gets executed.

===============================================================================
*/

static const char * const mp4Presets[] = {
	"ultrafast", "superfast", "veryfast", "faster", "fast", "medium", "slow", "slower", "veryslow",
};

static void CL_WriteWAVHeader( int64_t dataBytes )
{
	byte header[WAV_HEADER_SIZE];

	// past 4 GB, sizes that ffmpeg takes as unknown (see cl_wav.h)
	CL_WAVHeader( header, dataBytes, afd.a.rate, afd.a.channels, afd.a.bits );
	SafeFS_Write( header, sizeof( header ), afd.wavF );
}

/*
===============
CL_StartFFmpeg

ffmpeg is always called ffmpeg: from the PATH, and on Linux and macOS also
from the game's directory and the usual install places (an app started from
the macOS Finder doesn't get the shell's PATH). Fixed, engine-built paths
only: no cvar may choose a program to run.
===============
*/
static sysPipe_t *CL_StartFFmpeg( const char **argv )
{
	char		paths[4][MAX_OSPATH];
	int			count = 0;

	Q_strncpyz( paths[count++], "ffmpeg", sizeof( paths[0] ) );
#ifndef _WIN32
	Com_sprintf( paths[count++], sizeof( paths[0] ), "%s/ffmpeg", Cvar_VariableString( "fs_basepath" ) );
	Q_strncpyz( paths[count++], "/usr/local/bin/ffmpeg", sizeof( paths[0] ) );
	Q_strncpyz( paths[count++], "/opt/homebrew/bin/ffmpeg", sizeof( paths[0] ) );
#endif
	for( int i = 0; i < count; i++ )
	{
		argv[0] = paths[i];

		sysPipe_t *pipe = Sys_SpawnPipe( argv, afd.logOS );
		if( pipe )
		{
			Q_strncpyz( afd.ffmpeg, paths[i], sizeof( afd.ffmpeg ) );
			return pipe;
		}
	}
	return NULL;
}

qboolean CL_OpenMP4ForWriting( const char *fileName )
{
	char		size[32], rate[16], crf[16];
	const char	*preset = "medium";

	if( afd.fileOpen )
		return qfalse;

	Com_Memset( &afd, 0, sizeof( aviFileData_t ) );

	if( cl_aviFrameRate->integer <= 0 )
	{
		Com_Printf( S_COLOR_RED "cl_aviFrameRate must be >= 1\n" );
		return qfalse;
	}

	afd.mp4 = qtrue;
	afd.frameRate = cl_aviFrameRate->integer;
	CL_StartVideoBlend();
	afd.framePeriod = (int)( 1000000.0f / afd.frameRate );
	afd.width = cls.glconfig.vidWidth;
	afd.height = cls.glconfig.vidHeight;
	CL_ChooseVideoAudio();

	for( size_t i = 0; i < ARRAY_LEN( mp4Presets ); i++ )
	{
		if( !Q_stricmp( cl_mp4Preset->string, mp4Presets[i] ) )
			preset = mp4Presets[i];
	}
	Com_sprintf( size, sizeof( size ), "%ix%i", afd.width, afd.height );
	Com_sprintf( rate, sizeof( rate ), "%i", afd.frameRate );
	Com_sprintf( crf, sizeof( crf ), "%i", Com_Clampi( 0, 51, cl_mp4Crf->integer ) );

	// with audio, the video is muxed with the WAV into the final file at the end
	Q_strncpyz( afd.fileName, fileName, sizeof( afd.fileName ) );
	Q_strncpyz( afd.mp4Final, FS_BuildOSPath( Cvar_VariableString( "fs_homepath" ), "", fileName ), sizeof( afd.mp4Final ) );
	Com_sprintf( afd.mp4VideoQ, sizeof( afd.mp4VideoQ ), afd.audio ? "%s.video.mp4" : "%s", fileName );
	Q_strncpyz( afd.mp4Video, FS_BuildOSPath( Cvar_VariableString( "fs_homepath" ), "", afd.mp4VideoQ ), sizeof( afd.mp4Video ) );
	Com_sprintf( afd.logName, sizeof( afd.logName ), "%s.log", fileName );
	Q_strncpyz( afd.logOS, FS_BuildOSPath( Cvar_VariableString( "fs_homepath" ), "", afd.logName ), sizeof( afd.logOS ) );
	// refuses paths that leave the home directory
	if( FS_CreatePath( afd.mp4Final ) )
	{
		Com_Printf( S_COLOR_RED "video_mp4: can't write %s\n", fileName );
		return qfalse;
	}

	afd.frameBufferSize = afd.width * 3 * afd.height;
	afd.frameBuffer = (byte *)Z_TryMalloc( afd.frameBufferSize, TAG_AVI );
	if( !afd.frameBuffer )
	{
		Com_Printf( S_COLOR_RED "video_mp4: not enough memory for %ix%i frames\n", afd.width, afd.height );
		return qfalse;
	}

	// libx264 needs even sizes; BT.709 colors, tagged, as HD players expect
	const char *argv[] = {
		"ffmpeg", "-loglevel", "error", "-nostats", "-y",
		"-f", "rawvideo", "-pix_fmt", "bgr24", "-s", size, "-r", rate, "-i", "-",
		"-vf", "vflip,crop=trunc(iw/2)*2:trunc(ih/2)*2,scale=out_color_matrix=bt709:out_range=tv",
		"-c:v", "libx264", "-preset", preset, "-crf", crf, "-pix_fmt", "yuv420p",
		"-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709", "-color_range", "tv",
		afd.mp4Video, NULL };

	afd.mp4Pipe = CL_StartFFmpeg( argv );
	if( !afd.mp4Pipe )
	{
		// each attempt created the log, empty: nothing ran
		FS_HomeRemove( afd.logName );
#ifdef _WIN32
		Com_Printf( S_COLOR_RED "video_mp4: couldn't start ffmpeg. Install it in the PATH or put ffmpeg.exe next to the game.\n" );
#else
		Com_Printf( S_COLOR_RED "video_mp4: couldn't start ffmpeg. Install it in the PATH or put it in %s.\n",
			Cvar_VariableString( "fs_basepath" ) );
#endif
		CL_FreeVideoFrameBuffer();
		return qfalse;
	}

	if( afd.audio )
	{
		Com_sprintf( afd.wavName, sizeof( afd.wavName ), "%s.wav", fileName );
		afd.wavF = FS_FOpenFileWrite( afd.wavName );
		if( afd.wavF <= 0 )
		{
			afd.audio = qfalse;
			afd.wavF = 0;
		}
		else
		{
			CL_WriteWAVHeader( 0 );
		}
	}

	if( re.DiscardCapturedFrames )
		re.DiscardCapturedFrames();
	afd.fileOpen = qtrue;

	Com_Printf( "recording %s (%s, %s fps, crf %s, %s)%s\n", fileName, size, rate, crf, preset,
		afd.audio ? "" : ", no audio" );
	return qtrue;
}

/*
===============
CL_WaitForFFmpeg

Finishing a video can take a while: ffmpeg encodes the frames still in
flight (long with a slow preset), then the whole sound track. It is waited
for on a thread of its own, while the window keeps taking its messages
(otherwise the system marks the game as not responding after 5 s and offers
to kill it, which would leave the temporary files) and shows what goes on.
Escape cancels the wait, as the hint under the message tells: ffmpeg is
killed, and *cancelled set. Called between frames, or inside one when ffmpeg
stops during a capture: it only draws in the first case.

Closes the pipe and waits for its program, or runs argv; returns the exit
code, or -1.
===============
*/
static int CL_WaitForFFmpeg( sysPipe_t *pipe, const char * const *argv, const char *message, const char *hint,
	qboolean *cancelled )
{
	std::atomic<bool>	done( false ), cancel( false );
	int					code = -1;
	const int			start = Sys_Milliseconds();
	int					shown = -1;
	std::thread			worker;

	auto run = [&]() {
		code = pipe ? Sys_PipeClose( pipe, &cancel ) : Sys_RunProcess( argv, afd.logOS, &cancel );
		done = true;
	};
	try {
		worker = std::thread( run );
	} catch ( ... ) {
		run();		// no thread: the wait blocks
	}

	while ( !done ) {
		const int elapsed = Sys_Milliseconds() - start;

		WIN_PumpEvents();
		if ( !cancel && WIN_TakeEscape() ) {
			cancel = true;
			SCR_UpdateBusyScreen( "Cancelling..." );
		}
		// once the wait shows, a count of the seconds
		if ( !cancel && elapsed >= 250 && elapsed / 1000 != shown ) {
			if ( shown < 0 ) {
				S_ClearSoundBuffer();	// the sound device would repeat its buffer
			}
			shown = elapsed / 1000;
			SCR_UpdateBusyScreen( va( "%s %i s\n%s", message, shown, hint ) );
		}
		Sys_Sleep( 10 );
	}
	if ( worker.joinable() ) {
		worker.join();
	}
	// ffmpeg may have ended on its own just before
	*cancelled = (qboolean)( cancel && code != 0 );
	return code;
}

static qboolean CL_CloseMP4( void )
{
	const int	frames = afd.numVideoFrames;
	int			code;
	qboolean	cancelled, soundCancelled = qfalse;

	Com_Printf( "finishing %s...\n", afd.fileName );

	// waits for ffmpeg to encode the frames still in flight
	code = CL_WaitForFFmpeg( afd.mp4Pipe, NULL, "Finishing the video...", "Escape: give up the video", &cancelled );
	afd.mp4Pipe = NULL;
	if( cancelled || ( code != 0 && FS_ReadFile( afd.mp4VideoQ, NULL ) <= 0 ) )
	{
		FS_HomeRemove( afd.mp4VideoQ );		// nothing in it, or cut off before its end: of no use
	}

	if( afd.wavF )
	{
		FS_Seek( afd.wavF, 0, FS_SEEK_SET );
		CL_WriteWAVHeader( afd.a.totalBytes );
		FS_FCloseFile( afd.wavF );
		afd.wavF = 0;

		if( code == 0 )
		{
			char wavOS[MAX_OSPATH];

			Q_strncpyz( wavOS, FS_BuildOSPath( Cvar_VariableString( "fs_homepath" ), "", afd.wavName ), sizeof( wavOS ) );
			const char * const argv[] = {
				afd.ffmpeg, "-loglevel", "error", "-nostats", "-y",
				"-i", afd.mp4Video, "-i", wavOS,
				"-c:v", "copy", "-c:a", "aac", "-aac_coder", "fast", "-b:a", "192k", "-shortest", afd.mp4Final, NULL };

			// encodes the whole sound track: long recordings take a while
			Com_Printf( "adding the sound, please wait...\n" );
			code = CL_WaitForFFmpeg( NULL, argv, "Adding the sound...", "Escape: keep it without sound",
				&soundCancelled );
			if( code == 0 )
			{
				FS_HomeRemove( afd.mp4VideoQ );
				FS_HomeRemove( afd.wavName );
			}
			else if( soundCancelled )
			{
				// cut off before its end: the video without sound takes its name
				FS_HomeRemove( afd.fileName );
				if( !FS_Rename( afd.mp4VideoQ, afd.fileName ) )
					Q_strncpyz( afd.fileName, afd.mp4VideoQ, sizeof( afd.fileName ) );
			}
		}
	}

	// what is left of a cancelled video
	if( cancelled || soundCancelled )
	{
		FS_HomeRemove( afd.logName );
		if( soundCancelled )
			Com_Printf( S_COLOR_YELLOW "video_mp4: cancelled, %s has no sound (it is kept in %s), %i frames\n",
				afd.fileName, afd.wavName, frames );
		else if( afd.audio )
			Com_Printf( S_COLOR_YELLOW "video_mp4: cancelled, %s is lost; its sound is kept in %s\n", afd.fileName,
				afd.wavName );
		else
			Com_Printf( S_COLOR_YELLOW "video_mp4: cancelled, %s is lost\n", afd.fileName );
		return qfalse;
	}
	if( code != 0 )
	{
		Com_Printf( S_COLOR_RED "video_mp4: ffmpeg failed (exit code %i), see %s; the temporary files are kept\n",
			code, afd.logName );
		return qfalse;
	}
	FS_HomeRemove( afd.logName );
	Com_Printf( "Wrote %s, %i frames\n", afd.fileName, frames );
	return qtrue;
}

static qboolean CL_FinishAVIFile( void );
static void CL_EndAVIRecording( void );

/*
  ===============
  CL_SplitAVI

  The file is full: it is finished, and the recording goes on in a new one,
  the name with a '_' added, with the same settings and the frames in flight
  ===============
*/
static void CL_SplitAVI( void )
{
	char name[ MAX_QPATH ];

	// a longer name would be cut back to this one, and overwrite the file
	if( strlen( afd.fileName ) + 1 >= sizeof( name ) )
	{
		Com_Printf( S_COLOR_RED "video: %s is full, recording stopped\n", afd.fileName );
		CL_EndAVIRecording( );
		CL_FinishAVIFile( );
		return;
	}
	Com_sprintf( name, sizeof( name ), "%s_", afd.fileName );

	CL_FinishAVIFile( );
	if( !CL_CreateAVIFiles( name ) )
	{
		Com_Printf( S_COLOR_RED "video: couldn't create %s, recording stopped\n", name );
		CL_EndAVIRecording( );
		return;
	}
	CL_StartAVIData( );
}

/*
  ===============
  CL_AVIFileRoom

  The file can take bytesToAdd more, and their index entries
  ===============
*/
static qboolean CL_AVIFileRoom( int64_t bytesToAdd )
{
	const int64_t newFileSize =
		(int64_t)afd.fileSize +       // Current file size
		bytesToAdd +                  // What we want to add
		( afd.numIndices * 16 ) +     // The index
		4;                            // The index size

	// I assume all the operating systems
	// we target can handle a 2Gb file
	return (qboolean)( newFileSize <= 0x7fffffff || afd.isFifo );
}

/*
  ===============
  CL_CheckFileSize

  Room for bytesToAdd in the file, or a new file (CL_SplitAVI): if the
  recording is still on afterwards, the data goes in
  ===============
*/
static void CL_CheckFileSize( int bytesToAdd )
{
	if( !CL_AVIFileRoom( bytesToAdd ) )
		CL_SplitAVI( );
}

/*
  ===============
  CL_WriteAVIVideoFrame
  ===============
*/
void CL_WriteAVIVideoFrame( const byte *imageBuffer, int size )
{
	const byte padding[ 4 ] = { 0 };

	if( !afd.fileOpen )
		return;

	afd.lastFrameSize = size;

	if( afd.mp4 )
	{
		if( !Sys_PipeWrite( afd.mp4Pipe, imageBuffer, size ) )
		{
			Com_Printf( S_COLOR_RED "video_mp4: ffmpeg stopped, ending the recording\n" );
			CL_CloseAVI();
			return;
		}
		afd.numVideoFrames++;
		return;
	}

	// Chunk header + contents + padding
	CL_CheckFileSize( 8 + size + 2 );
	if( !afd.fileOpen )
		return;

	int   chunkOffset = afd.fileSize - afd.moviOffset - 8;
	int   chunkSize = 8 + size;
	int   paddingSize = PADLEN(size, 2);

	bufIndex = 0;
	WRITE_STRING( "00dc" );
	WRITE_4BYTES( size );

	SafeFS_Write( buffer, 8, afd.f );
	SafeFS_Write( imageBuffer, size, afd.f );
	SafeFS_Write( padding, paddingSize, afd.f );
	afd.fileSize += ( chunkSize + paddingSize );

	afd.numVideoFrames++;
	afd.moviSize += ( chunkSize + paddingSize );

	if( size > afd.maxRecordSize )
		afd.maxRecordSize = size;

	CL_WriteAVIIndexEntry( "00dc", 0x00000010, chunkOffset, size );
}

/*
  ===============
  CL_WriteCapturedFrames

  r_captureAsync: the video frames read back in the background, in the order
  they were drawn: the ones due, or all of them with flush. A frame that
  couldn't be read is replaced by the previous one, so the video keeps its
  length and its sound stays in sync.
  ===============
*/
static void CL_WriteCapturedFrames( qboolean flush )
{
	int size;

	if( !re.ReadCapturedFrame )
		return;

	while( afd.fileOpen && ( size = re.ReadCapturedFrame( afd.frameBuffer, afd.frameBufferSize, flush ) ) != 0 )
	{
		afd.framesInFlight = MAX( afd.framesInFlight - 1, 0 );
		if( size < 0 )
		{
			if( afd.lastFrameSize <= 0 )
				continue;
			size = afd.lastFrameSize;
		}
		CL_WriteAVIVideoFrame( afd.frameBuffer, size );
	}
}

#define PCM_BUFFER_SIZE 44100

/*
  ===============
  CL_WriteAVIAudioFrame
  ===============
*/
void CL_WriteAVIAudioFrame( const byte *pcmBuffer, int size )
{
	static byte pcmCaptureBuffer[ PCM_BUFFER_SIZE ] = { 0 };
	static int  bytesInBuffer = 0;

	if( !afd.audio )
		return;

	if( !afd.fileOpen )
		return;

	if( afd.mp4 )
	{
		if( afd.wavF )
		{
			SafeFS_Write( pcmBuffer, size, afd.wavF );
			afd.a.totalBytes += size;
		}
		return;
	}

	// Chunk header + contents + padding
	CL_CheckFileSize( 8 + bytesInBuffer + size + 2 );
	if( !afd.fileOpen )
		return;

	if( bytesInBuffer + size > PCM_BUFFER_SIZE )
	{
		Com_Printf( S_COLOR_YELLOW
			"WARNING: Audio capture buffer overflow -- truncating\n" );
		size = PCM_BUFFER_SIZE - bytesInBuffer;
	}

	Com_Memcpy( &pcmCaptureBuffer[ bytesInBuffer ], pcmBuffer, size );
	bytesInBuffer += size;

	// Only write if we have a frame's worth of audio
	if( bytesInBuffer >= (int)ceilf( (float)afd.a.rate / (float)afd.frameRate ) *
		afd.a.sampleSize )
	{
		int   chunkOffset = afd.fileSize - afd.moviOffset - 8;
		int   chunkSize = 8 + bytesInBuffer;
		int   paddingSize = PADLEN(bytesInBuffer, 2);
		const byte padding[ 4 ] = { 0 };

		bufIndex = 0;
		WRITE_STRING( "01wb" );
		WRITE_4BYTES( bytesInBuffer );

		SafeFS_Write( buffer, 8, afd.f );
		SafeFS_Write( pcmCaptureBuffer, bytesInBuffer, afd.f );
		SafeFS_Write( padding, paddingSize, afd.f );
		afd.fileSize += ( chunkSize + paddingSize );

		afd.numAudioFrames++;
		afd.moviSize += ( chunkSize + paddingSize );
		afd.a.totalBytes += bytesInBuffer;

		CL_WriteAVIIndexEntry( "01wb", 0, chunkOffset, bytesInBuffer );

		bytesInBuffer = 0;
	}
}

/*
  ===============
  CL_TakeVideoFrame
  ===============
*/
/*
===============
CL_StartVideoBlend

cl_aviMotionBlur N: the game runs N engine frames per video frame and the
renderer averages them (needs r_fbo 1), for real motion blur. At most 1000
engine frames per second: the engine counts whole milliseconds, and more
would give frames without time of their own (16 frames at 60 fps).
===============
*/
void CL_StartVideoBlend( void )
{
	afd.blendFrames = 1;
	afd.blendIndex = 0;
	if ( cl_aviMotionBlur->integer > 1 ) {
		if ( re.SetFrameBlend && re.SetFrameBlend( 0, 0 ) ) {
			afd.blendFrames = CL_VideoBlendFrames( cl_aviMotionBlur->integer, afd.frameRate );
			if ( afd.blendFrames < 2 ) {
				Com_Printf( S_COLOR_YELLOW "cl_aviMotionBlur needs cl_aviFrameRate %d or less, recording "
					"without motion blur\n", VIDEO_MAX_ENGINE_FPS / 2 );
			} else if ( afd.blendFrames < Com_Clampi( 2, 32, cl_aviMotionBlur->integer ) ) {
				Com_Printf( S_COLOR_YELLOW "cl_aviMotionBlur: %d frames at %d fps, the most for %d game frames "
					"per second\n", afd.blendFrames, afd.frameRate, VIDEO_MAX_ENGINE_FPS );
			}
		} else {
			Com_Printf( S_COLOR_YELLOW "cl_aviMotionBlur needs r_fbo 1 and a 16 bit render target, recording without motion blur\n" );
		}
	}
}

// engine frames per second while recording: the video frame rate set when
// the recording started times the motion blur frames; 0 when not recording
int CL_VideoEngineFrameRate( void )
{
	return afd.fileOpen ? afd.frameRate * afd.blendFrames : 0;
}

// before the frame is drawn: where it goes in the blend
void CL_VideoFrameBlend( void )
{
	if ( afd.fileOpen && afd.blendFrames > 1 && re.SetFrameBlend ) {
		re.SetFrameBlend( afd.blendIndex, afd.blendFrames );
	}
}

void CL_TakeVideoFrame( void )
{
	int size;

	// AVI file isn't open
	if( !afd.fileOpen )
		return;

	// motion blur: only the last frame of each blend holds the video frame
	if ( afd.blendFrames > 1 ) {
		const int index = afd.blendIndex;

		afd.blendIndex = ( afd.blendIndex + 1 ) % afd.blendFrames;
		if ( index != afd.blendFrames - 1 ) {
			return;
		}
	}

	if ( afd.width != cls.glconfig.vidWidth || afd.height != cls.glconfig.vidHeight ) {
		CL_CloseAVI();
		Com_Error( ERR_DROP, "ERROR: Renderer output dimensions changed while capturing AVI video" );
	}

	// a full file goes on in a new one between two video frames, the frames
	// in flight written first, so that its sound and video end together
	if ( !afd.mp4 && afd.numVideoFrames > 0 &&
		!CL_AVIFileRoom( (int64_t)( afd.framesInFlight + 2 ) * ( afd.frameBufferSize + 8 + 2 + 16 ) +
		2 * ( PCM_BUFFER_SIZE + 8 + 2 + 16 ) ) ) {
		CL_WriteCapturedFrames( qtrue );
		if ( afd.fileOpen ) {
			CL_SplitAVI();
		}
		if ( !afd.fileOpen ) {
			return;
		}
	}

	// r_captureAsync: read in the background (MJPEG encoded on worker
	// threads) and written a few frames later, so the game neither waits for
	// the GPU to finish the frame nor for its encoding
	if ( re.CaptureFrameAsync && re.CaptureFrameAsync( afd.mp4 ? 1 : AVI_LINE_PADDING,
		afd.motionJpeg ? Com_Clampi( 1, 100, cl_aviMotionJpegQuality->integer ) : 0 ) ) {
		afd.framesInFlight++;
		CL_WriteCapturedFrames( qfalse );
		return;
	}

	// read at once, after the frames still in flight
	CL_WriteCapturedFrames( qtrue );
	if ( !afd.fileOpen ) {
		return;
	}
	size = CL_CaptureAVIFrame();
	if ( size < 0 ) {
		// the renderer had no memory for the motion JPEG frame (it said so)
		Com_Printf( S_COLOR_RED "video: couldn't capture the frame, ending the recording\n" );
		CL_CloseAVI();
		return;
	}
	// 0 when the frame couldn't be read (its command list is full): an
	// empty, dropped frame, and the recording goes on
	CL_WriteAVIVideoFrame( afd.frameBuffer, size );
}

/*
  ===============
  CL_CloseAVI

  Closes the AVI file and writes an index chunk
  ===============
*/
qboolean CL_CloseAVI( void )
{
	// AVI file isn't open
	if( !afd.fileOpen )
		return qfalse;

	// the frames still being read back go in first, unless writing one of
	// them is what stops the recording
	if( !afd.closing )
	{
		afd.closing = qtrue;
		CL_WriteCapturedFrames( qtrue );
		afd.closing = qfalse;

		// a failed write closed it meanwhile
		if( !afd.fileOpen )
			return qfalse;
	}

	CL_EndAVIRecording( );

	if ( afd.mp4 ) {
		return CL_CloseMP4();
	}

	return CL_FinishAVIFile( );
}

/*
  ===============
  CL_EndAVIRecording

  The recording is over: its buffer goes, and any frame still in flight
  ===============
*/
static void CL_EndAVIRecording( void )
{
	afd.fileOpen = qfalse;

	if( re.DiscardCapturedFrames )
		re.DiscardCapturedFrames();

	CL_FreeVideoFrameBuffer();
	// the renderer's motion JPEG capture buffer, as big as a frame
	if ( re.FreeCaptureBuffers ) {
		re.FreeCaptureBuffers();
	}
}

/*
  ===============
  CL_FinishAVIFile

  The index goes at the end of the file and the real header at its start
  ===============
*/
static qboolean CL_FinishAVIFile( void )
{
	int indexRemainder;
	int indexSize = afd.numIndices * 16;
	const char *idxFileName = CL_AVIIndexFileName( afd.fileName );

	FS_Seek( afd.idxF, 4, FS_SEEK_SET );
	bufIndex = 0;
	WRITE_4BYTES( indexSize );
	SafeFS_Write( buffer, bufIndex, afd.idxF );
	FS_FCloseFile( afd.idxF );

	// Write index

	// Open the temp index file
	if( ( indexSize = FS_FOpenFileRead( idxFileName,
				&afd.idxF, qtrue ) ) <= 0 )
	{
		FS_FCloseFile( afd.f );
		return qfalse;
	}

	indexRemainder = indexSize;

	// Append index to end of avi file
	while( indexRemainder > MAX_AVI_BUFFER )
	{
		FS_Read( buffer, MAX_AVI_BUFFER, afd.idxF );
		SafeFS_Write( buffer, MAX_AVI_BUFFER, afd.f );
		afd.fileSize += MAX_AVI_BUFFER;
		indexRemainder -= MAX_AVI_BUFFER;
	}
	FS_Read( buffer, indexRemainder, afd.idxF );
	SafeFS_Write( buffer, indexRemainder, afd.f );
	afd.fileSize += indexRemainder;
	FS_FCloseFile( afd.idxF );

	// Remove temp index file
	FS_HomeRemove( idxFileName );

	// Write the real header
	FS_Seek( afd.f, 0, FS_SEEK_SET );
	CL_WriteAVIHeader( );

	bufIndex = 4;
	WRITE_4BYTES( afd.fileSize - 8 ); // "RIFF" size

	bufIndex = afd.moviOffset + 4;    // Skip "LIST"
	WRITE_4BYTES( afd.moviSize );

	SafeFS_Write( buffer, bufIndex, afd.f );

	FS_FCloseFile( afd.f );

	Com_DPrintf( "Wrote %d:%d frames to %s\n", afd.numVideoFrames, afd.numAudioFrames, afd.fileName );

	return qtrue;
}

/*
  ===============
  CL_VideoRecording
  ===============
*/
qboolean CL_VideoRecording( void )
{
	return afd.fileOpen;
}
