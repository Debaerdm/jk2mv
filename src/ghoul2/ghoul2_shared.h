#if defined (_MSC_VER) && (_MSC_VER >= 1020)
#pragma once
#endif
#if !defined(GHOUL2_SHARED_H_INC)
#define GHOUL2_SHARED_H_INC

/*
Ghoul2 Insert Start
*/
#include <vector>
#include <stdint.h>
using namespace std;
/*
Ghoul2 Insert End
*/

//===================================================================
//
//   G H O U L  I I  D E F I N E S
//
// we save the whole surfaceInfo_t struct
struct surfaceInfo_t
{
	int			offFlags;		// what the flags are for this model
	int			surface;		// index into array held inside the model definition of pointers to the actual surface data loaded in - used by both client and game
	float		genBarycentricJ;	// point 0 barycentric coors
	float		genBarycentricI;	// point 1 barycentric coors - point 2 is 1 - point0 - point1
	int			genPolySurfaceIndex; // used to point back to the original surface and poly if this is a generated surface
	int			genLod;			// used to determine original lod of original surface and poly hit location

surfaceInfo_t():
	offFlags(0),
	surface(0),
	genBarycentricJ(0),
	genBarycentricI(0),
	genPolySurfaceIndex(0),
	genLod(0)
	{}

};



#define MDXABONEDEF				// used in the mdxformat.h file to stop redefinitions of the bone struct.

// we save the whole structure here.
struct  boneInfo_t
{
	int			boneNumber;		// what bone are we overriding?
	mdxaBone_t	matrix;			// details of bone angle overrides - some are pre-done on the server, some in ghoul2
	int			flags;			// flags for override
	int			startFrame;		// start frame for animation
	int			endFrame;		// end frame for animation NOTE anim actually ends on endFrame+1
	int			startTime;		// time we started this animation
	int			pauseTime;		// time we paused this animation - 0 if not paused
	float		animSpeed;		// speed at which this anim runs. 1.0f means full speed of animation incoming - ie if anim is 20hrtz, we run at 20hrts. If 5hrts, we run at 5 hrts
	float		blendFrame;		// frame PLUS LERP value to blend from
	int			blendLerpFrame;	// frame to lerp the blend frame with.
	int			blendTime;		// Duration time for blending - used to calc amount each frame of new anim is blended with last frame of the last anim
	int			blendStart;		// Time when blending starts - not necessarily the same as startTime since we might start half way through an anim
	int			boneBlendTime;	// time for duration of bone angle blend with normal animation
	int			boneBlendStart;	// time bone angle blend with normal animation began
	int			lastTime;		// this does not go across the network
	mdxaBone_t	newMatrix;		// This is the lerped matrix that Ghoul2 uses on the client side - does not go across the network

boneInfo_t():
	boneNumber(-1),
	flags(0),
	startFrame(0),
	endFrame(0),
	startTime(0),
	pauseTime(0),
	animSpeed(0),
	blendFrame(0),
	blendLerpFrame(0),
	blendTime(0),
	blendStart(0),
	boneBlendTime(0),
	boneBlendStart(0),
	lastTime(0)
	{
		matrix.matrix[0][0] = matrix.matrix[0][1] = matrix.matrix[0][2] = matrix.matrix[0][3] =
		matrix.matrix[1][0] = matrix.matrix[1][1] = matrix.matrix[1][2] = matrix.matrix[1][3] =
		matrix.matrix[2][0] = matrix.matrix[2][1] = matrix.matrix[2][2] = matrix.matrix[2][3] = 0.0f;
	}

};
//we save from top to boltUsed here. Don't bother saving the position, it gets rebuilt every frame anyway
struct boltInfo_t{
	int			boneNumber;		// bone number bolt attaches to
	int			surfaceNumber;	// surface number bolt attaches to
	int			surfaceType;	// if we attach to a surface, this tells us if it is an original surface or a generated one - doesn't go across the network
	int			boltUsed;		// nor does this
	mdxaBone_t	position;		// this does not go across the network
	boltInfo_t():
	boneNumber(-1),
	surfaceNumber(-1),
	surfaceType(0),
	boltUsed(0)
	{}
};

