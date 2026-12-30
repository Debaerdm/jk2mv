// tr_lightreach.cpp -- how far the lights of r_dlightMode 2 reach

#include "tr_lightreach.h"
#include <cmath>

// CG_AddSaberBlade puts the light at the middle of the blade, computed the
// same way as here: only rounding sets them apart
#define BLADE_LIGHT_DISTANCE	2.0f

// half the brightness at this part of the radius. The classic light is a
// blob of full brightness up to about a third of it, then an inverse square
#define CORE_SCALE				0.55f

// r_dlightReach is for the sabers, whose radius (twice the length of the
// blade) barely gets to the walls of a corridor. The lights of shots and
// explosions are 200 to 500 units already: this part of the extra reach
#define OTHER_REACH_PART		0.25f

static float Dot( const float a[3], const float b[3] ) {
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static void SetSphere( lightShape_t *shape ) {
	for ( int i = 0; i < 3; i++ ) {
		shape->center[i] = shape->start[i] + 0.5f * shape->blade[i];
	}
	shape->radius = shape->reach + 0.5f * sqrtf( Dot( shape->blade, shape->blade ) );
}

int R_LightBladeIndex( const float light[3], const float ( *starts )[3], const float ( *blades )[3], int count ) {
	int		best = -1;
	float	bestDistance = BLADE_LIGHT_DISTANCE * BLADE_LIGHT_DISTANCE;

	for ( int i = 0; i < count; i++ ) {
		float d[3];

		for ( int j = 0; j < 3; j++ ) {
			d[j] = starts[i][j] + 0.5f * blades[i][j] - light[j];
		}
		const float distance = Dot( d, d );
		if ( distance < bestDistance ) {
			bestDistance = distance;
			best = i;
		}
	}
	return best;
}

void R_LightShape( lightShape_t *shape, const float origin[3], const float *bladeStart, const float *blade,
	float radius, float reachScale ) {
	float part = OTHER_REACH_PART;

	for ( int i = 0; i < 3; i++ ) {
		shape->start[i] = blade ? bladeStart[i] : origin[i];
		shape->blade[i] = blade ? blade[i] : 0.0f;
	}
	if ( blade ) {
		// the game adds up to 8 units at random to this each frame, which
		// would make the whole room flicker
		radius = 2.0f * sqrtf( Dot( blade, blade ) );
		part = 1.0f;
	}
	if ( !( reachScale > 1.0f ) ) {
		reachScale = 1.0f;
	}
	shape->core = CORE_SCALE * radius;
	shape->reach = radius * ( 1.0f + ( reachScale - 1.0f ) * part );
	SetSphere( shape );
}

void R_LocalLightShape( const lightShape_t *shape, const float origin[3], const float ( *axis )[3], lightShape_t *local ) {
	const float	delta[3] = { shape->start[0] - origin[0], shape->start[1] - origin[1], shape->start[2] - origin[2] };
	float		size = 1.0f;

	for ( int i = 0; i < 3; i++ ) {
		// 1 unless the entity is scaled, like the weapons to pick up
		const float	squared = Dot( axis[i], axis[i] );
		const float	scale = squared > 0.0f ? 1.0f / squared : 0.0f;

		local->start[i] = Dot( delta, axis[i] ) * scale;
		local->blade[i] = Dot( shape->blade, axis[i] ) * scale;
		if ( i == 0 && squared > 0.0f ) {
			size = 1.0f / sqrtf( squared );
		}
	}
	local->core = shape->core * size;
	local->reach = shape->reach * size;
	SetSphere( local );
}

void R_AddLightBounds( const lightShape_t *shape, float ( *bounds )[3] ) {
	for ( int i = 0; i < 3; i++ ) {
		const float	end = shape->start[i] + shape->blade[i];

		bounds[0][i] = fminf( bounds[0][i], fminf( shape->start[i], end ) - shape->reach );
		bounds[1][i] = fmaxf( bounds[1][i], fmaxf( shape->start[i], end ) + shape->reach );
	}
}

bool R_LightTouchesBox( const lightShape_t *shape, const float mins[3], const float maxs[3] ) {
	const float	*center = shape->center;
	float		distance = 0.0f;

	for ( int i = 0; i < 3; i++ ) {
		const float	outside = center[i] < mins[i] ? mins[i] - center[i] : center[i] > maxs[i] ? center[i] - maxs[i] : 0.0f;

		distance += outside * outside;
	}
	return distance <= shape->radius * shape->radius;
}

bool R_LightTouchesSphere( const lightShape_t *shape, const float center[3], float radius ) {
	const float	d[3] = { center[0] - shape->center[0], center[1] - shape->center[1], center[2] - shape->center[2] };
	const float	total = shape->radius + radius;

	return Dot( d, d ) <= total * total;
}

bool R_LightBehindPlane( const lightShape_t *shape, const float normal[3], float dist ) {
	const float	start = Dot( shape->start, normal ) - dist;

	return start < 0.0f && start + Dot( shape->blade, normal ) < 0.0f;
}
