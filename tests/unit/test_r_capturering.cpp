// test_r_capturering.cpp - order of the frames read back in the background
// (r_captureAsync)
//
// Links the real engine source (src/renderer/tr_capturering.cpp), which has
// no engine dependency. The recorder below drives the ring the way the
// renderer and the client do: each video frame is asked for, read by the
// back end at the end of its frame, and handed back to the video file when
// due; stopping the recording flushes the rest.

#include <gtest/gtest.h>
#include <climits>
#include <random>
#include <vector>
#include "renderer/tr_capturering.h"

namespace {

const int kScreenshot = 1;

struct Recorder {
	captureRing_t		ring;
	std::vector<int>	frameOfSlot = std::vector<int>( CAPTURE_SLOTS, -1 );
	std::vector<int>	written;	// video frames in the order they reached the file

	Recorder() { CaptureRing_Clear( &ring ); }

	// asks for the video frame, which the back end reads when the frame is
	// drawn; returns qfalse when the ring is full
	bool Capture( int frame ) {
		const int slot = CaptureRing_Start( &ring, CAPTURE_VIDEO, frame );
		if ( slot < 0 ) {
			return false;
		}
		frameOfSlot[slot] = frame;
		CaptureRing_Reading( &ring, slot );
		return true;
	}

	// what the client writes after asking for a frame, or when it stops
	int WriteDue( bool flush ) {
		int count = 0;
		for ( int slot; ( slot = CaptureRing_DueVideo( &ring, CAPTURE_LATENCY, flush ) ) >= 0; count++ ) {
			written.push_back( frameOfSlot[slot] );
			frameOfSlot[slot] = -1;
			CaptureRing_Release( &ring, slot );
		}
		return count;
	}
};

std::vector<int> Range( int first, int count ) {
	std::vector<int> frames;
	for ( int i = 0; i < count; i++ ) {
		frames.push_back( first + i );
	}
	return frames;
}

} // namespace

// each frame reaches the file once, in order, CAPTURE_LATENCY frames after it
// was drawn; stopping writes the last ones
TEST( CaptureRing, VideoFramesInOrderWithFixedLatency ) {
	Recorder rec;
	const int frames = 100;

	for ( int f = 0; f < frames; f++ ) {
		ASSERT_TRUE( rec.Capture( f ) );
		const int written = rec.WriteDue( false );
		// nothing for the first CAPTURE_LATENCY frames, then one per frame
		EXPECT_EQ( written, f < CAPTURE_LATENCY ? 0 : 1 ) << "frame " << f;
		if ( f >= CAPTURE_LATENCY ) {
			EXPECT_EQ( rec.written.back(), f - CAPTURE_LATENCY ) << "frame " << f;
		}
	}
	EXPECT_EQ( rec.WriteDue( true ), CAPTURE_LATENCY );
	EXPECT_EQ( rec.written, Range( 0, frames ) );
	EXPECT_EQ( CaptureRing_Count( &rec.ring, CAPTURE_VIDEO ), 0 );
}

// a recording shorter than the latency still gets all of its frames
TEST( CaptureRing, ShortRecordingsLoseNothing ) {
	for ( int frames = 0; frames <= CAPTURE_LATENCY + 1; frames++ ) {
		Recorder rec;

		for ( int f = 0; f < frames; f++ ) {
			ASSERT_TRUE( rec.Capture( f ) );
			rec.WriteDue( false );
		}
		rec.WriteDue( true );
		EXPECT_EQ( rec.written, Range( 0, frames ) ) << frames << " frames";
	}
}

// screenshots come and go in between (written by the renderer whenever their
// copy is done) without changing which video frame is due
TEST( CaptureRing, ScreenshotsLeaveTheVideoOrderAlone ) {
	Recorder			rec;
	std::mt19937		rng( 7 );
	std::vector<int>	shots;

	for ( int f = 0; f < 200; f++ ) {
		if ( rng() % 3 == 0 ) {
			const int slot = CaptureRing_Start( &rec.ring, kScreenshot, f );
			if ( slot >= 0 ) {
				CaptureRing_Reading( &rec.ring, slot );
				shots.push_back( slot );
			}
		}
		ASSERT_TRUE( rec.Capture( f ) ) << "frame " << f;
		rec.WriteDue( false );
		// screenshots finish in any order
		while ( !shots.empty() && rng() % 2 == 0 ) {
			const size_t i = rng() % shots.size();
			CaptureRing_Release( &rec.ring, shots[i] );
			shots.erase( shots.begin() + i );
		}
	}
	rec.WriteDue( true );
	EXPECT_EQ( rec.written, Range( 0, 200 ) );
}

