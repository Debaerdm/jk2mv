// tr_shadowcube.h -- the shadow maps of r_dlightShadows: what a light sees in
// the six directions, in squares of one texture
//
// Plain math with no engine dependency, so the unit tests can link it. The
// fragment program of tr_lightpass.cpp finds the square and the texel of a
// point the same way (shadowCoords).

#ifndef TR_SHADOWCUBE_H
#define TR_SHADOWCUBE_H

// A side of the cube around the light: twice its axis, plus one for the
// negative direction. The squares of a light are 3 (the axes) by 2.
#define SHADOW_SIDES		6

// lights with a shadow map in a scene, at most. Two next to each other in the
// texture, then two more above them...
#define SHADOW_MAX_LIGHTS	8
#define SHADOW_COLUMNS		( 2 * 3 )
#define SHADOW_ROWS( lights )	( 2 * ( ( ( lights ) + 1 ) / 2 ) )

// range of the depths. Nothing closer to the light casts a shadow.
#define SHADOW_NEAR			1.0f
#define SHADOW_FAR			4096.0f

// A side covers a bit more than its 90 degrees: this many texels on each
// edge, for the filter of the points next to it
#define SHADOW_MARGIN		2.0f

// The square of a side, in squares from the corner of the texture
void R_ShadowSquare( int slot, int side, int *column, int *row );

// Half the width of the 90 degrees of a side, in squares of size texels
float R_ShadowHalfWidth( int size );

// The projection of a side, for glLoadMatrixf: a point from the light to a
// square of size texels
void R_ShadowMatrix( int side, int size, float matrix[16] );

// The sides that show something of a box around the light, as bits. Never
// misses one, but may have some more.
int R_ShadowBoxSides( const float mins[3], const float maxs[3], int size );

// Gives a slot to the lights with the best scores, maxLights at most, and -1
// to the others. None goes to a light with a score of 0. strengths goes down
// to 0 as a light is about to lose its slot to another one, so that no shadow
// appears at once. Returns how many got one.
int R_PickShadowLights( const float *scores, int count, int maxLights, int *slots, float *strengths );

#endif // TR_SHADOWCUBE_H
