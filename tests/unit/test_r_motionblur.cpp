// test_r_motionblur.cpp - weight of each view in the motion blur of r_motionBlur
//
// Links the real engine source (src/renderer/tr_motionblur.cpp), which has
// no engine dependency.

#include <gtest/gtest.h>
#include <climits>
#include <cmath>
#include <limits>
#include <vector>
#include "renderer/tr_motionblur.h"

namespace {

const float kTau = 16.0f;

motionBlurView_t View( int time, double clock = 0.0, float fraction = 0.0f ) {
	motionBlurView_t v;

	v.time = time;
	v.fraction = fraction;
	v.clock = clock;
	v.origin[0] = 100.0f;
	v.origin[1] = -50.0f;
	v.origin[2] = 64.0f;
	v.forward[0] = 1.0f;
	v.forward[1] = 0.0f;
	v.forward[2] = 0.0f;
	v.x = 0;
	v.y = 0;
	v.width = 640;
	v.height = 480;
	return v;
}

float Weight( motionBlurHistory_t *history, const motionBlurView_t &view, float tau = kTau ) {
	return R_MotionBlurWeight( history, &view, tau );
}

// Game times of the frames of a video at fps frames per second over
// duration milliseconds, stepped in whole milliseconds as the client does
// (60 fps: 17, 16, 17...), from time 1000.
std::vector<int> FrameTimes( int fps, int duration ) {
	std::vector<int> times;

	for ( int k = 0; ; k++ ) {
		const int t = (int)std::floor( k * 1000.0 / fps + 0.5 );

		if ( t > duration ) {
			break;
		}
		times.push_back( 1000 + t );
	}
	return times;
}

// Runs the blend over the frames and returns each frame's share of the
// final image: the weight it went in with, times what every later frame
// left of it.
std::vector<double> Shares( const std::vector<int> &times, float tau ) {
	motionBlurHistory_t	history = {};
	std::vector<double>	shares;

	for ( size_t i = 0; i < times.size(); i++ ) {
		const double w = Weight( &history, View( times[i] ), tau );

		for ( size_t j = 0; j < shares.size(); j++ ) {
			shares[j] *= 1.0 - w;
		}
		shares.push_back( w );
	}
	return shares;
}

} // namespace

TEST( MotionBlurTime, ClampsToItsRange ) {
	EXPECT_EQ( R_MotionBlurTime( 16.0f ), 16.0f );
	EXPECT_EQ( R_MotionBlurTime( 2.5f ), 2.5f );
	EXPECT_EQ( R_MotionBlurTime( 0.0f ), MOTIONBLUR_TIME_MIN );
	EXPECT_EQ( R_MotionBlurTime( -20.0f ), MOTIONBLUR_TIME_MIN );
	EXPECT_EQ( R_MotionBlurTime( 1000.0f ), MOTIONBLUR_TIME_MAX );
	EXPECT_EQ( R_MotionBlurTime( std::numeric_limits<float>::infinity() ), MOTIONBLUR_TIME_MAX );
	EXPECT_EQ( R_MotionBlurTime( std::numeric_limits<float>::quiet_NaN() ), MOTIONBLUR_TIME_MIN );
}

TEST( MotionBlurWeight, FirstViewIsAlone ) {
	motionBlurHistory_t history = {};

	EXPECT_EQ( Weight( &history, View( 5000 ) ), 1.0f );
	EXPECT_NEAR( Weight( &history, View( 5008 ) ), 1.0 - std::exp( -8.0 / kTau ), 1e-6 );
	EXPECT_NEAR( Weight( &history, View( 5012 ) ), 1.0 - std::exp( -4.0 / kTau ), 1e-6 );
}

// The point of weighting by time: the frames at least some age old hold
// exp(-age / time constant) of the image at any frame rate, so the trail
// lasts as long. Frame times are whole milliseconds (60 fps steps by 16 and
// 17), so the ages are those of actual frames.
TEST( MotionBlurWeight, TrailLastsAsLongAtAnyFrameRate ) {
	const int fpsList[] = { 20, 30, 60, 125, 250, 333, 1000 };

	for ( size_t f = 0; f < sizeof( fpsList ) / sizeof( fpsList[0] ); f++ ) {
		const int					fps = fpsList[f];
		const std::vector<int>		times = FrameTimes( fps, 600 );
		const std::vector<double>	shares = Shares( times, kTau );
		const int					now = times.back();
		double						older = 0.0;

		for ( size_t k = 0; k + 1 < times.size(); k++ ) {
			older += shares[k];		// frames 0 to k, the ones at least now - times[k] old
			EXPECT_NEAR( older, std::exp( -( now - times[k] ) / kTau ), 2e-5 )
				<< fps << " fps, age " << now - times[k];
		}

		// all of it adds up to the image: nothing is lost or created
		EXPECT_NEAR( older + shares.back(), 1.0, 1e-9 ) << fps << " fps";
	}
}