// a video frame read without the ring (no slot, or the async readback turned
// off) goes in only after the frames still in flight: the client flushes
// them first
TEST( CaptureRing, ReadingAFrameAtOnceFlushesTheOthersFirst ) {
	Recorder rec;

	for ( int f = 0; f < 30; f++ ) {
		if ( f % 10 == 7 ) {
			rec.WriteDue( true );
			rec.written.push_back( f );		// read at once
			continue;
		}
		ASSERT_TRUE( rec.Capture( f ) );
		rec.WriteDue( false );
	}
	rec.WriteDue( true );
	EXPECT_EQ( rec.written, Range( 0, 30 ) );
}

// the frame being drawn when the recording stops was asked for, but the back
// end hasn't read it yet: it is still handed back, last
TEST( CaptureRing, FlushIncludesTheFrameNotReadYet ) {
	captureRing_t ring;

	CaptureRing_Clear( &ring );
	const int a = CaptureRing_Start( &ring, CAPTURE_VIDEO, 0 );
	CaptureRing_Reading( &ring, a );
	const int b = CaptureRing_Start( &ring, CAPTURE_VIDEO, 1 );		// still QUEUED

	EXPECT_EQ( CaptureRing_DueVideo( &ring, CAPTURE_LATENCY, 0 ), -1 );
	EXPECT_EQ( CaptureRing_DueVideo( &ring, CAPTURE_LATENCY, 1 ), a );
	CaptureRing_Release( &ring, a );
	EXPECT_EQ( CaptureRing_DueVideo( &ring, CAPTURE_LATENCY, 1 ), b );
	EXPECT_EQ( ring.slots[b].state, CAPTURE_QUEUED );
	CaptureRing_Release( &ring, b );
	EXPECT_EQ( CaptureRing_DueVideo( &ring, CAPTURE_LATENCY, 1 ), -1 );
}

TEST( CaptureRing, FullRingRefusesUntilASlotIsFree ) {
	captureRing_t	ring;
	int				slots[CAPTURE_SLOTS];

	CaptureRing_Clear( &ring );
	for ( int i = 0; i < CAPTURE_SLOTS; i++ ) {
		slots[i] = CaptureRing_Start( &ring, i % 2 ? kScreenshot : CAPTURE_VIDEO, 0 );
		ASSERT_GE( slots[i], 0 );
	}
	EXPECT_EQ( CaptureRing_Start( &ring, CAPTURE_VIDEO, 0 ), -1 );
	CaptureRing_Release( &ring, slots[3] );
	EXPECT_EQ( CaptureRing_Start( &ring, CAPTURE_VIDEO, 1 ), slots[3] );
}

// only QUEUED slots start being read; a released slot stays free
TEST( CaptureRing, StatesMoveForwardOnly ) {
	captureRing_t ring;

	CaptureRing_Clear( &ring );
	const int s = CaptureRing_Start( &ring, kScreenshot, 0 );
	EXPECT_EQ( ring.slots[s].state, CAPTURE_QUEUED );
	CaptureRing_Reading( &ring, s );
	EXPECT_EQ( ring.slots[s].state, CAPTURE_READING );
	CaptureRing_Release( &ring, s );
	CaptureRing_Reading( &ring, s );
	EXPECT_EQ( ring.slots[s].state, CAPTURE_FREE );
	CaptureRing_Reading( &ring, -1 );
	CaptureRing_Reading( &ring, CAPTURE_SLOTS );
	CaptureRing_Release( &ring, CAPTURE_SLOTS );
}

// the request counter wrapping around keeps the order
TEST( CaptureRing, OrderSurvivesTheCounterWrapping ) {
	Recorder rec;

	rec.ring.sequence = UINT_MAX - 3;
	for ( int f = 0; f < 12; f++ ) {
		ASSERT_TRUE( rec.Capture( f ) );
		rec.WriteDue( false );
	}
	rec.WriteDue( true );
	EXPECT_EQ( rec.written, Range( 0, 12 ) );
}
