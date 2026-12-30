// tr_capturering.cpp -- bookkeeping of the frames read back in the background
// (see tr_capturering.h)

#include "tr_capturering.h"

#include <string.h>

void CaptureRing_Clear( captureRing_t *ring ) {
	memset( ring, 0, sizeof( *ring ) );
}

int CaptureRing_Start( captureRing_t *ring, int kind, int frame ) {
	for ( int i = 0; i < CAPTURE_SLOTS; i++ ) {
		captureSlot_t *s = &ring->slots[i];

		if ( s->state == CAPTURE_FREE ) {
			s->state = CAPTURE_QUEUED;
			s->kind = kind;
			s->sequence = ring->sequence++;
			s->frame = frame;
			return i;
		}
	}
	return -1;
}

void CaptureRing_Reading( captureRing_t *ring, int slot ) {
	if ( slot >= 0 && slot < CAPTURE_SLOTS && ring->slots[slot].state == CAPTURE_QUEUED ) {
		ring->slots[slot].state = CAPTURE_READING;
	}
}

void CaptureRing_Release( captureRing_t *ring, int slot ) {
	if ( slot >= 0 && slot < CAPTURE_SLOTS ) {
		ring->slots[slot].state = CAPTURE_FREE;
	}
}

int CaptureRing_Count( const captureRing_t *ring, int kind ) {
	int count = 0;

	for ( int i = 0; i < CAPTURE_SLOTS; i++ ) {
		if ( ring->slots[i].state != CAPTURE_FREE && ring->slots[i].kind == kind ) {
			count++;
		}
	}
	return count;
}

int CaptureRing_Oldest( const captureRing_t *ring, int kind ) {
	int oldest = -1;

	for ( int i = 0; i < CAPTURE_SLOTS; i++ ) {
		const captureSlot_t *s = &ring->slots[i];

		if ( s->state == CAPTURE_FREE || s->kind != kind ) {
			continue;
		}
		// unsigned difference: still in order when the counter wraps
		if ( oldest < 0 || (int)( s->sequence - ring->slots[oldest].sequence ) < 0 ) {
			oldest = i;
		}
	}
	return oldest;
}

int CaptureRing_DueVideo( const captureRing_t *ring, int latency, int flush ) {
	if ( !flush && CaptureRing_Count( ring, CAPTURE_VIDEO ) <= latency ) {
		return -1;
	}
	return CaptureRing_Oldest( ring, CAPTURE_VIDEO );
}
