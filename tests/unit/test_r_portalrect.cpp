// test_r_portalrect.cpp - where a mirror or portal surface is on the screen,
// the area the dynamic glow of its view keeps to
//
// Links the real engine source (src/renderer/tr_portalrect.cpp), which has
// no engine dependency. Surfaces are given in GL eye space (looking down -z)
// and projected like the renderer does: a 90 degree vertical field of view,
// near plane at 4.

#include <gtest/gtest.h>
#include <cmath>
#include <vector>
#include "renderer/tr_portalrect.h"

namespace {

const float kNear = 4.0f, kFar = 4096.0f;

struct Clip {
	std::vector<float>			coords;		// 4 per vertex
	std::vector<unsigned int>	indexes;
};

// GL perspective projection of eye space points
void Project( float x, float y, float z, float aspect, float out[4] ) {
	const float f = 1.0f / std::tan( 45.0f * 3.14159265f / 180.0f );

	out[0] = f / aspect * x;
	out[1] = f * y;
	out[2] = ( kFar + kNear ) / ( kNear - kFar ) * z + 2.0f * kFar * kNear / ( kNear - kFar );
	out[3] = -z;
}

// a quad of two triangles from four corners in eye space
Clip Quad( const float corners[4][3], float aspect ) {
	Clip c;

	for ( int i = 0; i < 4; i++ ) {
		float v[4];

		Project( corners[i][0], corners[i][1], corners[i][2], aspect, v );
		c.coords.insert( c.coords.end(), v, v + 4 );
	}
	c.indexes = { 0, 1, 2, 0, 2, 3 };
	return c;
}

bool Rect( const Clip &c, const int viewport[4], int rect[4] ) {
	return R_PortalScreenRect( reinterpret_cast<const float (*)[4]>( c.coords.data() ), (int)c.coords.size() / 4,
		c.indexes.data(), (int)c.indexes.size(), viewport, rect );
}

} // namespace

// a wall mirror in front of the viewer: its projection, a margin around it
TEST( PortalRect, SurfaceInFrontProjects ) {
	const int	viewport[4] = { 0, 0, 640, 480 };
	const float	wall[4][3] = { { -10, -10, -100 }, { 10, -10, -100 }, { 10, 10, -100 }, { -10, 10, -100 } };
	int			rect[4];

	ASSERT_TRUE( Rect( Quad( wall, 640.0f / 480.0f ), viewport, rect ) );
	// x: +-10 * 0.75 / 100 of the half width around 320, y: +-0.1 of the half
	// height around 240; within a pixel of rounding
	EXPECT_NEAR( rect[0], 296 - PORTALRECT_MARGIN, 1 );
	EXPECT_NEAR( rect[1], 216 - PORTALRECT_MARGIN, 1 );
	EXPECT_NEAR( rect[0] + rect[2], 344 + PORTALRECT_MARGIN, 1 );
	EXPECT_NEAR( rect[1] + rect[3], 264 + PORTALRECT_MARGIN, 1 );
}

// a floor mirror running under and behind the viewer: what is in front of the
// near plane covers the screen from the bottom up to its far edge
TEST( PortalRect, FloorBehindTheViewerIsCutByTheNearPlane ) {
	const int	viewport[4] = { 0, 0, 640, 480 };
	const float	floor[4][3] = { { -1000, -32, 100 }, { 1000, -32, 100 }, { 1000, -32, -1000 }, { -1000, -32, -1000 } };
	int			rect[4];

	ASSERT_TRUE( Rect( Quad( floor, 640.0f / 480.0f ), viewport, rect ) );
	EXPECT_EQ( rect[0], 0 );
	EXPECT_EQ( rect[1], 0 );
	EXPECT_EQ( rect[2], 640 );
	// the far edge: y = -32 / 1000 of the half height under the middle
	EXPECT_NEAR( rect[3], 233 + PORTALRECT_MARGIN, 1 );
}

TEST( PortalRect, SurfaceBehindTheViewerIsNowhere ) {
	const int	viewport[4] = { 0, 0, 640, 480 };
	const float	behind[4][3] = { { -10, -10, 50 }, { 10, -10, 50 }, { 10, 10, 50 }, { -10, 10, 50 } };
	int			rect[4];

	EXPECT_FALSE( Rect( Quad( behind, 640.0f / 480.0f ), viewport, rect ) );
}

