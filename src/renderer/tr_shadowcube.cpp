// tr_shadowcube.cpp -- squares, projections and lights of the shadow maps

#include "tr_shadowcube.h"

// the other two axes of a side, in the order of the texture
static const int sideAxes[3][2] = { { 1, 2 }, { 0, 2 }, { 0, 1 } };

// A light this much ahead of the best one left out has its full shadows
#define FULL_LEAD		1.25f

void R_ShadowSquare( int slot, int side, int *column, int *row ) {
	*column = 3 * ( slot & 1 ) + ( side >> 1 );
	*row = 2 * ( slot >> 1 ) + ( side & 1 );
}

float R_ShadowHalfWidth( int size ) {
	return 0.5f - SHADOW_MARGIN / size;
}

void R_ShadowMatrix( int side, int size, float matrix[16] ) {
	const int	axis = side >> 1;
	const float	sign = ( side & 1 ) ? -1.0f : 1.0f;
	const float	scale = 2.0f * R_ShadowHalfWidth( size );

	for ( int i = 0; i < 16; i++ ) {
		matrix[i] = 0.0f;
	}
	// columns are x, y, z and 1, rows are the clip coordinates
	matrix[sideAxes[axis][0] * 4 + 0] = scale;
	matrix[sideAxes[axis][1] * 4 + 1] = scale;
	matrix[axis * 4 + 2] = sign * ( SHADOW_FAR + SHADOW_NEAR ) / ( SHADOW_FAR - SHADOW_NEAR );
	matrix[axis * 4 + 3] = sign;
	matrix[3 * 4 + 2] = -2.0f * SHADOW_FAR * SHADOW_NEAR / ( SHADOW_FAR - SHADOW_NEAR );
}

// A side is a pyramid from the light: the box is out of it when it is behind
// the light, or wholly beyond one of its four planes.
int R_ShadowBoxSides( const float mins[3], const float maxs[3], int size ) {
	const float	width = 0.5f / R_ShadowHalfWidth( size );	// with the margin
	int			sides = 0;

	for ( int side = 0; side < SHADOW_SIDES; side++ ) {
		const int	axis = side >> 1, u = sideAxes[axis][0], v = sideAxes[axis][1];
		const float	reach = width * ( ( side & 1 ) ? -mins[axis] : maxs[axis] );

		if ( reach > 0.0f && mins[u] <= reach && -maxs[u] <= reach && mins[v] <= reach && -maxs[v] <= reach ) {
			sides |= 1 << side;
		}
	}
	return sides;
}

int R_PickShadowLights( const float *scores, int count, int maxLights, int *slots, float *strengths ) {
	int picked = 0;

	for ( int i = 0; i < count; i++ ) {
		slots[i] = -1;
		strengths[i] = 0.0f;
	}
	while ( picked < count ) {
		int best = -1;

		for ( int i = 0; i < count; i++ ) {
			if ( slots[i] < 0 && scores[i] > 0.0f && ( best < 0 || scores[i] > scores[best] ) ) {
				best = i;
			}
		}
		if ( best < 0 ) {
			return picked;		// one for each: strengths are 1
		}
		if ( picked == maxLights ) {
			// one is left out: the others need a lead over it
			for ( int i = 0; i < count; i++ ) {
				if ( slots[i] >= 0 ) {
					const float lead = ( scores[i] / scores[best] - 1.0f ) / ( FULL_LEAD - 1.0f );

					strengths[i] = lead < 1.0f ? lead : 1.0f;
				}
			}
			return picked;
		}
		slots[best] = picked++;
		strengths[best] = 1.0f;
	}
	return picked;
}
