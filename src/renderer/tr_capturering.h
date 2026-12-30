// tr_capturering.h -- bookkeeping of the frames read back in the background
//
// Screenshots and video frames are copied by the GPU into pixel buffer
// objects and read from them a few frames later (tr_capture.cpp). This keeps
// track of the slots holding them: which are free, which wait for the back
// end or the GPU, and in which order the video frames were asked for, so
// that each one is handed back exactly once and in order.
//
// No engine dependency, so the unit tests link the real source.

#ifndef TR_CAPTURERING_H
#define TR_CAPTURERING_H

#define CAPTURE_SLOTS		8	// captures in flight: video frames and screenshots
#define CAPTURE_LATENCY		2	// a video frame is handed back once this many newer ones are in flight

// what a capture is for; video frames go back to the client in order,
// screenshots are written by the renderer each on its own
#define CAPTURE_VIDEO		0

typedef enum {
	CAPTURE_FREE,
	CAPTURE_QUEUED,		// asked for: the back end hasn't read the frame yet
	CAPTURE_READING		// the frame is being copied into the slot's buffer
} captureState_t;

typedef struct {
	captureState_t	state;
	int				kind;		// CAPTURE_VIDEO or a screenshot kind
	unsigned		sequence;	// order of the requests
	int				frame;		// frame the request was made in
} captureSlot_t;

typedef struct {
	captureSlot_t	slots[CAPTURE_SLOTS];
	unsigned		sequence;	// of the next request
} captureRing_t;

void	CaptureRing_Clear( captureRing_t *ring );

// a free slot for a capture of kind asked for in frame, now QUEUED; -1 when
// every slot is in use
int		CaptureRing_Start( captureRing_t *ring, int kind, int frame );

// the back end read the frame of a QUEUED slot into its buffer
void	CaptureRing_Reading( captureRing_t *ring, int slot );

// the slot is done with: free again
void	CaptureRing_Release( captureRing_t *ring, int slot );

// captures of kind in flight, QUEUED or READING
int		CaptureRing_Count( const captureRing_t *ring, int kind );

// the oldest capture of kind in flight, -1 if none
int		CaptureRing_Oldest( const captureRing_t *ring, int kind );

// the video frame to hand back now, -1 if none: the oldest, once more than
// latency newer ones are in flight behind it, or whatever their number with
// flush (end of the recording)
int		CaptureRing_DueVideo( const captureRing_t *ring, int latency, int flush );

#endif // TR_CAPTURERING_H
