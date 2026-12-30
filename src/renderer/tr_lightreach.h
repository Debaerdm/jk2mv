// tr_lightreach.h -- r_dlightMode 2: how far dynamic lights reach, and
// which ones are the blade of a saber
//
// Plain math with no engine dependency, so the unit tests can link it.

#ifndef TR_LIGHTREACH_H
#define TR_LIGHTREACH_H

// where a light shines from: a saber lights the room from its whole blade,
// the others from a point (blade is 0)
typedef struct {
	float	start[3];		// one end of the blade, or the light itself
	float	blade[3];		// from there to the other end
	float	core;			// distance at which it is down to half its brightness
	float	reach;			// it lights nothing farther than this
	float	center[3];		// a sphere around everything within reach
	float	radius;
} lightShape_t;

// The cgame puts a light at the middle of each blade: the index of the blade
// that light belongs to, -1 for the light of a shot, an explosion...
int R_LightBladeIndex( const float light[3], const float ( *starts )[3], const float ( *blades )[3], int count );

// The shape of a light of the scene: its blade if it has one (NULL without),
// the radius the game gave it and r_dlightReach
void R_LightShape( lightShape_t *shape, const float origin[3], const float *bladeStart, const float *blade,
	float radius, float reachScale );

// The shape in the space of an entity, whose axes may be scaled
void R_LocalLightShape( const lightShape_t *shape, const float origin[3], const float ( *axis )[3], lightShape_t *local );

// Grows bounds (mins, maxs) by everything within reach of the light
void R_AddLightBounds( const lightShape_t *shape, float ( *bounds )[3] );

// Can the light touch something of the box (or of the sphere)? Never wrongly
// false; true for some boxes just out of reach of a blade.
bool R_LightTouchesBox( const lightShape_t *shape, const float mins[3], const float maxs[3] );
bool R_LightTouchesSphere( const lightShape_t *shape, const float center[3], float radius );

// Is all of the light behind the plane, so that it can't light its front?
bool R_LightBehindPlane( const lightShape_t *shape, const float normal[3], float dist );

#endif // TR_LIGHTREACH_H