#define MAX_GHOUL_COUNT_BITS 8 // bits required to send across the MAX_G2_MODELS inside of the networking - this is the only restriction on ghoul models possible per entity

typedef vector <surfaceInfo_t> surfaceInfo_v;
typedef vector <boneInfo_t> boneInfo_v;
typedef vector <boltInfo_t> boltInfo_v;
typedef vector <pair<int,mdxaBone_t> > mdxaBone_v;

// defines for stuff to go into the mflags
#define		GHOUL2_NOCOLLIDE 0x001
#define		GHOUL2_NORENDER	 0x002
#define		GHOUL2_NOMODEL	 0x004
#define		GHOUL2_NEWORIGIN 0x008

/*
FE-3: what the engine keeps from one skeleton build of a model to the next,
to skip work whose result cannot have changed. These are engine-side only
(the modules hold nothing but g2handle_t), never saved nor sent. Each cache
records what it was computed from and is checked against it before use, so
the results stay bit for bit those of the code without it: see the cache
functions in tr_ghoul2.cpp and G2_API.cpp.

g2CacheGeneration (G2_local.h) changes whenever the renderer's model, shader
or skin registry starts over: a new model_t, skin_t or shader_t can then
take the address of a freed one, so a cache from an older generation is
never used again.
*/
struct model_s;
struct skin_s;

// A surface of the hierarchy that a bolt is on (G2_FindBoltSurfaces)
struct g2BoltSurface_t {
	int			surfaceNum;
	const void	*surface;		// the mdxmSurface_t of LOD 0
	int			boltNum;		// index in mBltlist
	int			overrideIndex;	// index in mSlist of the surface's override, -1: none
};

// What a model's mesh, root surface and surface overrides decide
struct g2SurfaceCache_t {
	int				generation;		// g2CacheGeneration it was built in, 0: never
	const model_s	*model;			// the mesh (model_t) it was built for
	int				surfaceRoot;
	vector<int>		slistKey;		// surface and offFlags of each mSlist entry
	vector<int>		usedBones;		// the used bone list (G2_ConstructUsedBoneList)

	// and, with the bolt list, the bolt surfaces
	bool			boltsBuilt;
	vector<int>		boltKey;		// surfaceNumber of each mBltlist entry
	vector<g2BoltSurface_t> boltSurfaces;

	g2SurfaceCache_t() : generation(0), model(0), surfaceRoot(0), boltsBuilt(false) {}
};

// The decompressed animation frames G2_TransformBone used last, per bone
#define G2_FRAME_CACHE_SLOTS 4
struct g2BoneFrames_t {
	int			frame[G2_FRAME_CACHE_SLOTS];	// -1: empty
	unsigned	lastUse[G2_FRAME_CACHE_SLOTS];	// build count, the oldest is replaced
	mdxaBone_t	bone[G2_FRAME_CACHE_SLOTS];
};

struct g2FrameCache_t {
	int				generation;		// g2CacheGeneration it was filled in, 0: never
	const void		*header;		// the animation (mdxaHeader_t) it holds frames of
	unsigned		builds;			// skeleton builds that used it
	vector<g2BoneFrames_t> bones;	// one per bone of the animation
	vector<float>	baseLength;		// per bone, the length of the first row of its base pose (the unsquash scale)

	g2FrameCache_t() : generation(0), header(0), builds(0) {}
};

// Which skin surface gives each surface of the mesh its shader
struct g2SkinCache_t {
	int				generation;		// g2CacheGeneration it was built in, 0: never
	const skin_s	*skin;
	const model_s	*model;			// the mesh
	vector<int>		skinSurface;	// per surface: index in skin->surfaces, -1: none (default shader), -2: not looked up yet

	g2SkinCache_t() : generation(0), skin(0), model(0) {}
};