// what's left of the image of a given time after a while is the same for
// any steps that cover that while
TEST( MotionBlurWeight, FadeDependsOnTimeOnly ) {
	const int stepsList[][6] = {
		{ 48, 0, 0, 0, 0, 0 },
		{ 16, 16, 16, 0, 0, 0 },
		{ 4, 20, 8, 16, 0, 0 },
		{ 1, 2, 3, 12, 15, 15 },
	};

	for ( size_t s = 0; s < sizeof( stepsList ) / sizeof( stepsList[0] ); s++ ) {
		motionBlurHistory_t	history = {};
		int					time = 200;
		double				left = 1.0;

		Weight( &history, View( time ) );
		for ( int i = 0; i < 6 && stepsList[s][i]; i++ ) {
			time += stepsList[s][i];
			left *= 1.0 - Weight( &history, View( time ) );
		}
		EXPECT_NEAR( left, std::exp( -48.0 / kTau ), 1e-6 ) << "steps " << s;
	}
}

TEST( MotionBlurWeight, LongerTimeConstantLongerTrail ) {
	motionBlurHistory_t a = {}, b = {};

	Weight( &a, View( 0 ), 8.0f );
	Weight( &b, View( 0 ), 40.0f );
	EXPECT_GT( Weight( &a, View( 8 ), 8.0f ), Weight( &b, View( 8 ), 40.0f ) );
}

// Slow motion: the engine's time steps by 0 or 1 millisecond, the fraction
// tells the rest. The trail is the one of normal speed, in game time, and
// doesn't depend on how long the frames took to draw: a video of it is the
// same each time it is recorded.
TEST( MotionBlurWeight, SlowMotionFollowsTheGameTime ) {
	const float steps[] = { 0.05f, 0.4f, 0.8333333f };	// 1 and 8 ms frames at timescale 0.05, 60 fps video

	for ( size_t s = 0; s < sizeof( steps ) / sizeof( steps[0] ); s++ ) {
		motionBlurHistory_t	history = {};
		const int			frames = (int)( 48.0f / steps[s] + 0.5f );
		double				left = 1.0, clock = 0.0;

		Weight( &history, View( 700 ) );
		for ( int i = 1; i <= frames; i++ ) {
			const double	time = (double)steps[s] * i;
			const int		msec = (int)std::floor( time );

			clock += 3.0 + i % 5;		// how long the frame took: must not matter
			const float w = Weight( &history, View( 700 + msec, clock, (float)( time - msec ) ) );
			EXPECT_NEAR( w, 1.0 - std::exp( -steps[s] / kTau ), 1e-6 ) << steps[s] << " ms, frame " << i;
			left *= 1.0 - w;
		}
		EXPECT_NEAR( left, std::exp( -(double)steps[s] * frames / kTau ), 1e-3 ) << steps[s] << " ms";
	}
}

// a paused demo: the game time stands still, the clock (real time, or the
// video's) sets the pace, so a camera moved in photomode blurs, and a still
// one settles. In slow motion the game can stop between two milliseconds.
TEST( MotionBlurWeight, PausedGameUsesTheClock ) {
	const float fractions[] = { 0.0f, 0.35f };

	for ( size_t f = 0; f < sizeof( fractions ) / sizeof( fractions[0] ); f++ ) {
		const float			fraction = fractions[f];
		motionBlurHistory_t	history = {};

		Weight( &history, View( 3000, 100.0, fraction ) );
		EXPECT_NEAR( Weight( &history, View( 3000, 116.5, fraction ) ), 1.0 - std::exp( -16.5 / kTau ), 1e-6 );
		// two views at the same time: the second adds nothing
		EXPECT_EQ( Weight( &history, View( 3000, 116.5, fraction ) ), 0.0f );
		// ten paused seconds: the paused image alone
		EXPECT_NEAR( Weight( &history, View( 3000, 10116.5, fraction ) ), 1.0, 1e-6 );
		// playing again: the game time again, whatever the clock did
		EXPECT_NEAR( Weight( &history, View( 3008, 99999.0, fraction ) ), 1.0 - std::exp( -8.0 / kTau ), 1e-6 );
	}
}

// a video starting in slow motion brings its own fraction: the frame between
// the two adds nothing or a little, the blend goes on
TEST( MotionBlurWeight, AnotherFractionIsNoCut ) {
	motionBlurHistory_t history = {};

	Weight( &history, View( 500, 10.0, 0.9f ) );
	EXPECT_EQ( Weight( &history, View( 500, 18.0, 0.2f ) ), 0.0f );
	EXPECT_NEAR( Weight( &history, View( 501, 26.0, 0.2f ) ), 1.0 - std::exp( -1.0 / kTau ), 1e-6 );
}

