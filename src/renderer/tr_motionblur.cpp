// tr_motionblur.cpp -- weight of each view in the motion blur of
// r_motionBlur (see tr_postfx.cpp)

#include <math.h>
#include "tr_motionblur.h"

float R_MotionBlurTime( float cvarValue ) {
	if ( !( cvarValue >= MOTIONBLUR_TIME_MIN ) ) {		// also NaN
		return MOTIONBLUR_TIME_MIN;
	}
	if ( cvarValue > MOTIONBLUR_TIME_MAX ) {
		return MOTIONBLUR_TIME_MAX;
	}
	return cvarValue;
}

void R_MotionBlurReset( motionBlurHistory_t *history ) {
	history->valid = 0;
}

static int R_MotionBlurSamePlace( const motionBlurView_t *a, const motionBlurView_t *b ) {
	return a->x == b->x && a->y == b->y && a->width == b->width && a->height == b->height;
}

static bool R_MotionBlurCut( const motionBlurView_t *a, const motionBlurView_t *b ) {
	const float dx = a->origin[0] - b->origin[0];
	const float dy = a->origin[1] - b->origin[1];
	const float dz = a->origin[2] - b->origin[2];
	const float turn = a->forward[0] * b->forward[0] + a->forward[1] * b->forward[1] + a->forward[2] * b->forward[2];

	return dx * dx + dy * dy + dz * dz > MOTIONBLUR_CUT_DISTANCE * MOTIONBLUR_CUT_DISTANCE || turn < 0.0f;
}

float R_MotionBlurWeight( motionBlurHistory_t *history, const motionBlurView_t *view, float timeConstant ) {
	const motionBlurView_t	*last = &history->last;
	float					weight = 1.0f;

	if ( history->valid && R_MotionBlurSamePlace( view, last ) && !R_MotionBlurCut( view, last ) ) {
		// difference of unsigned values: no overflow if the time wraps
		const int	msec = (int)( (unsigned)view->time - (unsigned)last->time );
		double		dt = msec + ( (double)view->fraction - last->fraction );

		if ( msec == 0 && view->fraction == last->fraction ) {
			// stopped: the free camera of a paused demo still moves, and a
			// still view must not keep its old blur over a changed image
			dt = view->clock - last->clock;
		} else if ( dt < 0.0 && dt > -1.0 ) {
			// less than a millisecond back: not the game, the fraction comes
			// from another clock (a video starts or stops)
			dt = 0.0;
		}

		if ( dt >= 0.0 ) {
			weight = (float)( 1.0 - exp( -dt / R_MotionBlurTime( timeConstant ) ) );
		}
	}

	history->valid = 1;
	history->last = *view;
	return weight;
}
