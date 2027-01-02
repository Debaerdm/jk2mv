// test_tr_shadowcube.cpp - the shadow maps of r_dlightShadows: where a point
// is in them, which sides a box is drawn in, which lights get one
//
// Links the real engine source (src/renderer/tr_shadowcube.cpp), which has
// no engine dependency.

#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <random>
#include <set>
#include <utility>
#include <vector>
#include "renderer/tr_shadowcube.h"

namespace {

const int kSize = 512;

// what shadowCoords() of the fragment program does (tr_lightpass.cpp)
struct Texel {
	int		side;
	float	u, v;		// in the square, 0 to 1
	float	depth;
};

Texel Find( const float p[3] ) {
	const float	a[3] = { std::fabs( p[0] ), std::fabs( p[1] ), std::fabs( p[2] ) };
	const float	m = std::max( a[0], std::max( a[1], a[2] ) );
	const int	axis = a[0] >= m ? 0 : a[1] >= m ? 1 : 2;
	const float	u = axis == 0 ? p[1] : p[0], v = axis == 2 ? p[1] : p[2];
	const float	width = R_ShadowHalfWidth( kSize ) / m;
	const float	range = SHADOW_FAR / ( SHADOW_FAR - SHADOW_NEAR );

	return { 2 * axis + ( p[axis] < 0.0f ), 0.5f + u * width, 0.5f + v * width, range - range * SHADOW_NEAR / m };
}

// through the matrix, as the map is drawn. False behind the side.
bool Project( int side, const float p[3], float out[3] ) {
	float	matrix[16], clip[4];

	R_ShadowMatrix( side, kSize, matrix );
	for ( int i = 0; i < 4; i++ ) {
		clip[i] = matrix[i] * p[0] + matrix[4 + i] * p[1] + matrix[8 + i] * p[2] + matrix[12 + i];
	}
	for ( int i = 0; i < 3; i++ ) {
		out[i] = 0.5f + 0.5f * clip[i] / clip[3];
	}
	return clip[3] > 0.0f;
}

} // namespace

TEST( ShadowCube, TheProgramFindsWhereTheMatrixDraws ) {
	std::mt19937							random( 1 );
	std::uniform_real_distribution<float>	at( -400.0f, 400.0f );

	for ( int i = 0; i < 20000; i++ ) {
		const float	p[3] = { at( random ), at( random ), at( random ) };
		const Texel	texel = Find( p );
		float		drawn[3];

		ASSERT_TRUE( Project( texel.side, p, drawn ) );
		EXPECT_NEAR( texel.u, drawn[0], 1e-5f );
		EXPECT_NEAR( texel.v, drawn[1], 1e-5f );
		EXPECT_NEAR( texel.depth, drawn[2], 1e-5f );
	}
}

// the filter of a point at the edge of a side reads texels next to it
TEST( ShadowCube, KeepsAMarginAroundEachSide ) {
	const float	corner[3] = { 100.0f, 100.0f, -100.0f };
	float		drawn[3];

	for ( int side : { 0, 2, 5 } ) {
		ASSERT_TRUE( Project( side, corner, drawn ) );
		for ( int i = 0; i < 2; i++ ) {
			EXPECT_NEAR( std::min( drawn[i], 1.0f - drawn[i] ) * kSize, SHADOW_MARGIN, 0.01f );
		}
	}
}

TEST( ShadowCube, DepthGoesFromTheNearestToTheFarthest ) {
	for ( int side = 0; side < SHADOW_SIDES; side++ ) {
		float p[3] = { 0, 0, 0 }, drawn[3];

		p[side >> 1] = ( side & 1 ) ? -SHADOW_NEAR : SHADOW_NEAR;
		ASSERT_TRUE( Project( side, p, drawn ) );
		EXPECT_NEAR( drawn[2], 0.0f, 1e-6f );
		p[side >> 1] *= SHADOW_FAR / SHADOW_NEAR;
		ASSERT_TRUE( Project( side, p, drawn ) );
		EXPECT_NEAR( drawn[2], 1.0f, 1e-6f );
		p[side >> 1] *= -1.0f;
		EXPECT_FALSE( Project( side, p, drawn ) );
	}
}

TEST( ShadowCube, EverySquareIsInTheTextureAndUsedOnce ) {
	for ( int lights = 1; lights <= SHADOW_MAX_LIGHTS; lights++ ) {
		std::set<std::pair<int, int>> used;

		for ( int slot = 0; slot < lights; slot++ ) {
			for ( int side = 0; side < SHADOW_SIDES; side++ ) {
				int column, row;

				R_ShadowSquare( slot, side, &column, &row );
				EXPECT_GE( column, 0 );
				EXPECT_LT( column, SHADOW_COLUMNS );
				EXPECT_GE( row, 0 );
				EXPECT_LT( row, SHADOW_ROWS( lights ) );
				EXPECT_TRUE( used.insert( { column, row } ).second );
			}
		}
	}
}