TEST( MotionBlurWeight, TimeGoingBackStartsOver ) {
	motionBlurHistory_t history = {};

	Weight( &history, View( 90000 ) );
	// new map, map_restart, demo played again
	EXPECT_EQ( Weight( &history, View( 0 ) ), 1.0f );
	EXPECT_NEAR( Weight( &history, View( 8 ) ), 1.0 - std::exp( -8.0 / kTau ), 1e-6 );
	// one millisecond back is already the game's doing
	EXPECT_EQ( Weight( &history, View( 7 ) ), 1.0f );
	// the clock going back while paused too
	Weight( &history, View( 8, 500.0 ) );
	EXPECT_EQ( Weight( &history, View( 8, 400.0 ) ), 1.0f );
}

TEST( MotionBlurWeight, TimeWrapIsNotUndefined ) {
	motionBlurHistory_t history = {};

	Weight( &history, View( INT_MAX - 3 ) );
	// the subtraction wraps: 8 ms later
	EXPECT_NEAR( Weight( &history, View( INT_MIN + 4 ) ), 1.0 - std::exp( -8.0 / kTau ), 1e-6 );
}

TEST( MotionBlurWeight, ViewElsewhereStartsOver ) {
	const int changes[][4] = {
		{ 1, 0, 640, 480 },
		{ 0, 1, 640, 480 },
		{ 0, 0, 639, 480 },
		{ 0, 0, 640, 360 },
	};

	for ( size_t c = 0; c < sizeof( changes ) / sizeof( changes[0] ); c++ ) {
		motionBlurHistory_t	history = {};
		motionBlurView_t	v = View( 100 );

		Weight( &history, v );
		v.time += 8;
		v.x = changes[c][0];
		v.y = changes[c][1];
		v.width = changes[c][2];
		v.height = changes[c][3];
		EXPECT_EQ( Weight( &history, v ), 1.0f ) << "change " << c;
		// and blends from there
		v.time += 8;
		EXPECT_LT( Weight( &history, v ), 1.0f ) << "change " << c;
	}
}

TEST( MotionBlurWeight, CutStartsOver ) {
	motionBlurHistory_t	history = {};
	motionBlurView_t	v = View( 100 );

	Weight( &history, v );
	// running, falling, the third person camera swinging: blended
	v.time += 16;
	v.origin[0] += 200.0f;
	EXPECT_LT( Weight( &history, v ), 1.0f );
	v.time += 16;
	v.origin[2] -= MOTIONBLUR_CUT_DISTANCE;
	EXPECT_LT( Weight( &history, v ), 1.0f );
	// teleporter, respawn, another player followed (283 units away)
	v.time += 16;
	v.origin[1] += 200.0f;
	v.origin[2] += 200.0f;
	EXPECT_EQ( Weight( &history, v ), 1.0f );
	v.time += 16;
	EXPECT_LT( Weight( &history, v ), 1.0f );
}

// another view from the same place (the free camera let go next to the
// player, a spectator switching to someone close): a cut past a quarter turn
// in one frame, more than anybody turns at 20 fps
TEST( MotionBlurWeight, AboutTurnStartsOver ) {
	const struct { float degrees; bool cut; } turns[] = {
		{ 5.0f, false }, { 45.0f, false }, { 89.0f, false }, { 91.0f, true }, { 180.0f, true },
	};

	for ( size_t t = 0; t < sizeof( turns ) / sizeof( turns[0] ); t++ ) {
		const float			angle = turns[t].degrees * 3.14159265f / 180.0f;
		motionBlurHistory_t	history = {};
		motionBlurView_t	v = View( 100 );

		Weight( &history, v );
		v.time += 16;
		v.forward[0] = std::cos( angle );
		v.forward[2] = std::sin( angle );
		EXPECT_EQ( Weight( &history, v ) == 1.0f, turns[t].cut ) << turns[t].degrees << " degrees";
	}
}

TEST( MotionBlurWeight, ResetStartsOver ) {
	motionBlurHistory_t history = {};

	Weight( &history, View( 100 ) );
	R_MotionBlurReset( &history );
	EXPECT_EQ( Weight( &history, View( 108 ) ), 1.0f );
	EXPECT_LT( Weight( &history, View( 116 ) ), 1.0f );
}

TEST( MotionBlurWeight, StaysInRange ) {
	motionBlurHistory_t	history = {};
	const float			taus[] = { 0.0f, -1.0f, 1.0f, 16.0f, 100.0f, 1e9f, std::numeric_limits<float>::quiet_NaN() };
	int					time = 0;

	for ( size_t t = 0; t < sizeof( taus ) / sizeof( taus[0] ); t++ ) {
		for ( int step = 0; step <= 5000; step = step * 3 + 1 ) {
			time += step;
			const float w = Weight( &history, View( time, time ), taus[t] );

			EXPECT_TRUE( w >= 0.0f && w <= 1.0f ) << "tau " << taus[t] << ", step " << step << ": " << w;
		}
	}
}