// half of it past the left edge: cut at the edge
TEST( PortalRect, KeptWithinTheViewport ) {
	const int	viewport[4] = { 100, 50, 400, 300 };
	const float	wall[4][3] = { { -500, -10, -100 }, { 10, -10, -100 }, { 10, 10, -100 }, { -500, 10, -100 } };
	int			rect[4];

	ASSERT_TRUE( Rect( Quad( wall, 400.0f / 300.0f ), viewport, rect ) );
	EXPECT_EQ( rect[0], 100 );
	EXPECT_GE( rect[1], 50 );
	EXPECT_LE( rect[0] + rect[2], 100 + 400 );
	EXPECT_LE( rect[1] + rect[3], 50 + 300 );
	// its right edge: x = 10 * 0.75 / 100 of the half width right of the middle
	EXPECT_NEAR( rect[0] + rect[2], 315 + PORTALRECT_MARGIN, 1 );
}

// the rectangle always contains every pixel of the surface in front of the
// viewer: random triangles, some crossing the near plane
TEST( PortalRect, ContainsEveryVisiblePoint ) {
	const int	viewport[4] = { 0, 0, 800, 600 };
	const float	aspect = 800.0f / 600.0f;
	unsigned	seed = 12345;
	auto		rnd = [&seed]( float lo, float hi ) {
		seed = seed * 1103515245u + 12345u;
		return lo + ( hi - lo ) * ( ( seed >> 8 ) & 0xffff ) / 65535.0f;
	};

	for ( int n = 0; n < 500; n++ ) {
		float	corners[3][3];
		Clip	c;

		for ( int i = 0; i < 3; i++ ) {
			corners[i][0] = rnd( -300, 300 );
			corners[i][1] = rnd( -300, 300 );
			corners[i][2] = rnd( -400, 60 );
			float v[4];
			Project( corners[i][0], corners[i][1], corners[i][2], aspect, v );
			c.coords.insert( c.coords.end(), v, v + 4 );
		}
		c.indexes = { 0, 1, 2 };

		int rect[4];
		const bool any = Rect( c, viewport, rect );

		// points of the triangle in front of the near plane, in the viewport
		for ( int s = 0; s < 200; s++ ) {
			float a = rnd( 0, 1 ), b = rnd( 0, 1 );
			if ( a + b > 1.0f ) {
				a = 1.0f - a;
				b = 1.0f - b;
			}
			float p[3];
			for ( int k = 0; k < 3; k++ ) {
				p[k] = corners[0][k] + a * ( corners[1][k] - corners[0][k] ) + b * ( corners[2][k] - corners[0][k] );
			}
			if ( p[2] > -kNear ) {
				continue;
			}
			float v[4];
			Project( p[0], p[1], p[2], aspect, v );
			const float x = ( v[0] / v[3] + 1.0f ) * 0.5f * viewport[2];
			const float y = ( v[1] / v[3] + 1.0f ) * 0.5f * viewport[3];
			if ( x < 0 || x >= viewport[2] || y < 0 || y >= viewport[3] ) {
				continue;
			}
			ASSERT_TRUE( any ) << "triangle " << n;
			EXPECT_GE( x, rect[0] ) << "triangle " << n;
			EXPECT_GE( y, rect[1] ) << "triangle " << n;
			EXPECT_LE( x, rect[0] + rect[2] ) << "triangle " << n;
			EXPECT_LE( y, rect[1] + rect[3] ) << "triangle " << n;
		}
	}
}

TEST( PortalRect, BadIndexesAreSkipped ) {
	const int			viewport[4] = { 0, 0, 640, 480 };
	const float			wall[4][3] = { { -10, -10, -100 }, { 10, -10, -100 }, { 10, 10, -100 }, { -10, 10, -100 } };
	Clip				c = Quad( wall, 640.0f / 480.0f );
	int					rect[4];

	c.indexes = { 0, 1, 7 };
	EXPECT_FALSE( Rect( c, viewport, rect ) );
	c.indexes = { 0, 1 };
	EXPECT_FALSE( Rect( c, viewport, rect ) );
}
