// test_tr_lightreach.cpp - the lights of r_dlightMode 2: which ones are the
// blade of a saber, and what they can reach
//
// Links the real engine source (src/renderer/tr_lightreach.cpp), which has
// no engine dependency.

#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <random>
#include "renderer/tr_lightreach.h"

namespace {

const float kOrigin[3] = { 100.0f, -50.0f, 30.0f };

lightShape_t Point( float radius, float reachScale ) {
	lightShape_t shape;
	R_LightShape( &shape, kOrigin, nullptr, nullptr, radius, reachScale );
	return shape;
}

lightShape_t Saber( const float start[3], const float blade[3], float radius = 80.0f, float reachScale = 3.0f ) {
	const float middle[3] = { start[0] + blade[0] / 2, start[1] + blade[1] / 2, start[2] + blade[2] / 2 };
	lightShape_t shape;
	R_LightShape( &shape, middle, start, blade, radius, reachScale );
	return shape;
}

float Distance( const float a[3], const float b[3] ) {
	return std::sqrt( ( a[0] - b[0] ) * ( a[0] - b[0] ) + ( a[1] - b[1] ) * ( a[1] - b[1] ) + ( a[2] - b[2] ) * ( a[2] - b[2] ) );
}

// from a point to the blade
float BladeDistance( const lightShape_t &s, const float p[3] ) {
	float ab = 0.0f, bb = 0.0f;
	for ( int i = 0; i < 3; i++ ) {
		ab += ( p[i] - s.start[i] ) * s.blade[i];
		bb += s.blade[i] * s.blade[i];
	}
	const float t = bb > 0.0f ? std::min( 1.0f, std::max( 0.0f, ab / bb ) ) : 0.0f;
	const float q[3] = { s.start[0] + t * s.blade[0], s.start[1] + t * s.blade[1], s.start[2] + t * s.blade[2] };
	return Distance( p, q );
}

} // namespace

TEST( LightReach, FindsTheBladeOfALight ) {
	const float starts[3][3] = { { 0, 0, 0 }, { 200, 0, 0 }, { 200, 1, 0 } };
	const float blades[3][3] = { { 40, 0, 0 }, { 0, 0, 40 }, { 0, 0, 40 } };
	const float first[3] = { 20, 0, 0 }, third[3] = { 200, 0.9f, 20 }, hilt[3] = { 0, 0, 0 };

	EXPECT_EQ( R_LightBladeIndex( first, starts, blades, 3 ), 0 );
	EXPECT_EQ( R_LightBladeIndex( third, starts, blades, 3 ), 2 );	// the closest of the two
	EXPECT_EQ( R_LightBladeIndex( hilt, starts, blades, 3 ), -1 );
	EXPECT_EQ( R_LightBladeIndex( first, starts, blades, 0 ), -1 );
}

// the game changes the radius of a saber's light at random every frame
TEST( LightReach, ASaberDoesNotFlicker ) {
	const float blade[3] = { 0, 24, 32 };		// 40 units
	const lightShape_t a = Saber( kOrigin, blade, 80.0f ), b = Saber( kOrigin, blade, 88.0f );

	EXPECT_FLOAT_EQ( a.reach, 240.0f );
	EXPECT_FLOAT_EQ( a.reach, b.reach );
	EXPECT_FLOAT_EQ( a.core, b.core );
}

TEST( LightReach, OtherLightsGrowLess ) {
	EXPECT_FLOAT_EQ( Point( 200.0f, 1.0f ).reach, 200.0f );
	EXPECT_FLOAT_EQ( Point( 200.0f, 3.0f ).reach, 300.0f );
	EXPECT_FLOAT_EQ( Point( 200.0f, 0.0f ).reach, 200.0f );
	EXPECT_FLOAT_EQ( Point( 200.0f, std::numeric_limits<float>::quiet_NaN() ).reach, 200.0f );
}