struct g2ModelCache_t {
	int				fileModelGeneration;	// g2CacheGeneration of fileModel, 0: not looked up
	qhandle_t		fileModel;				// RE_RegisterModel( mFileName )
	g2SurfaceCache_t	surfaces;
	g2FrameCache_t		frames;
	g2SkinCache_t		skin;

	g2ModelCache_t() : fileModelGeneration(0), fileModel(0) {}
	// a copy of a model (G2API_CopyGhoul2Instance, G2API_DuplicateGhoul2Instance,
	// G2API_CopySpecificG2Model, a vector that grows) starts with nothing cached
	g2ModelCache_t( const g2ModelCache_t & ) : fileModelGeneration(0), fileModel(0) {}
	g2ModelCache_t &operator=( const g2ModelCache_t & ) {
		Clear();
		return *this;
	}
	// forget everything (the vectors keep their memory)
	void Clear( void ) {
		fileModelGeneration = 0;
		surfaces.generation = 0;
		frames.generation = 0;
		skin.generation = 0;
	}
};

// NOTE order in here matters. We save out from mModelindex to mFlags, but not the STL vectors that are at the top or the bottom.
class CGhoul2Info
{
public:
	surfaceInfo_v	mSlist;
	boltInfo_v		mBltlist;
	boneInfo_v		mBlist;
// save from here
	int				mModelindex;
	qhandle_t		mCustomShader;
	qhandle_t		mCustomSkin;
	int				mModelBoltLink;
	int				mSurfaceRoot;
	int				mCreationID;
	int				mLodBias;
	int				mNewOrigin;	// this contains the bolt index of the new origin for this model
	qhandle_t		mModel;		// this and the next entries do NOT go across the network. They are for gameside access ONLY
	char			mFileName[MAX_QPATH];
	int				mAnimFrameDefault;
	int				mSkelFrameNum;
	int				mMeshFrameNum;
	int				mFlags;	// used for determining whether to do full collision detection against this object
// to here
	size_t				*mTransformedVertsArray;	// used to create an array of pointers to transformed verts per surface for collision detection
	mdxaBone_v		mTempBoneList;
	int				mSkin;
	g2ModelCache_t	mCache;		// FE-3 caches, see above

	CGhoul2Info():
	mModelindex(-1),
	mCustomShader(0),
	mCustomSkin(0),
	mModelBoltLink(0),
	mSurfaceRoot(0),
	mCreationID(0),
	mLodBias(0),
	mNewOrigin(-1),
	mModel(0),
	mAnimFrameDefault(0),
	mSkelFrameNum(-1),
	mMeshFrameNum(-1),
	mFlags(0),
	mTransformedVertsArray(0),
	mSkin(0)
	{
		mFileName[0] = 0;
	}
};

typedef vector<CGhoul2Info> CGhoul2Info_v;

// collision detection stuff
#define G2_FRONTFACE 1
#define	G2_BACKFACE	 0


class CCollisionRecord
{
public:
	float		mDistance;
	int			mEntityNum;
	int			mModelIndex;
	int			mPolyIndex;
	int			mSurfaceIndex;
	vec3_t		mCollisionPosition;
	vec3_t		mCollisionNormal;
	int			mFlags;
	int			mMaterial;
	int			mLocation;
	float		mBarycentricI; // two barycentic coodinates for the hit point
	float		mBarycentricJ; // K = 1-I-J

	CCollisionRecord():
	mDistance(100000),
	mEntityNum(-1)
	{}
};

// calling defines for the trace function
enum EG2_Collision
{
	G2_NOCOLLIDE,
	G2_COLLIDE,
	G2_RETURNONHIT
};

//typedef map < float, CCollisionRecord > CCollisionRecord_m;

enum EWraithInstFlags
{
	WF_BASEMODEL =					(1<<0),
	WF_CLIENTONLY =					(1<<1),
	WF_SERVERONLY =					(1<<2),
	WF_NPC =						(1<<3),
};

//====================================================================

#endif // GHOUL2_SHARED_H_INC
