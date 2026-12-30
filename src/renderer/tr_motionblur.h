// tr_motionblur.h -- weight of each view in the motion blur of r_motionBlur
//
// The blur keeps a running average of the 3D views (tr_postfx.cpp): each new
// view is mixed in with a weight of 1 - exp(-dt / time constant), dt being
// the game time since the previous one. A view's share of the image then
// fades as exp(-age / time constant) whatever the frame rate, so the trail
// lasts as long at 60, 125 or 250 fps, and in videos, whose frames step the
// game time by fixed amounts. Slow motion gives frames less than a
// millisecond of game time, so the time includes the fraction the engine's
// whole milliseconds leave out.
//
// No engine dependency, so the unit tests link the real source.

#ifndef TR_MOTIONBLUR_H
#define TR_MOTIONBLUR_H

// r_motionBlurTime, the time constant in milliseconds
#define MOTIONBLUR_TIME_MIN		1.0f
#define MOTIONBLUR_TIME_MAX		100.0f

// a view more than this far from the previous one is a cut (teleporter,
// respawn, another player followed): the blend starts over instead of
// mixing in the old place
#define MOTIONBLUR_CUT_DISTANCE	256.0f

typedef struct {
	int		time;					// game time of the view (refdef time), milliseconds
	float	fraction;				// and what its whole milliseconds leave out, 0 to 1
	double	clock;					// when it is shown, milliseconds: real time, or the video's
	float	origin[3];
	float	forward[3];				// unit vector it looks along
	int		x, y, width, height;	// where it is drawn
} motionBlurView_t;

typedef struct {
	int					valid;		// last is in the blend
	motionBlurView_t	last;
} motionBlurHistory_t;

// the time constant asked for by r_motionBlurTime: 1 to 100 ms (NaN: 1)
float	R_MotionBlurTime( float cvarValue );

// the next view starts a new blend
void	R_MotionBlurReset( motionBlurHistory_t *history );

// Weight of view in the blend, 0 to 1, and it becomes the history's last:
// 1 (the view alone) for the first view, a view drawn elsewhere, game time
// gone back (new map, demo restarted) or a cut (moved too far, or turned by
// more than a quarter turn at once). While the game time stands still (paused
// demo, photomode), the clock sets the pace, so a moving camera blurs and a
// still one settles on the paused image. timeConstant is r_motionBlurTime as
// it is (R_MotionBlurTime clamps it).
float	R_MotionBlurWeight( motionBlurHistory_t *history, const motionBlurView_t *view, float timeConstant );

#endif // TR_MOTIONBLUR_H