// a box or a sphere with a lit point is never left out
TEST( LightReach, NeverMissesALitPoint ) {
	std::mt19937 rng( 7 );
	std::uniform_real_distribution<float> at( -400.0f, 400.0f ), size( 0.0f, 150.0f ), part( 0.0f, 1.0f );
	int lit = 0, skipped = 0;

	for ( int n = 0; n < 100000; n++ ) {
		const float start[3] = { at( rng ) / 4, at( rng ) / 4, at( rng ) / 4 };
		const float blade[3] = { at( rng ) / 16, at( rng ) / 16, at( rng ) / 16 };
		const lightShape_t shape = Saber( start, blade );
		float mins[3], maxs[3], p[3], center[3];

		for ( int i = 0; i < 3; i++ ) {
			mins[i] = at( rng );
			maxs[i] = mins[i] + size( rng );
			p[i] = mins[i] + part( rng ) * ( maxs[i] - mins[i] );
			center[i] = ( mins[i] + maxs[i] ) / 2;
		}
		const bool box = R_LightTouchesBox( &shape, mins, maxs );
		if ( BladeDistance( shape, p ) < shape.reach * 0.999f ) {
			lit++;
			ASSERT_TRUE( box );
			ASSERT_TRUE( R_LightTouchesSphere( &shape, center, Distance( center, p ) ) );
		}
		skipped += !box;
	}
	EXPECT_GT( lit, 1000 );
	EXPECT_GT( skipped, 1000 );
}

TEST( LightReach, ABladeThroughAFloorLightsBothSides ) {
	const float up[3] = { 0, 0, 1 }, blade[3] = { 0, 0, 40 };
	const float above[3] = { 0, 0, 10 }, through[3] = { 0, 0, -20 }, below[3] = { 0, 0, -60 };
	lightShape_t s = Saber( above, blade );

	EXPECT_FALSE( R_LightBehindPlane( &s, up, 0.0f ) );
	s = Saber( through, blade );
	EXPECT_FALSE( R_LightBehindPlane( &s, up, 0.0f ) );
	s = Saber( below, blade );
	EXPECT_TRUE( R_LightBehindPlane( &s, up, 0.0f ) );
}

// a weapon to pick up is turned and drawn 1.5 times larger
TEST( LightReach, FollowsScaledEntities ) {
	const float axis[3][3] = { { 0, 1.5f, 0 }, { -1.5f, 0, 0 }, { 0, 0, 1.5f } };
	const float origin[3] = { 10, 20, 30 }, start[3] = { 70, 20, 30 }, blade[3] = { 0, 30, 0 };
	const lightShape_t shape = Saber( start, blade );
	lightShape_t local;

	R_LocalLightShape( &shape, origin, axis, &local );
	for ( int i = 0; i < 3; i++ ) {
		float back = origin[i], turned = 0.0f;
		for ( int j = 0; j < 3; j++ ) {
			back += axis[j][i] * local.start[j];
			turned += axis[j][i] * local.blade[j];
		}
		EXPECT_NEAR( back, start[i], 1e-4f );
		EXPECT_NEAR( turned, blade[i], 1e-4f );
	}
	EXPECT_NEAR( local.reach * 1.5f, shape.reach, 1e-3f );
	EXPECT_NEAR( local.core * 1.5f, shape.core, 1e-3f );
}

TEST( LightReach, BoundsHoldTheWholeBlade ) {
	const float start[3] = { 0, 0, 0 }, blade[3] = { -40, 0, 0 };
	const lightShape_t s = Saber( start, blade );
	float bounds[2][3] = { { 0, 0, 0 }, { 0, 0, 0 } };

	R_AddLightBounds( &s, bounds );
	EXPECT_FLOAT_EQ( bounds[0][0], -40.0f - s.reach );
	EXPECT_FLOAT_EQ( bounds[1][0], s.reach );
	EXPECT_FLOAT_EQ( bounds[1][2], s.reach );
}
