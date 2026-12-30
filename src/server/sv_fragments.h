// sv_fragments.h -- the rest of a fragmented message at the client's rate (SV-5)
//
// A message of 1300 bytes or more (a gamestate, a big snapshot, download
// blocks) leaves in fragments of up to 1300 bytes, and Netchan_Transmit sends
// the first one at once. With sv_fastFragments 1, the others leave as soon
// as the client's rate allows: from SV_SendClientMessages, and between
// server frames from SV_SendQueuedFragments, whose wait bounds the sleep of
// Com_Frame. With 0, SV_SendClientMessages sends at most one per server
// frame, as 1.04 servers do. The fragments themselves do not change, so
// every client reassembles them.
//
// Each packet holds the client's line for its message bytes plus
// FRAGMENT_RATE_OVERHEAD at the client's rate, as SV_RateMsec counts a
// whole message, and the next fragment, or the next message after the last
// fragment, waits until then.
//
// Needs only the netchan of qcommon.h (include it first), so
// tests/unit/test_sv_fragments.cpp links sv_fragments.cpp with the real
// net_chan.cpp.

#ifndef SV_FRAGMENTS_H
#define SV_FRAGMENTS_H

#include <stdint.h>

// what a packet costs on top of its message bytes, as in SV_RateMsec: our
// header, the IP header and some overhead
#define FRAGMENT_RATE_OVERHEAD		48

// a fragment sent up to this late still leaves the next one on schedule, so
// the millisecond wake-ups of the server loop do not slow the rate down;
// after a longer delay the schedule starts again from this much before now
#define FRAGMENT_RATE_SLACK_USEC	1000

typedef struct {
	int64_t		readyUsec;		// Sys_Microseconds() when the client's rate lets the next packet go
} fragmentPacer_t;

// microseconds a packet carrying 'bytes' of message holds a client at
// 'rate' bytes per second
int64_t SV_FragmentCostUsec( int bytes, int rate );

// call after Netchan_Transmit: when it sent the first fragment of a large
// message, the rate starts counting for the others
void SV_FragmentsStarted( const netchan_t *chan, fragmentPacer_t *pacer, int rate, int64_t now );

// sends the fragments of the channel's message that the rate allows at
// 'now'; returns the microseconds until the next one is due, or -1 when the
// whole message is sent
int64_t SV_SendDueFragments( netchan_t *chan, fragmentPacer_t *pacer, int rate, int64_t now );

// sends the fragments due at 'now', then tells whether the next message must
// wait: fragments remain, or the rate has not yet given the last one its time
qboolean SV_FragmentsHoldNextMessage( netchan_t *chan, fragmentPacer_t *pacer, int rate, int64_t now );

// the milliseconds to sleep for a fragment due in 'waitUsec', rounded up and
// at most a second
int SV_FragmentWaitMsec( int64_t waitUsec );

#endif // SV_FRAGMENTS_H
