/*
Preloaded by client_smoke.py: malloc fails for the sizes between
FAIL_MALLOC_MIN and FAIL_MALLOC_MAX bytes, like a 32 bit process that can't
find room for a capture buffer as big as the frame. Says on stderr who was
refused: the game, or a library it uses. glibc only.
*/

#define _GNU_SOURCE

#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

extern void *__libc_malloc( size_t size );

static size_t	failMin, failMax;
static int		initialized;

static size_t EnvSize( const char *name ) {
	const char	*value = getenv( name );

	return value ? (size_t)strtoull( value, NULL, 10 ) : 0;
}

static void Refused( size_t size, void *caller ) {
	char	line[512];
	Dl_info	info;
	int		len;

	if ( !dladdr( caller, &info ) || !info.dli_fname ) {
		info.dli_fname = "?";
		info.dli_fbase = NULL;
	}
	len = snprintf( line, sizeof( line ), "fail_malloc: %zu bytes refused to %s+0x%zx\n", size, info.dli_fname,
		(size_t)( (char *)caller - (char *)info.dli_fbase ) );
	if ( len > 0 && write( STDERR_FILENO, line, len < (int)sizeof( line ) ? (size_t)len : sizeof( line ) - 1 ) < 0 ) {
		// no stderr: the test does without
	}
}

void *malloc( size_t size ) {
	if ( !initialized ) {
		initialized = 1;
		failMin = EnvSize( "FAIL_MALLOC_MIN" );
		failMax = EnvSize( "FAIL_MALLOC_MAX" );
	}
	if ( failMin && size >= failMin && size <= failMax ) {
		Refused( size, __builtin_return_address( 0 ) );
		errno = ENOMEM;
		return NULL;
	}
	return __libc_malloc( size );
}
