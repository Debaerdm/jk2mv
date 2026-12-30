// sv_fragments.cpp -- the rest of a fragmented message at the client's rate (SV-5)
//
// See sv_fragments.h.

#include "../qcommon/q_shared.h"
#include "../qcommon/qcommon.h"
#include "sv_fragments.h"

/*
====================
SV_FragmentCostUsec
====================
*/
int64_t SV_FragmentCostUsec( int bytes, int rate ) {
	if ( bytes < 0 ) {
		bytes = 0;
	}
	if ( rate < 1 ) {
		rate = 1;
	}
	return ( (int64_t)bytes + FRAGMENT_RATE_OVERHEAD ) * 1000000 / rate;
}

/*
====================
SV_FragmentPacerSent

A packet with 'bytes' of message went out at 'now'. The client's line was
busy until readyUsec: a packet sent before that (only the first fragment of
a message can be, as Netchan_Transmit sends it at once) keeps the next one
behind it. A packet sent after that counts from when it was due, but from no
earlier than FRAGMENT_RATE_SLACK_USEC before now, so an idle line never lets
more than the slack's worth of bytes go early.
====================
*/
static void SV_FragmentPacerSent( fragmentPacer_t *pacer, int64_t now, int bytes, int rate ) {
	int64_t	start = pacer->readyUsec;

	if ( start < now - FRAGMENT_RATE_SLACK_USEC ) {
		start = now - FRAGMENT_RATE_SLACK_USEC;
	}
	pacer->readyUsec = start + SV_FragmentCostUsec( bytes, rate );
}

/*
====================
SV_FragmentsStarted
====================
*/
void SV_FragmentsStarted( const netchan_t *chan, fragmentPacer_t *pacer, int rate, int64_t now ) {
	// a message sent whole is paced by nextSnapshotTime, as before
	if ( chan->unsentFragments ) {
		SV_FragmentPacerSent( pacer, now, chan->unsentFragmentStart, rate );
	}
}

/*
====================
SV_SendDueFragments
====================
*/
int64_t SV_SendDueFragments( netchan_t *chan, fragmentPacer_t *pacer, int rate, int64_t now ) {
	while ( chan->unsentFragments ) {
		int		start;

		if ( now < pacer->readyUsec ) {
			return pacer->readyUsec - now;
		}

		start = chan->unsentFragmentStart;
		Netchan_TransmitNextFragment( chan );
		SV_FragmentPacerSent( pacer, now, chan->unsentFragmentStart - start, rate );
	}

	return -1;
}

/*
====================
SV_FragmentsHoldNextMessage
====================
*/
qboolean SV_FragmentsHoldNextMessage( netchan_t *chan, fragmentPacer_t *pacer, int rate, int64_t now ) {
	SV_SendDueFragments( chan, pacer, rate, now );

	return ( chan->unsentFragments || now < pacer->readyUsec ) ? qtrue : qfalse;
}

/*
====================
SV_FragmentWaitMsec
====================
*/
int SV_FragmentWaitMsec( int64_t waitUsec ) {
	if ( waitUsec <= 0 ) {
		return 0;
	}
	if ( waitUsec >= 1000000 ) {
		return 1000;
	}
	return (int)( ( waitUsec + 999 ) / 1000 );
}
