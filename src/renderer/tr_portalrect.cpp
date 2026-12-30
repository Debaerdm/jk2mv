// tr_portalrect.cpp -- where a mirror or portal surface is on the screen
// (see tr_portalrect.h)

#include "tr_portalrect.h"

#include <algorithm>
#include <cmath>

// signed distance to the GL near plane in clip space, z = -w: positive in front
static float NearDistance( const float *v ) {
	return v[2] + v[3];
}

bool R_PortalScreenRect( const float (*clip)[4], int numVertexes, const unsigned int *indexes, int numIndexes,
	const int viewport[4], int rect[4] ) {
	float	minX = 1.0f, minY = 1.0f, maxX = -1.0f, maxY = -1.0f;	// normalized device coordinates
	bool	any = false;

	for ( int t = 0; t + 2 < numIndexes; t += 3 ) {
		float	poly[4][4];		// a triangle cut by one plane has 4 corners at most
		int		n = 0;

		for ( int k = 0; k < 3; k++ ) {
			const unsigned int a = indexes[t + k], b = indexes[t + ( k + 1 ) % 3];

			if ( a >= (unsigned int)numVertexes || b >= (unsigned int)numVertexes ) {
				n = 0;
				break;
			}
			const float da = NearDistance( clip[a] ), db = NearDistance( clip[b] );

			if ( da >= 0.0f ) {
				std::copy( clip[a], clip[a] + 4, poly[n++] );
			}
			if ( ( da >= 0.0f ) != ( db >= 0.0f ) ) {
				// where the edge crosses the near plane
				const float f = da / ( da - db );

				for ( int c = 0; c < 4; c++ ) {
					poly[n][c] = clip[a][c] + f * ( clip[b][c] - clip[a][c] );
				}
				n++;
			}
		}

		for ( int i = 0; i < n; i++ ) {
			// in front of the near plane w is at least the near distance
			const float w = std::max( poly[i][3], 1e-6f );
			const float x = std::min( std::max( poly[i][0] / w, -1.0f ), 1.0f );
			const float y = std::min( std::max( poly[i][1] / w, -1.0f ), 1.0f );

			minX = std::min( minX, x );
			maxX = std::max( maxX, x );
			minY = std::min( minY, y );
			maxY = std::max( maxY, y );
			any = true;
		}
	}
	if ( !any ) {
		return false;
	}

	const int x0 = viewport[0] + (int)std::floor( ( minX + 1.0f ) * 0.5f * viewport[2] ) - PORTALRECT_MARGIN;
	const int x1 = viewport[0] + (int)std::ceil( ( maxX + 1.0f ) * 0.5f * viewport[2] ) + PORTALRECT_MARGIN;
	const int y0 = viewport[1] + (int)std::floor( ( minY + 1.0f ) * 0.5f * viewport[3] ) - PORTALRECT_MARGIN;
	const int y1 = viewport[1] + (int)std::ceil( ( maxY + 1.0f ) * 0.5f * viewport[3] ) + PORTALRECT_MARGIN;

	rect[0] = std::max( x0, viewport[0] );
	rect[1] = std::max( y0, viewport[1] );
	rect[2] = std::min( x1, viewport[0] + viewport[2] ) - rect[0];
	rect[3] = std::min( y1, viewport[1] + viewport[3] ) - rect[1];
	return rect[2] > 0 && rect[3] > 0;
}