// with the margin: the filter of the points next to a side reads it
TEST( ShadowCube, BoxesAreDrawnInEverySideThatShowsThem ) {
	std::mt19937							random( 4 );
	std::uniform_real_distribution<float>	at( -100.0f, 100.0f ), size( 0.0f, 60.0f ), part( 0.0f, 1.0f );

	for ( int i = 0; i < 5000; i++ ) {
		float	mins[3], maxs[3];

		for ( int j = 0; j < 3; j++ ) {
			mins[j] = at( random );
			maxs[j] = mins[j] + size( random );
		}
		const int sides = R_ShadowBoxSides( mins, maxs, kSize );

		for ( int k = 0; k < 40; k++ ) {
			float p[3];

			for ( int j = 0; j < 3; j++ ) {
				p[j] = mins[j] + ( maxs[j] - mins[j] ) * part( random );
			}
			for ( int side = 0; side < SHADOW_SIDES; side++ ) {
				float drawn[3];

				if ( Project( side, p, drawn ) && drawn[0] > 1e-4f && drawn[0] < 1.0f - 1e-4f &&
					drawn[1] > 1e-4f && drawn[1] < 1.0f - 1e-4f ) {
					EXPECT_TRUE( sides & ( 1 << side ) ) << "side " << side << " at " << p[0] << " " << p[1] << " " << p[2];
				}
			}
		}
	}
}

TEST( ShadowCube, SmallBoxesAreDrawnInOneSide ) {
	for ( int side = 0; side < SHADOW_SIDES; side++ ) {
		float	mins[3] = { -5.0f, -5.0f, -5.0f }, maxs[3] = { 5.0f, 5.0f, 5.0f };
		const float	away = ( side & 1 ) ? -40.0f : 40.0f;

		mins[side >> 1] += away;
		maxs[side >> 1] += away;
		EXPECT_EQ( R_ShadowBoxSides( mins, maxs, kSize ), 1 << side );
	}
}

TEST( ShadowCube, ABoxAroundTheLightIsInEverySide ) {
	const float	mins[3] = { -1.0f, -30.0f, -2.0f }, maxs[3] = { 30.0f, 1.0f, 50.0f };

	EXPECT_EQ( R_ShadowBoxSides( mins, maxs, kSize ), ( 1 << SHADOW_SIDES ) - 1 );
}

// a wall is wide enough to cross all the planes of the side away from it
TEST( ShadowCube, AWallIsNotInTheSideBehindTheLight ) {
	const float	mins[3] = { 20.0f, -500.0f, -500.0f }, maxs[3] = { 21.0f, 500.0f, 500.0f };

	EXPECT_EQ( R_ShadowBoxSides( mins, maxs, kSize ), ( ( 1 << SHADOW_SIDES ) - 1 ) & ~2 );
}

TEST( ShadowCube, LightsWithTheBestScoresGetASlot ) {
	const float	scores[6] = { 0.5f, 3.0f, 0.0f, 9.0f, 1.0f, -2.0f };
	int			slots[6];
	float		strengths[6];

	EXPECT_EQ( R_PickShadowLights( scores, 6, 2, slots, strengths ), 2 );
	EXPECT_EQ( slots[3], 0 );
	EXPECT_EQ( slots[1], 1 );
	for ( int i : { 0, 2, 4, 5 } ) {
		EXPECT_EQ( slots[i], -1 );
		EXPECT_EQ( strengths[i], 0.0f );
	}

	// room for all: none for a light that lights nothing in view
	EXPECT_EQ( R_PickShadowLights( scores, 6, 8, slots, strengths ), 4 );
	EXPECT_EQ( slots[2], -1 );
	EXPECT_EQ( slots[5], -1 );
	for ( int i : { 0, 1, 3, 4 } ) {
		EXPECT_EQ( strengths[i], 1.0f );
	}
	EXPECT_EQ( R_PickShadowLights( scores, 6, 0, slots, strengths ), 0 );
	EXPECT_EQ( R_PickShadowLights( scores, 0, 4, slots, strengths ), 0 );
}

// two lights trade places: neither shadow appears or goes at once
TEST( ShadowCube, ShadowsFadeBeforeTheyChangeLights ) {
	float last[2] = { 1.0f, 0.0f };

	for ( float other = 0.5f; other < 2.0f; other += 0.001f ) {
		const float	scores[2] = { 1.0f, other };
		int			slots[2];
		float		strengths[2];

		ASSERT_EQ( R_PickShadowLights( scores, 2, 1, slots, strengths ), 1 );
		for ( int i = 0; i < 2; i++ ) {
			EXPECT_NEAR( strengths[i], last[i], 0.02f ) << other;
			EXPECT_GE( strengths[i], 0.0f );
			EXPECT_LE( strengths[i], 1.0f );
			last[i] = strengths[i];
		}
	}
	EXPECT_EQ( last[0], 0.0f );
	EXPECT_EQ( last[1], 1.0f );
}
