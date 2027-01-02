// leave this as first line for PCH reasons...
//

#if !defined(TR_LOCAL_H)
	#include "tr_local.h"
#endif

#include "matcomp.h"
#if !defined(_QCOMMON_H_)
	#include "../qcommon/qcommon.h"
#endif
#if !defined(G2_H_INC)
	#include "../ghoul2/G2.h"
#endif
#include "../ghoul2/G2_local.h"
#include "matcomp.h"

#define	LL(x) x=LittleLong(x)

extern cvar_t	*r_Ghoul2AnimSmooth;
extern cvar_t	*r_Ghoul2UnSqashAfterSmooth;

// I hate doing this, but this is the simplest way to get this into the routines it needs to be
mdxaBone_t		worldMatrix;
mdxaBone_t		worldMatrixInv;

class CConstructBoneList
{
public:
	int				surfaceNum;
	int				*boneUsedList;
	surfaceInfo_v	&rootSList;
	model_t			*currentModel;
	boneInfo_v		&boneList;

	CConstructBoneList(
	int				initsurfaceNum,
	int				*initboneUsedList,
	surfaceInfo_v	&initrootSList,
	model_t			*initcurrentModel,
	boneInfo_v		&initboneList):

	surfaceNum(initsurfaceNum),
	boneUsedList(initboneUsedList),
	rootSList(initrootSList),
	currentModel(initcurrentModel),
	boneList(initboneList) { }

};

// optimised structures, so we aren't passing all these variables down the transform recursion pipe with each call.
class CTransformBone
{
public:
	int				newFrame;
	int				currentFrame;
	int				parent;
	int				child;
	int				frameSize;
	mdxaHeader_t	*header;
	float			backlerp;
	int				*usedBoneList;
	boneInfo_v		&rootBoneList;
	mdxaBone_v		&bonePtr;
	boltInfo_v		&boltList;
	mdxaBone_t		&rootMatrix;
	bool			rootBone;
	int				incomingTime;
	float			blendFrame;
	int				blendOldFrame;
	bool			blendMode;
	float			blendLerp;
	int				boltNum;
	vec3_t			newModelOrigin;
	// FE-3: the first entry of the bone list for each of the first
	// numOverrideIndexes bones, -1: none (NULL: search the list), and the
	// decompressed frames of the model (NULL: none)
	const int		*overrideIndex;
	int				numOverrideIndexes;
	g2FrameCache_t	*frameCache;

	CTransformBone(
	int				initnewFrame,
	int				initcurrentFrame,
	int				initparent,
	int				initchild,
	int				initframeSize,
	mdxaHeader_t	*initheader,
	float			initbacklerp,
	int				*initusedBoneList,
	boneInfo_v		&initrootBoneList,
	mdxaBone_v		&initbonePtr,
	boltInfo_v		&initboltList,
	mdxaBone_t		&initrootMatrix,
	bool			initrootBone,
	int				initincomingTime,
	float			initblendFrame,
	int				initblendOldFrame,
	bool			initblendMode,
	float			initblendLerp,
	int				initboltNum):

	newFrame(initnewFrame),
	currentFrame(initcurrentFrame),
	parent(initparent),
	child(initchild),
	frameSize(initframeSize),
	header(initheader),
	backlerp(initbacklerp),
	usedBoneList(initusedBoneList),
	rootBoneList(initrootBoneList),
	bonePtr(initbonePtr),
	boltList(initboltList),
	rootMatrix(initrootMatrix),
	rootBone(initrootBone),
	incomingTime(initincomingTime),
	blendFrame(initblendFrame),
	blendOldFrame(initblendOldFrame),
	blendMode(initblendMode),
	blendLerp(initblendLerp),
	boltNum(initboltNum),
	overrideIndex(NULL),
	numOverrideIndexes(0),
	frameCache(NULL)
	{
		VectorClear(newModelOrigin);
	}
};

class CRenderSurface
{
public:
	int				surfaceNum;
	surfaceInfo_v	&rootSList;
	shader_t		*cust_shader;
	int				fogNum;
	qboolean		personalModel;
	mdxaBone_v		&bonePtr;
	int				renderfx;
	skin_t			*skin;
	model_t			*currentModel;
	int				lod;
	boltInfo_v		&boltList;
	int				*skinSurfaces;	// FE-3: see G2_SkinSurfaces (NULL: none)

	CRenderSurface(
	int				initsurfaceNum,
	surfaceInfo_v	&initrootSList,
	shader_t		*initcust_shader,
	int				initfogNum,
	qboolean		initpersonalModel,
	mdxaBone_v		&initbonePtr,
	int				initrenderfx,
	skin_t			*initskin,
	model_t			*initcurrentModel,
	int				initlod,
	boltInfo_v		&initboltList):

	surfaceNum(initsurfaceNum),
	rootSList(initrootSList),
	cust_shader(initcust_shader),
	fogNum(initfogNum),
	personalModel(initpersonalModel),
	bonePtr(initbonePtr),
	renderfx(initrenderfx),
	skin(initskin),
	currentModel(initcurrentModel),
	lod(initlod),
	boltList(initboltList),
	skinSurfaces(NULL)
	{}
};

/*

All bones should be an identity orientation to display the mesh exactly
as it is specified.

For all other frames, the bones represent the transformation from the
orientation of the bone in the base frame to the orientation in this
frame.

*/

#ifndef DEDICATED

/*
=============
R_ACullModel
=============
*/
static float R_GLargestScale( const trRefEntity_t *ent ) {
	float largestScale = ent->e.modelScale[0];

	if (ent->e.modelScale[1] > largestScale)
	{
		largestScale = ent->e.modelScale[1];
	}
	if (ent->e.modelScale[2] > largestScale)
	{
		largestScale = ent->e.modelScale[2];
	}
	if (!largestScale)
	{
		largestScale = 1;
	}
	return largestScale;
}

static int R_GCullModel( trRefEntity_t *ent ) {

	// scale the radius if need be
	const float largestScale = R_GLargestScale( ent );

	// cull bounding sphere
  	switch ( R_CullLocalPointAndRadius( NULL,  ent->e.radius * largestScale) )
  	{
  	case CULL_OUT:
  		tr.pc.c_sphere_cull_md3_out++;
  		return CULL_OUT;

	case CULL_IN:
		tr.pc.c_sphere_cull_md3_in++;
		return CULL_IN;

	case CULL_CLIP:
		tr.pc.c_sphere_cull_md3_clip++;
		return CULL_IN;
 	}
	return CULL_IN;
}

/*
=================
R_AComputeFogNum

=================
*/
static int R_GComputeFogNum( trRefEntity_t *ent ) {

	int				i, j;
	fog_t			*fog;

	if ( tr.refdef.rdflags & RDF_NOWORLDMODEL ) {
		return 0;
	}

	for ( i = 1 ; i < tr.world->numfogs ; i++ ) {
		fog = &tr.world->fogs[i];
		for ( j = 0 ; j < 3 ; j++ ) {
			if ( ent->e.origin[j] - ent->e.radius >= fog->bounds[1][j] ) {
				break;
			}
			if ( ent->e.origin[j] + ent->e.radius <= fog->bounds[0][j] ) {
				break;
			}
		}
		if ( j == 3 ) {
			return i;
		}
	}

	return 0;
}

// work out lod for this entity.
static int G2_ComputeLOD( trRefEntity_t *ent, const model_t *currentModel, int lodBias )
{
	float flod, lodscale;
	float projectedRadius;
	int lod;

	if ( currentModel->numLods < 2 )
	{	// model has only 1 LOD level, skip computations and bias
		return(0);
	}

	if ( r_lodbias->integer > lodBias )
	{
		lodBias = r_lodbias->integer;
	}

	// scale the radius if need be
	float largestScale = ent->e.modelScale[0];

	if (ent->e.modelScale[1] > largestScale)
	{
		largestScale = ent->e.modelScale[1];
	}
	if (ent->e.modelScale[2] > largestScale)
	{
		largestScale = ent->e.modelScale[2];
	}
	if (!largestScale)
	{
		largestScale = 1;
	}

	if ( ( projectedRadius = ProjectRadius( 0.75f*largestScale*ent->e.radius, ent->e.origin ) ) != 0 )	//we reduce the radius to make the LOD match other model types which use the actual bound box size
 	{
 		lodscale = (r_lodscale->value+r_autolodscalevalue->value);
 		if ( lodscale > 20 )
		{
			lodscale = 20;
		}
		else if ( lodscale < 0 )
		{
			lodscale = 0;
		}
 		flod = 1.0f - projectedRadius * lodscale;
 	}
 	else
 	{
 		// object intersects near view plane, e.g. view weapon
 		flod = 0;
 	}

 	flod *= currentModel->numLods;
 	lod = Q_ftol( flod );

 	if ( lod < 0 )
 	{
 		lod = 0;
 	}
 	else if ( lod >= currentModel->numLods )
 	{
 		lod = currentModel->numLods - 1;
 	}


	lod += lodBias;

	if ( lod >= currentModel->numLods )
		lod = currentModel->numLods - 1;
	if ( lod < 0 )
		lod = 0;

	return lod;
}
#endif // !DEDICATED

//======================================================================
//
// Bone Manipulation code


void G2_CreateQuaterion(mdxaBone_t *mat, vec4_t quat)
{
	// this is revised for the 3x4 matrix we use in G2.
    float t = 1 + mat->matrix[0][0] + mat->matrix[1][1] + mat->matrix[2][2];
	float s;

    //If the trace of the matrix is greater than zero, then
    //perform an "instant" calculation.
    //Important note wrt. rouning errors:
    //Test if ( T > 0.00000001 ) to avoid large distortions!
	if (t > 0.00000001f)
	{
      s = sqrtf(t) * 2;
      quat[0] = ( mat->matrix[1][2] - mat->matrix[2][1] ) / s;
      quat[1] = ( mat->matrix[2][0] - mat->matrix[0][2] ) / s;
      quat[2] = ( mat->matrix[0][1] - mat->matrix[1][0] ) / s;
      quat[3] = 0.25f * s;
	}
	else
	{
		//If the trace of the matrix is equal to zero then identify
		//which major diagonal element has the greatest value.

		//Depending on this, calculate the following:

		if ( mat->matrix[0][0] > mat->matrix[1][1] && mat->matrix[0][0] > mat->matrix[2][2] )  {	// Column 0:
			s  = sqrtf( 1.0f + mat->matrix[0][0] - mat->matrix[1][1] - mat->matrix[2][2])* 2;
			quat[0] = 0.25f * s;
			quat[1] = (mat->matrix[0][1] + mat->matrix[1][0] ) / s;
			quat[2] = (mat->matrix[2][0] + mat->matrix[0][2] ) / s;
			quat[3] = (mat->matrix[1][2] - mat->matrix[2][1] ) / s;

		} else if ( mat->matrix[1][1] > mat->matrix[2][2] ) {			// Column 1:
			s  = sqrtf( 1.0f + mat->matrix[1][1] - mat->matrix[0][0] - mat->matrix[2][2] ) * 2;
			quat[0] = (mat->matrix[0][1] + mat->matrix[1][0] ) / s;
			quat[1] = 0.25f * s;
			quat[2] = (mat->matrix[1][2] + mat->matrix[2][1] ) / s;
			quat[3] = (mat->matrix[2][0] - mat->matrix[0][2] ) / s;

		} else {						// Column 2:
			s  = sqrtf( 1.0f + mat->matrix[2][2] - mat->matrix[0][0] - mat->matrix[1][1] ) * 2;
			quat[0] = (mat->matrix[2][0]+ mat->matrix[0][2] ) / s;
			quat[1] = (mat->matrix[1][2] + mat->matrix[2][1] ) / s;
			quat[2] = 0.25f * s;
			quat[3] = (mat->matrix[0][1] - mat->matrix[1][0] ) / s;
		}
	}
}

void G2_CreateMatrixFromQuaterion(mdxaBone_t *mat, vec4_t quat)
{

    float xx      = quat[0] * quat[0];
    float xy      = quat[0] * quat[1];
    float xz      = quat[0] * quat[2];
    float xw      = quat[0] * quat[3];

    float yy      = quat[1] * quat[1];
    float yz      = quat[1] * quat[2];
    float yw      = quat[1] * quat[3];

    float zz      = quat[2] * quat[2];
    float zw      = quat[2] * quat[3];

    mat->matrix[0][0]  = 1 - 2 * ( yy + zz );
    mat->matrix[1][0]  =     2 * ( xy - zw );
    mat->matrix[2][0]  =     2 * ( xz + yw );

    mat->matrix[0][1]  =     2 * ( xy + zw );
    mat->matrix[1][1]  = 1 - 2 * ( xx + zz );
    mat->matrix[2][1]  =     2 * ( yz - xw );

    mat->matrix[0][2]  =     2 * ( xz - yw );
    mat->matrix[1][2]  =     2 * ( yz + xw );
    mat->matrix[2][2]  = 1 - 2 * ( xx + yy );

    mat->matrix[0][3]  = mat->matrix[1][3] = mat->matrix[2][3] = 0;
}

// nasty little matrix multiply going on here..
void Multiply_3x4Matrix(mdxaBone_t *out, const mdxaBone_t *in2, const mdxaBone_t *in)
{
	// first row of out
	out->matrix[0][0] = (in2->matrix[0][0] * in->matrix[0][0]) + (in2->matrix[0][1] * in->matrix[1][0]) + (in2->matrix[0][2] * in->matrix[2][0]);
	out->matrix[0][1] = (in2->matrix[0][0] * in->matrix[0][1]) + (in2->matrix[0][1] * in->matrix[1][1]) + (in2->matrix[0][2] * in->matrix[2][1]);
	out->matrix[0][2] = (in2->matrix[0][0] * in->matrix[0][2]) + (in2->matrix[0][1] * in->matrix[1][2]) + (in2->matrix[0][2] * in->matrix[2][2]);
	out->matrix[0][3] = (in2->matrix[0][0] * in->matrix[0][3]) + (in2->matrix[0][1] * in->matrix[1][3]) + (in2->matrix[0][2] * in->matrix[2][3]) + in2->matrix[0][3];
	// second row of outf out
	out->matrix[1][0] = (in2->matrix[1][0] * in->matrix[0][0]) + (in2->matrix[1][1] * in->matrix[1][0]) + (in2->matrix[1][2] * in->matrix[2][0]);
	out->matrix[1][1] = (in2->matrix[1][0] * in->matrix[0][1]) + (in2->matrix[1][1] * in->matrix[1][1]) + (in2->matrix[1][2] * in->matrix[2][1]);
	out->matrix[1][2] = (in2->matrix[1][0] * in->matrix[0][2]) + (in2->matrix[1][1] * in->matrix[1][2]) + (in2->matrix[1][2] * in->matrix[2][2]);
	out->matrix[1][3] = (in2->matrix[1][0] * in->matrix[0][3]) + (in2->matrix[1][1] * in->matrix[1][3]) + (in2->matrix[1][2] * in->matrix[2][3]) + in2->matrix[1][3];
	// third row of out  out
	out->matrix[2][0] = (in2->matrix[2][0] * in->matrix[0][0]) + (in2->matrix[2][1] * in->matrix[1][0]) + (in2->matrix[2][2] * in->matrix[2][0]);
	out->matrix[2][1] = (in2->matrix[2][0] * in->matrix[0][1]) + (in2->matrix[2][1] * in->matrix[1][1]) + (in2->matrix[2][2] * in->matrix[2][1]);
	out->matrix[2][2] = (in2->matrix[2][0] * in->matrix[0][2]) + (in2->matrix[2][1] * in->matrix[1][2]) + (in2->matrix[2][2] * in->matrix[2][2]);
	out->matrix[2][3] = (in2->matrix[2][0] * in->matrix[0][3]) + (in2->matrix[2][1] * in->matrix[1][3]) + (in2->matrix[2][2] * in->matrix[2][3]) + in2->matrix[2][3];
}


static int G2_GetBonePoolIndex(	const mdxaHeader_t *pMDXAHeader, int iFrame, int iBone)
{
	const int iOffsetToIndex = (iFrame * pMDXAHeader->numBones * 3) + (iBone * 3);
	const byte *pIndex = (const byte*) pMDXAHeader + pMDXAHeader->ofsFrames + iOffsetToIndex;

	// read it little endian byte-by-byte as it's unaligned anyway
	return pIndex[0] | (pIndex[1] << 8) | (pIndex[2] << 16);
}


/*static inline*/ void UnCompressBone(float mat[3][4], int iBoneIndex, const mdxaHeader_t *pMDXAHeader, int iFrame)
{
	const mdxaCompQuatBone_t *pCompBonePool = (const mdxaCompQuatBone_t *) ((const byte *)pMDXAHeader + pMDXAHeader->ofsCompBonePool);
	MC_UnCompressQuat(mat, pCompBonePool[ G2_GetBonePoolIndex( pMDXAHeader, iFrame, iBoneIndex ) ].Comp);
}

/*
==============
G2_FrameCache

FE-3: the decompressed frames of a model's animation. A skeleton is built
again at each new time, but the animation frames it lerps between only
change every few builds (an animation runs at 20 frames per second, the
client at 125 and more): each bone keeps the last frames it was decompressed
in. UnCompressBone is a function of the animation, the bone and the frame
only, so a frame from the cache has the bits it would have again.
==============
*/
static g2FrameCache_t *G2_FrameCache( CGhoul2Info &ghoul2, const mdxaHeader_t *header, int numBones )
{
	g2FrameCache_t &cache = ghoul2.mCache.frames;

	if ( numBones <= 0 ) {
		return NULL;
	}
	if ( cache.generation != g2CacheGeneration || cache.header != header || cache.bones.size() != (size_t)numBones ) {
		g2BoneFrames_t empty;
		memset( &empty, 0, sizeof( empty ) );
		for ( int k = 0; k < G2_FRAME_CACHE_SLOTS; k++ ) {
			empty.frame[k] = -1;
		}
		cache.bones.assign( numBones, empty );

		// and the scale the unsquash gives each bone (G2_TransformModelBones)
		const mdxaSkelOffsets_t *offsets = (const mdxaSkelOffsets_t *)( (const byte *)header + sizeof( mdxaHeader_t ) );
		cache.baseLength.resize( numBones );
		for ( int b = 0; b < numBones; b++ ) {
			const mdxaSkel_t *skel = (const mdxaSkel_t *)( (const byte *)header + sizeof( mdxaHeader_t ) + offsets->offsets[b] );
			cache.baseLength[b] = VectorLength( &skel->BasePoseMat.matrix[0][0] );
		}

		cache.generation = g2CacheGeneration;
		cache.header = header;
		cache.builds = 0;
	}
	cache.builds++;
	return &cache;
}

/*
==============
G2_BoneFrame

The matrix of the bone TB.child in an animation frame: from the frame cache,
or decompressed into scratch. A bone is transformed once per build and asks
for 4 frames at most (two for a blend, then the current and the next one).
A frame is only replaced by one asked for in the same build if it was not
used in that build itself, the one used longest ago first: the transform
asks for the current frame before the next one, so when the animation moves
on, the old next frame (the new current one) is found, and the frame
replaced is the old current one.
==============
*/
static const mdxaBone_t &G2_BoneFrame( CTransformBone &TB, int frame, mdxaBone_t &scratch )
{
	g2FrameCache_t *cache = TB.frameCache;

	// out of the animation: no cache, the file is read where the frame says
	if ( !cache || (unsigned)frame >= (unsigned)TB.header->numFrames || (unsigned)TB.child >= cache->bones.size() ) {
		UnCompressBone( scratch.matrix, TB.child, TB.header, frame );
		return scratch;
	}

	g2BoneFrames_t &bone = cache->bones[TB.child];
	const unsigned build = cache->builds;
	int replace = -1;
	for ( int k = 0; k < G2_FRAME_CACHE_SLOTS; k++ ) {
		if ( bone.frame[k] == frame ) {
			bone.lastUse[k] = build;
			return bone.bone[k];
		}
		if ( bone.lastUse[k] != build && ( replace < 0 || bone.lastUse[k] < bone.lastUse[replace] ) ) {
			replace = k;
		}
	}

	if ( replace < 0 ) {
		// every frame was used in this build: the bone was reached twice
		UnCompressBone( scratch.matrix, TB.child, TB.header, frame );
		return scratch;
	}
	UnCompressBone( bone.bone[replace].matrix, TB.child, TB.header, frame );
	bone.frame[replace] = frame;
	bone.lastUse[replace] = build;
	return bone.bone[replace];
}

#define DEBUG_G2_TIMING (0)

// transform each individual bone's information - making sure to use any override information provided, both for angles and for animations, as
// well as multiplying each bone's matrix by it's parents matrix
void G2_TransformBone (CTransformBone &TB)
{
	mdxaBone_t		tbone[6];
	mdxaSkel_t		*skel;
	mdxaSkelOffsets_t *offsets;
	boneInfo_v		&boneList = TB.rootBoneList;
	int				i, j, boneListIndex;
	int				angleOverride = 0;

#if DEBUG_G2_TIMING
	bool printTiming=false;
#endif

	// decide here if we should go down this path? - is this bone used? -If not, return from this function. Due the hierarchial nature of the bones
	// any bone below this one in the tree shouldn't be used either.
	if (!TB.usedBoneList[TB.child])
	{
		return;
	}

	// should this bone be overridden by a bone in the bone list?
	if (TB.overrideIndex && (unsigned)TB.child < (unsigned)TB.numOverrideIndexes)
	{
		boneListIndex = TB.overrideIndex[TB.child];
	}
	else
	{
		boneListIndex = G2_Find_Bone_In_List(boneList, TB.child);
	}
	if (boneListIndex != -1)
	{
		// we found a bone in the list - we need to override something here.

		// do we override the rotational angles?
		if ((boneList[boneListIndex].flags) & (BONE_ANGLES_TOTAL))
		{
			angleOverride = (boneList[boneListIndex].flags) & (BONE_ANGLES_TOTAL);
		}

		if (boneList[boneListIndex].flags & BONE_ANIM_BLEND)
		{
			float blendTime = TB.incomingTime - boneList[boneListIndex].blendStart;
			// only set up the blend anim if we actually have some blend time left on this bone anim - otherwise we might corrupt some blend higher up the hiearchy
			if (blendTime>=0.0f&&blendTime < boneList[boneListIndex].blendTime)
			{
				TB.blendFrame = boneList[boneListIndex].blendFrame;
				TB.blendOldFrame = boneList[boneListIndex].blendLerpFrame;
				TB.blendLerp = (blendTime / boneList[boneListIndex].blendTime);
				TB.blendMode = true;
			}
			else
			{
				TB.blendMode = false;
			}
		}
		else if ((boneList[boneListIndex].flags) & (BONE_ANIM_OVERRIDE_LOOP | BONE_ANIM_OVERRIDE))
		{
			TB.blendMode = false;
		}

		if ((boneList[boneListIndex].flags) & (BONE_ANIM_OVERRIDE_LOOP | BONE_ANIM_OVERRIDE))
		{
			float	animSpeed = boneList[boneListIndex].animSpeed;
			float	time;
			if (boneList[boneListIndex].pauseTime)
			{
				time = (boneList[boneListIndex].pauseTime - boneList[boneListIndex].startTime) / 50.0f;
			}
			else
			{
				time = (TB.incomingTime - boneList[boneListIndex].startTime) / 50.0f;
			}
			if (time<0)
			{
				time=0;
			}
			float	newFrame_g = boneList[boneListIndex].startFrame + (time * animSpeed);

			float	endFrame = (float)boneList[boneListIndex].endFrame ;

			int		animSize = endFrame - boneList[boneListIndex].startFrame;
			// we are supposed to be animating right?
			if (animSize)
			{
				// did we run off the end?
				if (((animSpeed > 0.0f) && (newFrame_g > endFrame - 1)) ||
					((animSpeed < 0.0f) && (newFrame_g < endFrame + 1)))
				{
					// yep - decide what to do
					if (boneList[boneListIndex].flags & BONE_ANIM_OVERRIDE_LOOP)
					{
						// get our new animation frame back within the bounds of the animation set
						if (animSpeed < 0.0f)
						{
							if ((newFrame_g < endFrame+1) && (newFrame_g >= endFrame))
							{
								// now figure out what we are lerping between
								// delta is the fraction between this frame and the next, since the new anim is always at a .0f;
								TB.backlerp = (float(endFrame+1)-newFrame_g);
								// frames are easy to calculate
								TB.currentFrame = endFrame;
								TB.newFrame = boneList[boneListIndex].startFrame;
							}
							else
							{
								if (newFrame_g <= endFrame+1)
								{
									newFrame_g=endFrame+fmodf(newFrame_g-endFrame,animSize)-animSize;
								}
								// now figure out what we are lerping between
								// delta is the fraction between this frame and the next, since the new anim is always at a .0f;
								TB.backlerp = (ceilf(newFrame_g)-newFrame_g);
								// frames are easy to calculate
								TB.currentFrame = ceilf(newFrame_g);
								// should we be creating a virtual frame?
								if (newFrame_g <= endFrame + 1)
								{

									TB.newFrame = boneList[boneListIndex].startFrame;
								}
								else
								{
									TB.newFrame = TB.currentFrame - 1;
								}
							}
						}
						else
						{
							// should we be creating a virtual frame?
							if ((newFrame_g > endFrame - 1) && (newFrame_g < endFrame))
							{
								// now figure out what we are lerping between
								// delta is the fraction between this frame and the next, since the new anim is always at a .0f;
								TB.backlerp = (newFrame_g - (int)newFrame_g);
								// frames are easy to calculate
								TB.currentFrame = (int)newFrame_g;
								TB.newFrame = boneList[boneListIndex].startFrame;
							}
							else
							{
								if (newFrame_g >= endFrame)
								{
									newFrame_g=endFrame+fmodf(newFrame_g-endFrame,animSize)-animSize;
								}
								// now figure out what we are lerping between
								// delta is the fraction between this frame and the next, since the new anim is always at a .0f;
								TB.backlerp = (newFrame_g - (int)newFrame_g);
								// frames are easy to calculate
								TB.currentFrame = (int)newFrame_g;
								// should we be creating a virtual frame?
								if (newFrame_g >= endFrame - 1)
								{
									TB.newFrame = boneList[boneListIndex].startFrame;
								}
								else
								{
									TB.newFrame = TB.currentFrame + 1;
								}
							}
						}
						// sanity check
						assert ((TB.newFrame < endFrame && TB.newFrame >= boneList[boneListIndex].startFrame) || animSize < 10);
					}
					else
					{
						if ((boneList[boneListIndex].flags & BONE_ANIM_OVERRIDE_FREEZE) == BONE_ANIM_OVERRIDE_FREEZE)
						{
							// if we are supposed to reset the default anim, then do so
							if (animSpeed > 0.0f)
							{
								TB.currentFrame = boneList[boneListIndex].endFrame - 1;
							}
							else
							{
								TB.currentFrame = boneList[boneListIndex].endFrame + 1;
							}

							TB.newFrame = TB.currentFrame;
							TB.backlerp = 0;
						}

						// nope, just stop processing this bone. And do nothing	- let the bone take the parents anim info
			   		}
				}
				else //
				{
					if (animSpeed> 0.0f)
					{

						TB.currentFrame = (int)newFrame_g;

						// figure out the difference between the two frames	- we have to decide what frame and what percentage of that
						// frame we want to display
						TB.backlerp = (newFrame_g - TB.currentFrame);

						TB.newFrame = TB.currentFrame + 1;
						if (TB.newFrame >= (int)endFrame)
						{
							// we only want to lerp with the first frame of the anim if we are looping
							if (boneList[boneListIndex].flags & BONE_ANIM_OVERRIDE_LOOP)
							{
					  			TB.newFrame = boneList[boneListIndex].startFrame;
							}
							// if we intend to end this anim or freeze after this, then just keep on the last frame
							else
							{
								TB.newFrame = boneList[boneListIndex].endFrame;
							}
						}
					}
					else
					{
						TB.backlerp = (ceilf(newFrame_g)-newFrame_g);
						TB.currentFrame = ceilf(newFrame_g);
						if (TB.currentFrame>boneList[boneListIndex].startFrame)
						{
							TB.currentFrame=boneList[boneListIndex].startFrame;
							TB.newFrame = TB.currentFrame;
							TB.backlerp=0.0f;
						}
						else
						{
							TB.newFrame=TB.currentFrame-1;
							// are we now on the end frame?
							if (TB.newFrame < endFrame+1)
							{
								if (boneList[boneListIndex].flags & BONE_ANIM_OVERRIDE_LOOP)
								{
						  			TB.newFrame = boneList[boneListIndex].startFrame;
								}
								else
								{
									TB.newFrame = boneList[boneListIndex].endFrame+1;
								}
							}
						}
					}
				}
			}
			else
			{
				if (animSpeed<0.0f)
				{
					TB.currentFrame = boneList[boneListIndex].endFrame+1;
				}
				else
				{
					TB.currentFrame = boneList[boneListIndex].endFrame-1;
				}
				if (TB.currentFrame<0)
				{
					TB.currentFrame=0;
				}
				TB.newFrame = TB.currentFrame;
				TB.backlerp = 0;

			}
#if DEBUG_G2_TIMING
			printTiming=true;
#endif
		}
	}

	//If either of these things happen the code below will choke to death miserably. Or so I gather.
	//Seems to only happen when the server lags badly and cuts off updates to the client state, perhaps
	//it doesn't like extremely long intervals between updating the animation state?
	if (TB.currentFrame < 0 || TB.newFrame < 0)
	{
		return;
	}
	else if (TB.blendMode && (TB.blendFrame < 0 || TB.blendOldFrame < 0))
	{
		return;
	}
#if DEBUG_G2_TIMING
	if (printTiming&&boneListIndex==2)
	{
		char mess[1000];
		if (TB.blendMode)
		{
			sprintf(mess,"frb[%2d] %5d   %5d %5d %5d %5d  %f %f\n",boneListIndex,TB.incomingTime,(int)TB.newFrame,(int)TB.currentFrame,(int)TB.blendFrame,(int)TB.blendOldFrame,TB.backlerp,TB.blendLerp);
		}
		else
		{
			sprintf(mess,"fra[%2d] %5d   %5d %5d              %f\n",boneListIndex,TB.incomingTime,TB.newFrame,TB.currentFrame,TB.backlerp);
		}
		OutputDebugString(mess);
		const boneInfo_t &bone=boneList[boneListIndex];
		if (bone.flags&BONE_ANIM_BLEND)
		{
			sprintf(mess,"                                                                    bfb[%2d] %5d  %5d  (%5d-%5d) %4.2f %4x   bt(%5d-%5d) %7.2f %5d\n",
				boneListIndex,
				TB.incomingTime,
				bone.startTime,
				bone.startFrame,
				bone.endFrame,
				bone.animSpeed,
				bone.flags,
				bone.blendStart,
				bone.blendStart+bone.blendTime,
				bone.blendFrame,
				bone.blendLerpFrame
				);
		}
		else
		{
			sprintf(mess,"                                                                    bfa[%2d] %5d  %5d  (%5d-%5d) %4.2f %4x\n",
				boneListIndex,
				TB.incomingTime,
				bone.startTime,
				bone.startFrame,
				bone.endFrame,
				bone.animSpeed,
				bone.flags
				);
		}
		OutputDebugString(mess);
	}
#endif

//	const mdxaCompBone_t	*compBonePointer = (mdxaCompBone_t *)((byte *)TB.header + TB.header->ofsCompBonePool);

	// are we blending with another frame of anim?
	if (TB.blendMode)
	{
		const float backlerp = TB.blendFrame - (int)TB.blendFrame;
		const float frontlerp = 1.0f - backlerp;

		// figure out where the location of the blended animation data is
//		const mdxaFrame_t	*bFrame =	(mdxaFrame_t *)((byte *)TB.header + TB.header->ofsFrames + (int)TB.blendFrame * TB.frameSize );
//		const mdxaFrame_t	*boldFrame =(mdxaFrame_t *)((byte *)TB.header + TB.header->ofsFrames + TB.blendOldFrame * TB.frameSize );

//		MC_UnCompress(tbone[3].matrix,compBonePointer[bFrame->boneIndexes[TB.child]].Comp);
//		MC_UnCompress(tbone[4].matrix,compBonePointer[boldFrame->boneIndexes[TB.child]].Comp);
		// (tbone[3] and tbone[4] hold the frames when they are not cached)
		const mdxaBone_t &blendBone = G2_BoneFrame(TB, (int)TB.blendFrame, tbone[3]);
		const mdxaBone_t &blendOldBone = G2_BoneFrame(TB, TB.blendOldFrame, tbone[4]);

		for ( j = 0 ; j < 12 ; j++ )
		{
			((float *)&tbone[5])[j] = (backlerp * ((const float *)&blendBone)[j])
				+ (frontlerp * ((const float *)&blendOldBone)[j]);
		}
	}

	// figure out where the location of the bone animation data is
	assert (TB.header->numFrames > TB.currentFrame);//validate the frame we're about to grab
//	const mdxaFrame_t	*aoldFrame = (mdxaFrame_t *)((byte *)TB.header + TB.header->ofsFrames + TB.currentFrame * TB.frameSize );

	// figure out where the bone hirearchy info is
	offsets = (mdxaSkelOffsets_t *)((byte *)TB.header + sizeof(mdxaHeader_t));
	skel = (mdxaSkel_t *)((byte *)TB.header + sizeof(mdxaHeader_t) + offsets->offsets[TB.child]);
  	//
  	// lerp this bone - use the temp space on the ref entity to put the bone transforms into
  	//
  	if (!TB.backlerp)
  	{
// 		MC_UnCompress(tbone[2].matrix,compBonePointer[aoldFrame->boneIndexes[TB.child]].Comp);
		const mdxaBone_t &currentBone = G2_BoneFrame(TB, TB.currentFrame, tbone[2]);
		if (&currentBone != &tbone[2])
		{
			tbone[2] = currentBone;
		}

		// blend in the other frame if we need to
		if (TB.blendMode)
		{
		float blendFrontlerp = 1.0f - TB.blendLerp;
	  		for ( j = 0 ; j < 12 ; j++ )
			{
  				((float *)&tbone[2])[j] = (TB.blendLerp * ((float *)&tbone[2])[j])
					+ (blendFrontlerp * ((float *)&tbone[5])[j]);
			}
		}

  		if (TB.rootBone)
		{
			// now multiply by the root matrix, so we can offset this model should we need to
			Multiply_3x4Matrix(&TB.bonePtr[TB.child].second, &TB.rootMatrix, &tbone[2]);
 		}
  	}
	else
  	{
		const float frontlerp = 1.0f - TB.backlerp;
		// figure out where the location of the bone animation data is
		assert (TB.header->numFrames > TB.newFrame);//validate the frame we're about to grab
//		const mdxaFrame_t	*aFrame = (mdxaFrame_t *)((byte *)TB.header + TB.header->ofsFrames + TB.newFrame * TB.frameSize );

//		MC_UnCompress(tbone[0].matrix,compBonePointer[aFrame->boneIndexes[TB.child]].Comp);
//		MC_UnCompress(tbone[1].matrix,compBonePointer[aoldFrame->boneIndexes[TB.child]].Comp);
		// the current frame first: see G2_BoneFrame
		const mdxaBone_t &currentBone = G2_BoneFrame(TB, TB.currentFrame, tbone[1]);
		const mdxaBone_t &newBone = G2_BoneFrame(TB, TB.newFrame, tbone[0]);

		for ( j = 0 ; j < 12 ; j++ )
		{
			((float *)&tbone[2])[j] = (TB.backlerp * ((const float *)&newBone)[j])
				+ (frontlerp * ((const float *)&currentBone)[j]);
		}

		// blend in the other frame if we need to
		if (TB.blendMode)
		{
			const float blendFrontlerp = 1.0f - TB.blendLerp;
			for ( j = 0 ; j < 12 ; j++ )
			{
				((float *)&tbone[2])[j] = (TB.blendLerp * ((float *)&tbone[2])[j])
					+ (blendFrontlerp * ((float *)&tbone[5])[j]);
			}
		}

		if (TB.rootBone)
		{
			// now multiply by the root matrix, so we can offset this model should we need to
			Multiply_3x4Matrix(&TB.bonePtr[TB.child].second, &TB.rootMatrix, &tbone[2]);
		}
	}


	if (angleOverride & BONE_ANGLES_REPLACE)
	{
		mdxaBone_t temp, firstPass;
		mdxaBone_t &bone = TB.bonePtr[TB.child].second;
		boneInfo_t &boneOverride = boneList[boneListIndex];
		// give us the matrix the animation thinks we should have, so we can get the correct X&Y coors
		Multiply_3x4Matrix(&firstPass, &TB.bonePtr[TB.parent].second, &tbone[2]);

		// are we attempting to blend with the base animation? and still within blend time?
		if (boneOverride.boneBlendTime && (((boneOverride.boneBlendTime + boneOverride.boneBlendStart) < TB.incomingTime)))
		{
			// ok, we are supposed to be blending. Work out lerp
			const float blendTime = TB.incomingTime - boneList[boneListIndex].boneBlendStart;
			float blendLerp = (blendTime / boneList[boneListIndex].boneBlendTime);
			if (blendLerp <= 1)
			{
				if (blendLerp < 0)
				{
					assert(0);
				}

				// now work out the matrix we want to get *to* - firstPass is where we are coming *from*
				Multiply_3x4Matrix(&temp, &firstPass, &skel->BasePoseMat);

				const float	matrixScale = VectorLength((float*)&temp);

				for (int i=0; i<3;i++)
				{
					for(int x=0;x<3; x++)
					{
						boneOverride.newMatrix.matrix[i][x] *= matrixScale;
					}
				}

				boneOverride.newMatrix.matrix[0][3] = temp.matrix[0][3];
				boneOverride.newMatrix.matrix[1][3] = temp.matrix[1][3];
				boneOverride.newMatrix.matrix[2][3] = temp.matrix[2][3];

				Multiply_3x4Matrix(&temp, &boneOverride.newMatrix,&skel->BasePoseMatInv);

				// now do the blend into the destination
				const float blendFrontlerp = 1.0f - blendLerp;
				for ( j = 0 ; j < 12 ; j++ )
				{
					((float *)&bone)[j] = (blendLerp * ((float *)&temp)[j])
						+ (blendFrontlerp * ((float *)&firstPass)[j]);
				}
			}
			else
			{
				bone = firstPass;
			}
		}
		// no, so just override it directly
		else
		{

			Multiply_3x4Matrix(&temp, &firstPass, &skel->BasePoseMat);
			const float	matrixScale = VectorLength((float*)&temp);

			for (int i=0; i<3;i++)
			{
				for(int x=0;x<3; x++)
				{
					boneOverride.newMatrix.matrix[i][x] *= matrixScale;
				}
			}

			boneOverride.newMatrix.matrix[0][3] = temp.matrix[0][3];
			boneOverride.newMatrix.matrix[1][3] = temp.matrix[1][3];
			boneOverride.newMatrix.matrix[2][3] = temp.matrix[2][3];

			Multiply_3x4Matrix(&bone, &boneOverride.newMatrix,&skel->BasePoseMatInv);
		}
	}
	else
	if (angleOverride & BONE_ANGLES_PREMULT)
	{
		if (TB.rootBone)
		{
			// use the in coming root matrix as our basis
			Multiply_3x4Matrix(&TB.bonePtr[TB.child].second, &TB.rootMatrix, &boneList[boneListIndex].newMatrix);
		}
		else
		{
			// convert from 3x4 matrix to a 4x4 matrix
			Multiply_3x4Matrix(&TB.bonePtr[TB.child].second, &TB.bonePtr[TB.parent].second, &boneList[boneListIndex].newMatrix);
		}
	}
	else
	// now transform the matrix by it's TB.parent, asumming we have a TB.parent, and we aren't overriding the angles absolutely
	if (!TB.rootBone)
	{
		Multiply_3x4Matrix(&TB.bonePtr[TB.child].second, &TB.bonePtr[TB.parent].second, &tbone[2]);
	}

	// now multiply our resulting bone by an override matrix should we need to
	if (angleOverride & BONE_ANGLES_POSTMULT)
	{
		mdxaBone_t	tempMatrix;
		memcpy (&tempMatrix, &TB.bonePtr[TB.child].second, sizeof(mdxaBone_t));
		Multiply_3x4Matrix(&TB.bonePtr[TB.child].second, &tempMatrix, &boneList[boneListIndex].newMatrix);
	}

	// are the bone that we are resetting to the origin?
	if (TB.child == TB.boltNum)
	{
		//create a world matrix for the new origin
		mdxaBone_t tempMatrix;
		Multiply_3x4Matrix(&tempMatrix, &TB.bonePtr[TB.child].second, &skel->BasePoseMat);
		TB.newModelOrigin[0] = tempMatrix.matrix[0][3];
		TB.newModelOrigin[1] = tempMatrix.matrix[1][3];
		TB.newModelOrigin[2] = tempMatrix.matrix[2][3];
	}

	TB.rootBone = false;
	const int		parent = TB.child;
	const int		newFrame = TB.newFrame;
	const int		currentFrame = TB.currentFrame;
	const float	backLerp = TB.backlerp;
	const bool	blendMode = TB.blendMode;
	const float	blendFrame = TB.blendFrame;
	const int		blendOldFrame = TB.blendOldFrame;
	const float	blendLerp = TB.blendLerp;
	// now work out what children we have to call this recursively for
	for (i=0; i< skel->numChildren; i++)
	{
		TB.newFrame = newFrame;
		TB.currentFrame = currentFrame;
		TB.backlerp = backLerp;
		TB.parent = parent;
		TB.child = skel->children[i];
		TB.blendFrame = blendFrame;
		TB.blendOldFrame = blendOldFrame;
		TB.blendMode = blendMode;
		TB.blendLerp = blendLerp;
		G2_TransformBone(TB);
	}
}

void G2_SetUpBolts( mdxaHeader_t *header, CGhoul2Info &ghoul2, mdxaBone_v &bonePtr, boltInfo_v &boltList)
{
	mdxaSkel_t		*skel;
	mdxaSkelOffsets_t *offsets;
	offsets = (mdxaSkelOffsets_t *)((byte *)header + sizeof(mdxaHeader_t));

	for (size_t i = 0; i < boltList.size(); i++)
	{
		if (boltList[i].boneNumber != -1)
		{
			// figure out where the bone hirearchy info is
			skel = (mdxaSkel_t *)((byte *)header + sizeof(mdxaHeader_t) + offsets->offsets[boltList[i].boneNumber]);
			Multiply_3x4Matrix(&boltList[i].position, &bonePtr[boltList[i].boneNumber].second, &skel->BasePoseMat);
		}
	}
}


// the largest skeleton whose bone list entries G2_TransformGhoulBones indexes
// (the humanoid has 72 bones)
#define G2_MAX_OVERRIDE_INDEXES 256

// start the recursive hirearchial bone transform and lerp process for this model
void G2_TransformGhoulBones( mdxaHeader_t *header, int *usedBoneList, boneInfo_v &rootBoneList, mdxaBone_v &bonePtr, boltInfo_v &boltList,
							mdxaBone_t &rootMatrix, CGhoul2Info &ghoul2, int time, int boneCount)
{
	int				frameSize, i;
	int				rootBoneIndex = 0;

	frameSize = 0;//	unused	(int)( &((mdxaFrame_t *)0)->boneIndexes[ header->numBones ] );

	// figure out where our rootbone is
	for (i=0; i<boneCount; i++)
	{
		if (usedBoneList[i])
		{
			rootBoneIndex = i;
			break;
		}
	}

	// now recursively call the bone transform routines using the bone hirearchy
	CTransformBone TB(ghoul2.mAnimFrameDefault, ghoul2.mAnimFrameDefault, 0, rootBoneIndex, frameSize, header, 0.0f, usedBoneList,
					  rootBoneList, bonePtr, boltList, rootMatrix, true, time, 0, 0, false, 0,  ghoul2.mNewOrigin);

	// FE-3: the entry of the bone list that overrides each bone, the first
	// one as G2_Find_Bone_In_List finds it, instead of a search of the list
	// per bone (the transform changes no bone number of the list)
	int overrideIndex[G2_MAX_OVERRIDE_INDEXES];
	if (boneCount > 0 && boneCount <= G2_MAX_OVERRIDE_INDEXES)
	{
		for (i=0; i<boneCount; i++)
		{
			overrideIndex[i] = -1;
		}
		for (i=(int)rootBoneList.size()-1; i>=0; i--)
		{
			if ((unsigned)rootBoneList[i].boneNumber < (unsigned)boneCount)
			{
				overrideIndex[rootBoneList[i].boneNumber] = i;
			}
		}
		TB.overrideIndex = overrideIndex;
		TB.numOverrideIndexes = boneCount;
	}
	TB.frameCache = G2_FrameCache(ghoul2, header, header->numBones);

	G2_TransformBone (TB);
	// now set up the bolt positions for those bolts required.
	G2_SetUpBolts(header, ghoul2, bonePtr, boltList);

}


#define MDX_TAG_ORIGIN 2

//======================================================================
//
// Surface Manipulation code


// We've come across a surface that's designated as a bolt surface, process it and put it in the appropriate bolt place
void G2_ProcessSurfaceBolt(mdxaBone_v &bonePtr, mdxmSurface_t *surface, int boltNum, boltInfo_v &boltList, surfaceInfo_t *surfInfo, model_t *mod)
{
	mdxmVertex_t	*v, *vert0, *vert1, *vert2;
	vec3_t			axes[3], sides[3];
	float			pTri[3][3], d;
	int				j, k;

	// now there are two types of tag surface - model ones and procedural generated types - lets decide which one we have here.
	if (surfInfo && surfInfo->offFlags == G2SURFACEFLAG_GENERATED)
	{
		int surfNumber = surfInfo->genPolySurfaceIndex & 0x0ffff;
		int	polyNumber = (surfInfo->genPolySurfaceIndex >> 16) & 0x0ffff;

		// find original surface our original poly was in.
		mdxmSurface_t	*originalSurf = (mdxmSurface_t *)G2_FindSurface((void*)mod, surfNumber, surfInfo->genLod);
		mdxmTriangle_t	*originalTriangleIndexes = (mdxmTriangle_t *)((byte*)originalSurf + originalSurf->ofsTriangles);

		// get the original polys indexes
		int index0 = originalTriangleIndexes[polyNumber].indexes[0];
		int index1 = originalTriangleIndexes[polyNumber].indexes[1];
		int index2 = originalTriangleIndexes[polyNumber].indexes[2];

		// decide where the original verts are

		vert0 = (mdxmVertex_t *) ((byte *)originalSurf + originalSurf->ofsVerts);
		vert0+= index0;

		vert1 = (mdxmVertex_t *) ((byte *)originalSurf + originalSurf->ofsVerts);
		vert1+= index1;

		vert2 = (mdxmVertex_t *) ((byte *)originalSurf + originalSurf->ofsVerts);
		vert2+= index2;

		// clear out the triangle verts to be
		VectorClear( pTri[0] );
		VectorClear( pTri[1] );
		VectorClear( pTri[2] );

//		mdxmWeight_t	*w;

		int *piBoneRefs = (int*) ((byte*)originalSurf + originalSurf->ofsBoneReferences);

		// now go and transform just the points we need from the surface that was hit originally
//		w = vert0->weights;
		float fTotalWeight = 0.0f;
		int iNumWeights = G2_GetVertWeights( vert0 );
		for ( k = 0 ; k < iNumWeights ; k++ )
		{
			int		iBoneIndex	= G2_GetVertBoneIndex( vert0, k );
			float	fBoneWeight	= G2_GetVertBoneWeight( vert0, k, fTotalWeight, iNumWeights );

			pTri[0][0] += fBoneWeight * ( DotProduct( bonePtr[piBoneRefs[iBoneIndex]].second.matrix[0], vert0->vertCoords ) + bonePtr[piBoneRefs[iBoneIndex]].second.matrix[0][3] );
			pTri[0][1] += fBoneWeight * ( DotProduct( bonePtr[piBoneRefs[iBoneIndex]].second.matrix[1], vert0->vertCoords ) + bonePtr[piBoneRefs[iBoneIndex]].second.matrix[1][3] );
			pTri[0][2] += fBoneWeight * ( DotProduct( bonePtr[piBoneRefs[iBoneIndex]].second.matrix[2], vert0->vertCoords ) + bonePtr[piBoneRefs[iBoneIndex]].second.matrix[2][3] );
		}
//		w = vert1->weights;
		fTotalWeight = 0.0f;
		iNumWeights = G2_GetVertWeights( vert1 );
		for ( k = 0 ; k < iNumWeights ; k++ )
		{
			int		iBoneIndex	= G2_GetVertBoneIndex( vert1, k );
			float	fBoneWeight	= G2_GetVertBoneWeight( vert1, k, fTotalWeight, iNumWeights );

			pTri[1][0] += fBoneWeight * ( DotProduct( bonePtr[piBoneRefs[iBoneIndex]].second.matrix[0], vert1->vertCoords ) + bonePtr[piBoneRefs[iBoneIndex]].second.matrix[0][3] );
			pTri[1][1] += fBoneWeight * ( DotProduct( bonePtr[piBoneRefs[iBoneIndex]].second.matrix[1], vert1->vertCoords ) + bonePtr[piBoneRefs[iBoneIndex]].second.matrix[1][3] );
			pTri[1][2] += fBoneWeight * ( DotProduct( bonePtr[piBoneRefs[iBoneIndex]].second.matrix[2], vert1->vertCoords ) + bonePtr[piBoneRefs[iBoneIndex]].second.matrix[2][3] );
		}
//		w = vert2->weights;
		fTotalWeight = 0.0f;
		iNumWeights = G2_GetVertWeights( vert2 );
		for ( k = 0 ; k < iNumWeights ; k++ )
		{
			int		iBoneIndex	= G2_GetVertBoneIndex( vert2, k );
			float	fBoneWeight	= G2_GetVertBoneWeight( vert2, k, fTotalWeight, iNumWeights );

			pTri[2][0] += fBoneWeight * ( DotProduct( bonePtr[piBoneRefs[iBoneIndex]].second.matrix[0], vert2->vertCoords ) + bonePtr[piBoneRefs[iBoneIndex]].second.matrix[0][3] );
			pTri[2][1] += fBoneWeight * ( DotProduct( bonePtr[piBoneRefs[iBoneIndex]].second.matrix[1], vert2->vertCoords ) + bonePtr[piBoneRefs[iBoneIndex]].second.matrix[1][3] );
			pTri[2][2] += fBoneWeight * ( DotProduct( bonePtr[piBoneRefs[iBoneIndex]].second.matrix[2], vert2->vertCoords ) + bonePtr[piBoneRefs[iBoneIndex]].second.matrix[2][3] );
		}

		vec3_t normal;
		vec3_t up;
		vec3_t right;
		vec3_t vec0, vec1;
		// work out baryCentricK
		float baryCentricK = 1.0f - (surfInfo->genBarycentricI + surfInfo->genBarycentricJ);

		// now we have the model transformed into model space, now generate an origin.
		boltList[boltNum].position.matrix[0][3] = (pTri[0][0] * surfInfo->genBarycentricI) + (pTri[1][0] * surfInfo->genBarycentricJ) + (pTri[2][0] * baryCentricK);
		boltList[boltNum].position.matrix[1][3] = (pTri[0][1] * surfInfo->genBarycentricI) + (pTri[1][1] * surfInfo->genBarycentricJ) + (pTri[2][1] * baryCentricK);
		boltList[boltNum].position.matrix[2][3] = (pTri[0][2] * surfInfo->genBarycentricI) + (pTri[1][2] * surfInfo->genBarycentricJ) + (pTri[2][2] * baryCentricK);

		// generate a normal to this new triangle
		VectorSubtract(pTri[0], pTri[1], vec0);
		VectorSubtract(pTri[2], pTri[1], vec1);

		CrossProduct(vec0, vec1, normal);
		VectorNormalize(normal);

		// forward vector
		boltList[boltNum].position.matrix[0][0] = normal[0];
		boltList[boltNum].position.matrix[1][0] = normal[1];
		boltList[boltNum].position.matrix[2][0] = normal[2];

		// up will be towards point 0 of the original triangle.
		// so lets work it out. Vector is hit point - point 0
		up[0] = boltList[boltNum].position.matrix[0][3] - pTri[0][0];
		up[1] = boltList[boltNum].position.matrix[1][3] - pTri[0][1];
		up[2] = boltList[boltNum].position.matrix[2][3] - pTri[0][2];

		// normalise it
		VectorNormalize(up);

		// that's the up vector
		boltList[boltNum].position.matrix[0][1] = up[0];
		boltList[boltNum].position.matrix[1][1] = up[1];
		boltList[boltNum].position.matrix[2][1] = up[2];

		// right is always straight

		CrossProduct( normal, up, right );
		// that's the up vector
		boltList[boltNum].position.matrix[0][2] = right[0];
		boltList[boltNum].position.matrix[1][2] = right[1];
		boltList[boltNum].position.matrix[2][2] = right[2];


	}
	// no, we are looking at a normal model tag
	else
	{
		int *piBoneRefs;

		assert(surface);
		piBoneRefs = (int*) ((byte*)surface + surface->ofsBoneReferences);

		// whip through and actually transform each vertex
		v = (mdxmVertex_t *) ((byte *)surface + surface->ofsVerts);
		for ( j = 0; j < 3; j++ )
		{
//			mdxmWeight_t	*w;

			VectorClear( pTri[j] );
 //			w = v->weights;

			const int iNumWeights = G2_GetVertWeights( v );
			float fTotalWeight = 0.0f;
			for ( k = 0 ; k < iNumWeights ; k++ )
			{
				int		iBoneIndex	= G2_GetVertBoneIndex( v, k );
				float	fBoneWeight	= G2_GetVertBoneWeight( v, k, fTotalWeight, iNumWeights );

				//bone = bonePtr + piBoneRefs[w->boneIndex];

				pTri[j][0] += fBoneWeight * ( DotProduct( bonePtr[piBoneRefs[iBoneIndex]].second.matrix[0], v->vertCoords ) + bonePtr[piBoneRefs[iBoneIndex]].second.matrix[0][3] );
				pTri[j][1] += fBoneWeight * ( DotProduct( bonePtr[piBoneRefs[iBoneIndex]].second.matrix[1], v->vertCoords ) + bonePtr[piBoneRefs[iBoneIndex]].second.matrix[1][3] );
				pTri[j][2] += fBoneWeight * ( DotProduct( bonePtr[piBoneRefs[iBoneIndex]].second.matrix[2], v->vertCoords ) + bonePtr[piBoneRefs[iBoneIndex]].second.matrix[2][3] );
			}

			v++;// = (mdxmVertex_t *)&v->weights[/*v->numWeights*/surface->maxVertBoneWeights];
		}

		// clear out used arrays
		memset( axes, 0, sizeof( axes ) );
		memset( sides, 0, sizeof( sides ) );

		// work out actual sides of the tag triangle
		for ( j = 0; j < 3; j++ )
		{
			sides[j][0] = pTri[(j+1)%3][0] - pTri[j][0];
			sides[j][1] = pTri[(j+1)%3][1] - pTri[j][1];
			sides[j][2] = pTri[(j+1)%3][2] - pTri[j][2];
		}

		// do math trig to work out what the matrix will be from this triangle's translated position
 		VectorNormalize2( sides[iG2_TRISIDE_LONGEST], axes[0] );
 		VectorNormalize2( sides[iG2_TRISIDE_SHORTEST], axes[1] );

 		// project shortest side so that it is exactly 90 degrees to the longer side
 		d = DotProduct( axes[0], axes[1] );
 		VectorMA( axes[0], -d, axes[1], axes[0] );
 		VectorNormalize2( axes[0], axes[0] );

 		CrossProduct( sides[iG2_TRISIDE_LONGEST], sides[iG2_TRISIDE_SHORTEST], axes[2] );
 		VectorNormalize2( axes[2], axes[2] );

 		// set up location in world space of the origin point in out going matrix
 		boltList[boltNum].position.matrix[0][3] = pTri[MDX_TAG_ORIGIN][0];
 		boltList[boltNum].position.matrix[1][3] = pTri[MDX_TAG_ORIGIN][1];
 		boltList[boltNum].position.matrix[2][3] = pTri[MDX_TAG_ORIGIN][2];

 		// copy axis to matrix - do some magic to orient minus Y to positive X and so on so bolt on stuff is oriented correctly
		boltList[boltNum].position.matrix[0][0] = axes[1][0];
		boltList[boltNum].position.matrix[0][1] = axes[0][0];
		boltList[boltNum].position.matrix[0][2] = -axes[2][0];

		boltList[boltNum].position.matrix[1][0] = axes[1][1];
		boltList[boltNum].position.matrix[1][1] = axes[0][1];
		boltList[boltNum].position.matrix[1][2] = -axes[2][1];

		boltList[boltNum].position.matrix[2][0] = axes[1][2];
		boltList[boltNum].position.matrix[2][1] = axes[0][2];
		boltList[boltNum].position.matrix[2][2] = -axes[2][2];
	}

}


// now go through all the generated surfaces that aren't included in the model surface hierarchy and create the correct bolt info for them
void G2_ProcessGeneratedSurfaceBolts(CGhoul2Info &ghoul2, mdxaBone_v &bonePtr, model_t *mod_t)
{
	// look through the surfaces off the end of the pre-defined model surfaces
	for (size_t i = 0; i < ghoul2.mSlist.size(); i++)
	{
		// only look for bolts if we are actually a generated surface, and not just an overriden one
		if (ghoul2.mSlist[i].offFlags & G2SURFACEFLAG_GENERATED)
		{
			// well alrighty then. Lets see if there is a bolt that is attempting to use it
			int boltNum = G2_Find_Bolt_Surface_Num(ghoul2.mBltlist, i, G2SURFACEFLAG_GENERATED);
			// yes - ok, processing time.
			if (boltNum != -1)
			{
				G2_ProcessSurfaceBolt(bonePtr, NULL, boltNum, ghoul2.mBltlist, &ghoul2.mSlist[i], mod_t);
			}
		}
	}
}

#ifndef DEDICATED
// Ghoul2 surfaces of the frame. Drawsurfs point at them until the back end
// has drawn every view of the frame, the glow pass included, so they live
// until the next frame starts (R_ResetRenderableSurfaces in RE_BeginFrame)
// instead of each being allocated and deleted: no allocations in the hot
// path, and no leak when the glow pass that deleted glowing surfaces is
// skipped (RDF_NOWORLDMODEL scenes) or a drawsurf is dropped.
static CRenderableSurface	renderableSurfaces[MAX_DRAWSURFS];
static int					numRenderableSurfaces;

// a drawsurf for a Ghoul2 surface, pointing at the bones transformed for it.
// Past MAX_DRAWSURFS of them in a frame (the drawsurf ring has wrapped by
// then anyway) only the drawsurf is dropped: the caller still processes the
// surface's bolts and its children.
static void R_AddGhoulDrawSurf( mdxmSurface_t *surface, void *boneList, shader_t *shader, int fogNum ) {
	if ( numRenderableSurfaces >= MAX_DRAWSURFS ) {
		return;
	}
	CRenderableSurface *newSurf = &renderableSurfaces[numRenderableSurfaces++];

	newSurf->surfaceData = surface;
	newSurf->boneList = boneList;
	R_AddDrawSurf( (surfaceType_t *)newSurf, shader, fogNum, qfalse );
}

void R_ResetRenderableSurfaces( void ) {
	numRenderableSurfaces = 0;
}

// a surface whose skin surface G2_SkinSurfaces has not looked up yet
#define G2_SKIN_SURFACE_UNKNOWN	(-2)

// the index of the first surface of the skin with this name, -1: none
static int G2_FindSkinSurface( const skin_t *skin, const char *surfaceName ) {
	for ( int j = 0 ; j < skin->numSurfaces ; j++ ) {
		// the names have both been lowercased
		if ( !strcmp( skin->surfaces[j]->name, surfaceName ) ) {
			return j;
		}
	}
	return -1;
}

// set up each surface ready for rendering in the back end
void RenderSurfaces(CRenderSurface &RS)
{
	int			i;
	shader_t	*shader = 0;
	int			offFlags = 0;

	// back track and get the surfinfo struct for this surface
	mdxmSurface_t			*surface = (mdxmSurface_t *)G2_FindSurface((void *)RS.currentModel, RS.surfaceNum, RS.lod);
	mdxmHierarchyOffsets_t	*surfIndexes = (mdxmHierarchyOffsets_t *)((byte *)RS.currentModel->mdxm + sizeof(mdxmHeader_t));
	mdxmSurfHierarchy_t		*surfInfo = (mdxmSurfHierarchy_t *)((byte *)surfIndexes + surfIndexes->offsets[surface->thisSurfaceIndex]);

	// see if we have an override surface in the surface list
	surfaceInfo_t	*surfOverride = G2_FindOverrideSurface(RS.surfaceNum, RS.rootSList);

	// really, we should use the default flags for this surface unless it's been overriden
	offFlags = surfInfo->flags;

	// set the off flags if we have some
	if (surfOverride)
	{
		offFlags = surfOverride->offFlags;
	}

	// if this surface is not off, add it to the shader render list
	if (!offFlags)
	{
 		if ( RS.cust_shader )
		{
			shader = RS.cust_shader;
		}
		else if ( RS.skin )
		{
			int		j;

			// match the surface name to something in the skin file
			const int surfaceIndex = surface->thisSurfaceIndex;
			if ( RS.skinSurfaces && (unsigned)surfaceIndex < (unsigned)RS.currentModel->mdxm->numSurfaces )
			{
				// FE-3: looked up the first time this surface is drawn with this skin
				int &skinSurface = RS.skinSurfaces[surfaceIndex];
				if ( skinSurface == G2_SKIN_SURFACE_UNKNOWN )
				{
					skinSurface = G2_FindSkinSurface( RS.skin, surfInfo->name );
				}
				j = skinSurface;
			}
			else
			{
				j = G2_FindSkinSurface( RS.skin, surfInfo->name );
			}
			shader = ( j >= 0 ) ? RS.skin->surfaces[j]->shader : tr.defaultShader;
		}
		else
		{
			shader = R_GetShaderByHandle( surfInfo->shaderIndex );
		}
		// we will add shadows even if the main object isn't visible in the view

		// stencil shadows can't do personal models unless I polyhedron clip
		if ( !RS.personalModel
			&& r_shadows->integer == 2
			&& RS.fogNum == 0
			&& !(RS.renderfx & ( RF_NOSHADOW | RF_DEPTHHACK ) )
			&& shader->sort == SS_OPAQUE )
		{		// set the surface info to point at the where the transformed bone list is going to be for when the surface gets rendered out
			R_AddGhoulDrawSurf( surface, &RS.bonePtr, tr.shadowShader, 0 );
		}

		// projection shadows work fine with personal models
		if ( r_shadows->integer == 3
			&& RS.fogNum == 0
			&& (RS.renderfx & RF_SHADOW_PLANE )
			&& shader->sort == SS_OPAQUE )
		{		// set the surface info to point at the where the transformed bone list is going to be for when the surface gets rendered out
			R_AddGhoulDrawSurf( surface, &RS.bonePtr, tr.projectionShadowShader, 0 );
		}

		// don't add third_person objects if not viewing through a portal
		if ( !RS.personalModel )
		{		// set the surface info to point at the where the transformed bone list is going to be for when the surface gets rendered out
			R_AddGhoulDrawSurf( surface, &RS.bonePtr, shader, RS.fogNum );
		}
	}

	// is this surface considered a bolt surface?
	if (offFlags & G2SURFACEFLAG_ISBOLT)
	{
		// well alrighty then. Lets see if there is a bolt that is attempting to use it
		int boltNum = G2_Find_Bolt_Surface_Num(RS.boltList, RS.surfaceNum, 0);
		// yes - ok, processing time.
		if (boltNum != -1)
		{
			mdxmSurface_t *processSurface = surface;

			if (surface->numVerts == 0) {
				// workaround for JKA models - some of them store bolt
				// surface data only in LOD 0 surface, where others
				// are empty. JKA engine uses only LOD 0 bolt surfaces.
				processSurface = (mdxmSurface_t *)G2_FindSurface((void *)RS.currentModel, RS.surfaceNum, 0);
			}

			G2_ProcessSurfaceBolt(RS.bonePtr, processSurface, boltNum, RS.boltList, surfOverride, RS.currentModel);
		}
	}

	// if we are turning off all descendants, then stop this recursion now
	if (offFlags & G2SURFACEFLAG_NODESCENDANTS)
	{
		return;
	}

	// now recursively call for the children
	for (i=0; i< surfInfo->numChildren; i++)
	{
		RS.surfaceNum = surfInfo->childIndexes[i];
		RenderSurfaces(RS);
	}
}
#endif //!DEDICATED


// build the used bone list so when doing bone transforms we can determine if we need to do it or not
void G2_ConstructUsedBoneList(CConstructBoneList &CBL)
{
	int	 		i, j;
	int			offFlags = 0;

	// back track and get the surfinfo struct for this surface
	const mdxmSurface_t			*surface = (mdxmSurface_t *)G2_FindSurface((void *)CBL.currentModel, CBL.surfaceNum, 0);
	const mdxmHierarchyOffsets_t	*surfIndexes = (mdxmHierarchyOffsets_t *)((byte *)CBL.currentModel->mdxm + sizeof(mdxmHeader_t));
	const mdxmSurfHierarchy_t	*surfInfo = (const mdxmSurfHierarchy_t *)((const byte *)surfIndexes + surfIndexes->offsets[surface->thisSurfaceIndex]);
	const model_t				*mod_a = R_GetModelByHandle(CBL.currentModel->mdxm->animIndex);
	const mdxaSkelOffsets_t		*offsets = (mdxaSkelOffsets_t *)((byte *)mod_a->mdxa + sizeof(mdxaHeader_t));
	const mdxaSkel_t			*skel, *childSkel;

	// see if we have an override surface in the surface list
	const surfaceInfo_t	*surfOverride = G2_FindOverrideSurface(CBL.surfaceNum, CBL.rootSList);

	// really, we should use the default flags for this surface unless it's been overriden
	offFlags = surfInfo->flags;

	// set the off flags if we have some
	if (surfOverride)
	{
		offFlags = surfOverride->offFlags;
	}

	// if this surface is not off, add it to the shader render list
	if (!(offFlags & G2SURFACEFLAG_OFF))
	{
		const int	*bonesReferenced = (const int *)((const byte*)surface + surface->ofsBoneReferences);
		// now whip through the bones this surface uses
		for (i=0; i<surface->numBoneReferences;i++)
		{
			int iBoneIndex = bonesReferenced[i];
			CBL.boneUsedList[iBoneIndex] = 1;

			// now go and check all the descendant bones attached to this bone and see if any have the always flag on them. If so, activate them
			skel = (mdxaSkel_t *)((byte *)mod_a->mdxa + sizeof(mdxaHeader_t) + offsets->offsets[iBoneIndex]);

			// for every child bone...
			for (j=0; j< skel->numChildren; j++)
			{
				// get the skel data struct for each child bone of the referenced bone
				childSkel = (mdxaSkel_t *)((byte *)mod_a->mdxa + sizeof(mdxaHeader_t) + offsets->offsets[skel->children[j]]);

				// does it have the always on flag on?
				if (childSkel->flags & G2BONEFLAG_ALWAYSXFORM)
				{
					// yes, make sure it's in the list of bones to be transformed.
					CBL.boneUsedList[skel->children[j]] = 1;
				}
			}

			// now we need to ensure that the parents of this bone are actually active...
			//
			int iParentBone = skel->parent;
			while (iParentBone != -1)
			{
				if (CBL.boneUsedList[iParentBone])	// no need to go higher
					break;
				CBL.boneUsedList[iParentBone] = 1;
				skel = (mdxaSkel_t *)((byte *)mod_a->mdxa + sizeof(mdxaHeader_t) + offsets->offsets[iParentBone]);
				iParentBone = skel->parent;
			}
		}
	}
 	else
	// if we are turning off all descendants, then stop this recursion now
	if (offFlags & G2SURFACEFLAG_NODESCENDANTS)
	{
		return;
	}

	// now recursively call for the children
	for (i=0; i< surfInfo->numChildren; i++)
	{
		CBL.surfaceNum = surfInfo->childIndexes[i];
		G2_ConstructUsedBoneList(CBL);
	}
}

/*
==============
G2_SurfaceCache

FE-3: the used bone list of a model (G2_ConstructUsedBoneList) and its bolt
surfaces (G2_FindBoltSurfaces) come from a walk of the surface hierarchy of
its mesh, from its root surface, with its surface overrides. They do not
depend on time, and these seldom change (a model change, a dismemberment):
the model keeps them, and they are walked again only when the mesh, the root
surface or an override differs from what they were made from. The used bone
list is the one each skeleton build made before, root bone included when the
root surface is the first one.
==============
*/
static g2SurfaceCache_t &G2_SurfaceCache( CGhoul2Info &ghoul2, model_t *currentModel )
{
	g2SurfaceCache_t		&cache = ghoul2.mCache.surfaces;
	const surfaceInfo_v		&slist = ghoul2.mSlist;
	size_t					i;

	bool valid = cache.generation == g2CacheGeneration
		&& cache.model == currentModel
		&& cache.surfaceRoot == ghoul2.mSurfaceRoot
		&& cache.slistKey.size() == 2 * slist.size();
	for (i = 0; valid && i < slist.size(); i++)
	{
		valid = cache.slistKey[2 * i] == slist[i].surface && cache.slistKey[2 * i + 1] == slist[i].offFlags;
	}
	if (valid)
	{
		return cache;
	}

	cache.generation = g2CacheGeneration;
	cache.model = currentModel;
	cache.surfaceRoot = ghoul2.mSurfaceRoot;
	cache.slistKey.resize(2 * slist.size());
	for (i = 0; i < slist.size(); i++)
	{
		cache.slistKey[2 * i] = slist[i].surface;
		cache.slistKey[2 * i + 1] = slist[i].offFlags;
	}

	// construct a list of all bones used by this model - this makes the bone transform go a bit faster since it will dump out bones
	// that aren't being used. - NOTE this will screw up any models that have surfaces turned off where the lower surfaces aren't.
	const model_t *animModel = R_GetModelByHandle(currentModel->mdxm->animIndex);
	const int numBones = animModel->mdxa->numBones;
	cache.usedBones.assign(numBones > 0 ? numBones : 1, 0);
	CConstructBoneList	CBL(ghoul2.mSurfaceRoot,
		&cache.usedBones[0],
		ghoul2.mSlist,
		currentModel,
		ghoul2.mBlist
		);
	G2_ConstructUsedBoneList(CBL);
	if (!ghoul2.mSurfaceRoot)
	{
		// make sure the root bone is marked as being referenced
		cache.usedBones[0] = 1;
	}

	cache.boltsBuilt = false;
	return cache;
}

// Go through the model and find just the surfaces that are tagged as bolt on points and have a bolt, in walk order
// (G2_ProcessBoltSurfaces gives them their position) - this is for the server side skeleton construction
static void G2_FindBoltSurfaces(int surfaceNum, CGhoul2Info &ghoul2, model_t *currentModel, vector<g2BoltSurface_t> &boltSurfaces)
{
	int			i;
	int			offFlags = 0;

	// back track and get the surfinfo struct for this surface
	mdxmSurface_t			*surface = (mdxmSurface_t *)G2_FindSurface((void *)currentModel, surfaceNum, 0);
	mdxmHierarchyOffsets_t	*surfIndexes = (mdxmHierarchyOffsets_t *)((byte *)currentModel->mdxm + sizeof(mdxmHeader_t));
	mdxmSurfHierarchy_t		*surfInfo = (mdxmSurfHierarchy_t *)((byte *)surfIndexes + surfIndexes->offsets[surface->thisSurfaceIndex]);

	// see if we have an override surface in the surface list
	surfaceInfo_t	*surfOverride = G2_FindOverrideSurface(surfaceNum, ghoul2.mSlist);

	// really, we should use the default flags for this surface unless it's been overriden
	offFlags = surfInfo->flags;

	// set the off flags if we have some
	if (surfOverride)
	{
		offFlags = surfOverride->offFlags;
	}

	// is this surface considered a bolt surface?
	if (surfInfo->flags & G2SURFACEFLAG_ISBOLT)
	{
		// well alrighty then. Lets see if there is a bolt that is attempting to use it
		int boltNum = G2_Find_Bolt_Surface_Num(ghoul2.mBltlist, surfaceNum, 0);
		// yes - ok, processing time.
		if (boltNum != -1)
		{
			g2BoltSurface_t boltSurface;
			boltSurface.surfaceNum = surfaceNum;
			boltSurface.surface = surface;
			boltSurface.boltNum = boltNum;
			boltSurface.overrideIndex = surfOverride ? (int)(surfOverride - &ghoul2.mSlist[0]) : -1;
			boltSurfaces.push_back(boltSurface);
		}
	}

	// if we are turning off all descendants, then stop this recursion now
	if (offFlags & G2SURFACEFLAG_NODESCENDANTS)
	{
		return;
	}

	// now recursively call for the children
	for (i=0; i< surfInfo->numChildren; i++)
	{
		G2_FindBoltSurfaces(surfInfo->childIndexes[i], ghoul2, currentModel, boltSurfaces);
	}
}

/*
==============
G2_ProcessBoltSurfaces

The position of each bolt on a surface of the model's hierarchy (the
original surfaces, LOD 0), from the bones of its last build. The surfaces
come from the cache of the model (FE-3): which ones the walk finds also
depends on the bolt list.
==============
*/
static void G2_ProcessBoltSurfaces(CGhoul2Info &ghoul2, model_t *currentModel)
{
	g2SurfaceCache_t	&cache = G2_SurfaceCache(ghoul2, currentModel);
	const boltInfo_v	&bolts = ghoul2.mBltlist;
	size_t				i;

	bool valid = cache.boltsBuilt && cache.boltKey.size() == bolts.size();
	for (i = 0; valid && i < bolts.size(); i++)
	{
		valid = cache.boltKey[i] == bolts[i].surfaceNumber;
	}
	if (!valid)
	{
		cache.boltKey.resize(bolts.size());
		for (i = 0; i < bolts.size(); i++)
		{
			cache.boltKey[i] = bolts[i].surfaceNumber;
		}
		cache.boltSurfaces.clear();
		G2_FindBoltSurfaces(ghoul2.mSurfaceRoot, ghoul2, currentModel, cache.boltSurfaces);
		cache.boltsBuilt = true;
	}

	for (i = 0; i < cache.boltSurfaces.size(); i++)
	{
		const g2BoltSurface_t &boltSurface = cache.boltSurfaces[i];
		G2_ProcessSurfaceBolt(ghoul2.mTempBoneList, (mdxmSurface_t *)boltSurface.surface, boltSurface.boltNum, ghoul2.mBltlist,
			boltSurface.overrideIndex >= 0 ? &ghoul2.mSlist[boltSurface.overrideIndex] : NULL, currentModel);
	}
}

#ifndef DEDICATED
/*
==============
G2_SkinSurfaces

FE-3: RenderSurfaces gives a surface the shader of the first surface of the
skin with the same name, found by comparing the name with each one in turn,
for every surface drawn in every view. Which skin surface that is depends
only on the skin and on the mesh: the model keeps it for each of its
surfaces, looked up the first time the surface is drawn with that skin. The
shader is still read from the skin.
==============
*/
static int *G2_SkinSurfaces(CGhoul2Info &ghoul2, const skin_t *skin, const model_t *currentModel)
{
	g2SkinCache_t	&cache = ghoul2.mCache.skin;
	const int		numSurfaces = currentModel->mdxm->numSurfaces;

	if (numSurfaces <= 0)
	{
		return NULL;
	}
	if (cache.generation != g2CacheGeneration || cache.skin != skin || cache.model != currentModel
		|| cache.skinSurface.size() != (size_t)numSurfaces)
	{
		cache.skinSurface.assign(numSurfaces, G2_SKIN_SURFACE_UNKNOWN);
		cache.generation = g2CacheGeneration;
		cache.skin = skin;
		cache.model = currentModel;
	}
	return &cache.skinSurface[0];
}
#endif // !DEDICATED


// The list G2_Sort_Models fills, on the stack for the few models an instance
// usually has (FE-3: no allocation per skeleton build)
#define G2_MODEL_LIST_STACK	16

static int *G2_ModelListAlloc(CGhoul2Info_v &ghoul2, int *stackList)
{
	if (ghoul2.size() <= G2_MODEL_LIST_STACK)
	{
		return stackList;
	}
	return (int*)Z_Malloc((int)ghoul2.size() * 4, TAG_GHOUL2, qtrue);
}

static void G2_ModelListFree(int *modelList, int *stackList)
{
	if (modelList != stackList)
	{
		Z_Free(modelList);
	}
}

// sort all the ghoul models in this list so if they go in reference order. This will ensure the bolt on's are attached to the right place
// on the previous model, since it ensures the model being attached to is built and rendered first.

// NOTE!! This assumes at least one model will NOT have a parent. If it does - we are screwed
static void G2_Sort_Models(CGhoul2Info_v &ghoul2, int * const modelList, int * const modelCount)
{
	int		startPoint, endPoint;
	int		boltTo, j;

	*modelCount = 0;

	// first walk all the possible ghoul2 models, and stuff the out array with those with no parents
	for (size_t i = 0; i < ghoul2.size(); i++)
	{
		// have a ghoul model here?
		if (ghoul2[i].mModelindex == -1)
		{
			continue;
		}
		// are we attached to anything?
		if (ghoul2[i].mModelBoltLink == -1)
		{
			// no, insert us first
			modelList[(*modelCount)++] = i;
		}
	}

	startPoint = 0;
	endPoint = *modelCount;

	// now, using that list of parentless models, walk the descendant tree for each of them, inserting the descendents in the list
	while (startPoint != endPoint)
	{
		for (size_t i = 0; i < ghoul2.size(); i++)
		{
			// have a ghoul model here?
			if (ghoul2[i].mModelindex == -1)
			{
				continue;
			}

			// what does this model think it's attached to?
			if (ghoul2[i].mModelBoltLink != -1)
			{
				boltTo = (ghoul2[i].mModelBoltLink >> MODEL_SHIFT) & MODEL_AND;
				// is it any of the models we just added to the list?
				for (j=startPoint; j<endPoint; j++)
				{
					// is this my parent model?
					if (boltTo == modelList[j])
					{
						// yes, insert into list and exit now
						modelList[(*modelCount)++] = i;
						break;
					}
				}
			}
		}
		// update start and end points
		startPoint = endPoint;
		endPoint = *modelCount;
	}
}

const static mdxaBone_t		identityMatrix = {
{
	{ 0.0f, -1.0f, 0.0f, 0.0f },
	{ 1.0f, 0.0f, 0.0f, 0.0f },
	{ 0.0f, 0.0f, 1.0f, 0.0f }
}};

/*
==============
G2_TransformModelBones

The skeleton of a model at time: G2_TransformGhoulBones, then, where the
cvars exist (a client, a listen server), the bone smoothing with the
skeleton of the last build and the unsquash. G2_ConstructGhoulSkeleton and
R_AddGhoulSurfaces had each their own copy of this.
==============
*/
static void G2_TransformModelBones( CGhoul2Info &ghoul2, mdxaHeader_t *aHeader, int *boneUsedList, mdxaBone_t &rootMatrix, int time, int numBones )
{
	// the skeleton of the last build, for the smoothing: a buffer kept from
	// one build to the next instead of a new vector each time
	static mdxaBone_v oldBones;
	const bool smooth = r_Ghoul2AnimSmooth&&r_Ghoul2AnimSmooth->value>0.005f&&r_Ghoul2AnimSmooth->value<0.995f;

	if (smooth)
	{
		oldBones.assign(ghoul2.mTempBoneList.begin(), ghoul2.mTempBoneList.end());
	}
	// pre-transform all the bones of this model
	G2_TransformGhoulBones( aHeader, boneUsedList, ghoul2.mBlist, ghoul2.mTempBoneList, ghoul2.mBltlist, rootMatrix, ghoul2, time, numBones);

	if (smooth && oldBones.size())
	{
		// the cvar and the time do not change in the loop
		const float smoothing = r_Ghoul2AnimSmooth->value;
		const int refdefTime = tr.refdef.time;
		int b;
		for (b=0;b<numBones;b++)
		{
			if (refdefTime-ghoul2.mTempBoneList[b].first<200&&refdefTime-ghoul2.mTempBoneList[b].first>-200)
			{
				int k;
				const float *oldM=&oldBones[b].second.matrix[0][0];
				float *newM=&ghoul2.mTempBoneList[b].second.matrix[0][0];
				for (k=0;k<12;k++,oldM++,newM++)
				{
					*newM=smoothing*(*oldM-*newM)+*newM;
				}
			}
			ghoul2.mTempBoneList[b].first=refdefTime;
		}
	}

	if (r_Ghoul2UnSqashAfterSmooth&&r_Ghoul2UnSqashAfterSmooth->value>0.5f)
	{
		mdxaSkelOffsets_t *offsets = (mdxaSkelOffsets_t *)((byte *)aHeader + sizeof(mdxaHeader_t));
		// the base pose lengths kept with the frames of this animation (FE-3)
		const g2FrameCache_t &frames = ghoul2.mCache.frames;
		const float *baseLength = (numBones > 0 && frames.generation == g2CacheGeneration && frames.header == aHeader
			&& frames.baseLength.size() >= (size_t)numBones) ? &frames.baseLength[0] : NULL;
		int b;
		for (b=0;b<numBones;b++)
		{
			// never true: every bone is unsquashed, those no surface uses
			// too, whose stale matrix the bolts on them follow. Kept as it
			// is: the FE-16 test ClientStaleBones checks it.
			if (!boneUsedList)
			{
				continue;
			}
			mdxaSkel_t		*skel= (mdxaSkel_t *)((byte *)aHeader + sizeof(mdxaHeader_t) + offsets->offsets[b]);
			mdxaBone_t tempMatrix;
			Multiply_3x4Matrix(&tempMatrix,&ghoul2.mTempBoneList[b].second, &skel->BasePoseMat);
			float maxl;
			maxl=baseLength ? baseLength[b] : VectorLength(&skel->BasePoseMat.matrix[0][0]);
			VectorNormalize(&tempMatrix.matrix[0][0]);
			VectorNormalize(&tempMatrix.matrix[1][0]);
			VectorNormalize(&tempMatrix.matrix[2][0]);

			VectorScale(&tempMatrix.matrix[0][0],maxl,&tempMatrix.matrix[0][0]);
			VectorScale(&tempMatrix.matrix[1][0],maxl,&tempMatrix.matrix[1][0]);
			VectorScale(&tempMatrix.matrix[2][0],maxl,&tempMatrix.matrix[2][0]);
			Multiply_3x4Matrix(&ghoul2.mTempBoneList[b].second,&tempMatrix,&skel->BasePoseMatInv);
		}

	}
}

/*
==============
R_AddGHOULSurfaces
==============
*/

void R_AddGhoulSurfaces( trRefEntity_t *ent ) {
#ifndef DEDICATED
	mdxaHeader_t	*aHeader;
	shader_t		*cust_shader = 0;
	int				fogNum = 0;
	qboolean		personalModel;
	int				cull;
	int				i, whichLod, j;
	skin_t			*skin;
	model_t			*currentModel;
	model_t			*animModel;
	int				modelCount;
	int				*modelList;
	int				modelListStack[G2_MODEL_LIST_STACK];
	mdxaBone_t		rootMatrix;
	bool			setNewOrigin = false;
	CGhoul2Info_v	*ghoul2Ptr = G2API_GetGhoul2Model( ent->e.ghoul2 );

	if ( !ghoul2Ptr )
	{
		assert(0);
		return;
	}

	CGhoul2Info_v	&ghoul2 = *ghoul2Ptr;

	// if we don't want server ghoul2 models and this is one, then return
	if ((r_noServerGhoul2->integer && !(ghoul2[0].mCreationID & WF_CLIENTONLY)) )
	{
		return;
	}

	// cull the entire model if merged bounding box of both frames
	// is outside the view frustum.
	cull = R_GCullModel (ent );
	if ( cull == CULL_OUT )
	{
		return;
	}

	// some effects leave the radius of their models at 0
	if ( tr.refdef.lightPass && !R_LightPassModel( ent, MAX( ent->e.radius, 64.0f ) * R_GLargestScale( ent ) ) )
	{
		return;
	}

	// are any of these models setting a new origin?
	for (size_t i = 0; i < ghoul2.size(); i++)
	{
		if (ghoul2[i].mModelindex != -1)
		{
			if ((ghoul2[i].mFlags & GHOUL2_NEWORIGIN) &&
				(unsigned)ghoul2[i].mNewOrigin < ghoul2[i].mBltlist.size())
			{
				// yes. ooooookkkkkk - now we have to do a GetBoltMatrix for that bone on that model, so we can get it's data into the root matrix for this pass
				// this will call this same function recursively, so we set checkForNewOrigin to false on the GetBoltMatrixCall so we don't do this loop
				G2_ConstructGhoulSkeleton(ghoul2, tr.refdef.time -100, 0,false, ent->e.angles, ent->e.origin, ent->e.modelScale, true);

				// scale the bolt position by the scale factor for this model since at this point its still in model space
				if (ent->e.modelScale[0])
				{
					ghoul2[i].mBltlist[ghoul2[i].mNewOrigin].position.matrix[0][3] *= ent->e.modelScale[0];
				}
				if (ent->e.modelScale[1])
				{
					ghoul2[i].mBltlist[ghoul2[i].mNewOrigin].position.matrix[1][3] *= ent->e.modelScale[1];
				}
				if (ent->e.modelScale[2])
				{
					ghoul2[i].mBltlist[ghoul2[i].mNewOrigin].position.matrix[2][3] *= ent->e.modelScale[2];
				}

				VectorNormalize((float*)&ghoul2[i].mBltlist[ghoul2[i].mNewOrigin].position.matrix[0]);
				VectorNormalize((float*)&ghoul2[i].mBltlist[ghoul2[i].mNewOrigin].position.matrix[1]);
				VectorNormalize((float*)&ghoul2[i].mBltlist[ghoul2[i].mNewOrigin].position.matrix[2]);
				mdxaBone_t		tempMatrix;
				tempMatrix.matrix[0][0]=1.0f;
				tempMatrix.matrix[0][1]=0.0f;
				tempMatrix.matrix[0][2]=0.0f;
				tempMatrix.matrix[0][3]=-ghoul2[i].mBltlist[ghoul2[i].mNewOrigin].position.matrix[0][3];
				tempMatrix.matrix[1][0]=0.0f;
				tempMatrix.matrix[1][1]=1.0f;
				tempMatrix.matrix[1][2]=0.0f;
				tempMatrix.matrix[1][3]=-ghoul2[i].mBltlist[ghoul2[i].mNewOrigin].position.matrix[1][3];
				tempMatrix.matrix[2][0]=0.0f;
				tempMatrix.matrix[2][1]=0.0f;
				tempMatrix.matrix[2][2]=1.0f;
				tempMatrix.matrix[2][3]=-ghoul2[i].mBltlist[ghoul2[i].mNewOrigin].position.matrix[2][3];
				//Inverse_Matrix(&ghoul2[i].mBltlist[ghoul2[i].mNewOrigin].position, &tempMatrix);
				Multiply_3x4Matrix(&rootMatrix, &tempMatrix, &identityMatrix);

				setNewOrigin = true;
			}
		}
	}

	// don't add third_person objects if not in a portal
	personalModel = (qboolean)R_IS_PERSONAL_MODEL( ent->e.renderfx );

	modelList = G2_ModelListAlloc(ghoul2, modelListStack);
#ifndef DEDICATED
	// set up lighting now that we know we aren't culled
	if ( !personalModel || r_shadows->integer > 1 )
	{
		// FIXME!! Is there something here we should be looking at?
		R_SetupEntityLighting( &tr.refdef, ent );
	}

	// see if we are in a fog volume
	fogNum = R_GComputeFogNum( ent );
#endif // !DEDICATED

	// order sort the ghoul 2 models so bolt ons get bolted to the right model
	G2_Sort_Models(ghoul2, modelList, &modelCount);

	// construct a world matrix for this entity
	G2_GenerateWorldMatrix(ent->e.angles, ent->e.origin);

	// walk each possible model for this entity and try rendering it out
	for (j=0; j<modelCount; j++)
	{
		// get the sorted model to play with
		i = modelList[j];

		// do we really really want to deal with this model?
		if (!(ghoul2[i].mFlags & GHOUL2_NOMODEL))
		{
			currentModel = R_GetModelByHandle(ghoul2[i].mModel);
			animModel =  R_GetModelByHandle(currentModel->mdxm->animIndex);
			aHeader = animModel->mdxa;
 #ifndef DEDICATED
			//
			// figure out whether we should be using a custom shader for this model
			//
			skin = NULL;
			if (ent->e.customShader)
			{
				cust_shader = R_GetShaderByHandle(ent->e.customShader );
			}
			else
			{
				cust_shader = NULL;
				// figure out the custom skin thing
				if (ghoul2[i].mCustomSkin)
				{
					skin = R_GetSkinByHandle(ghoul2[i].mCustomSkin );
				}
				else if (ent->e.customSkin)
				{
					skin = R_GetSkinByHandle(ent->e.customSkin );
				}
				else if ( ghoul2[i].mSkin > 0 && ghoul2[i].mSkin < tr.numSkins )
				{
					skin = R_GetSkinByHandle( ghoul2[i].mSkin );
				}
			}
#endif //!DEDICATED

			if (ghoul2[i].mSkelFrameNum != tr.refdef.time)
			{
				int	*boneUsedList;

				ghoul2[i].mSkelFrameNum = tr.refdef.time;

				// the bones used by the surfaces of this model, from its cache (FE-3)
				boneUsedList = &G2_SurfaceCache(ghoul2[i], currentModel).usedBones[0];

				if (ghoul2[i].mTempBoneList.size() != (size_t)animModel->mdxa->numBones+1)
				{
					ghoul2[i].mTempBoneList.resize(animModel->mdxa->numBones+1);
					int k;
					for (k=0;k<animModel->mdxa->numBones;k++)
					{
						ghoul2[i].mTempBoneList[k].first=-10000; //reset it to an invalid time
					}
				}

				// if this is the root model, and we have a new root matrix because the model has a new origin, use that
				if (!setNewOrigin || j)
				{
					// decide what to do about the root matrix
					if (ghoul2[i].mModelBoltLink == -1)
					{
						// we aren't bolted to anything
						rootMatrix = identityMatrix;
					}
					// yes we are bolted to another model, better use the bolt as the root matrix then, so our model is offset correctly for the bone bolt
					else
					{
						unsigned boltMod = (ghoul2[i].mModelBoltLink >> MODEL_SHIFT) & MODEL_AND;
						unsigned boltNum = (ghoul2[i].mModelBoltLink >> BOLT_SHIFT) & BOLT_AND;

						if (boltMod >= ghoul2.size() || boltNum >= ghoul2[boltMod].mBltlist.size())
							rootMatrix = identityMatrix;
						else
							rootMatrix = ghoul2[boltMod].mBltlist[boltNum].position;
					}
				}

				// pre-transform all the bones of this model, smooth and unsquash them
				G2_TransformModelBones(ghoul2[i], aHeader, boneUsedList, rootMatrix, tr.refdef.time, animModel->mdxa->numBones);
			}
			//
			// compute LOD
   			//
			whichLod = G2_ComputeLOD( ent, currentModel, ghoul2[i].mLodBias );

			// do we really want to render this?
			//-----------------------------------------------------------------------------
			// TEMP TEMP! Adding this in for the cheesy hacked first person mode, basically isn't supposed to render the player when in "first person"...but still renders the saber model
			//-----------------------------------------------------------------------------
			// TEMP TEMP! Adding this in for the cheesy hacked first person mode, basically isn't supposed to render the player when in "first person"...but still renders the saber model
			//-----------------------------------------------------------------------------
			// TEMP TEMP! Adding this in for the cheesy hacked first person mode, basically isn't supposed to render the player when in "first person"...but still renders the saber model
			//-----------------------------------------------------------------------------
			// TEMP TEMP! Adding this in for the cheesy hacked first person mode, basically isn't supposed to render the player when in "first person"...but still renders the saber model
			//-----------------------------------------------------------------------------
			if ( ghoul2[i].mFlags & GHOUL2_NORENDER)// /*temp ->*/|| ( ghoul2[i].mModelBoltLink == -1 && ent->e.renderfx & RF_ALPHA_FADE ))
			{
				// if we didn't render it, then we should still go sort out all the bolt surfaces in the model
				G2_ProcessBoltSurfaces(ghoul2[i], currentModel);
			}
			else
			{ // start the walk of the surface hierarchy
				CRenderSurface RS(ghoul2[i].mSurfaceRoot, ghoul2[i].mSlist, cust_shader, fogNum, personalModel, ghoul2[i].mTempBoneList, ent->e.renderfx, skin, currentModel, whichLod, ghoul2[i].mBltlist);
				RS.skinSurfaces = skin ? G2_SkinSurfaces(ghoul2[i], skin, currentModel) : NULL;
				RenderSurfaces(RS);
			}

			// go through all the generated surfaces and create their bolt info if we need it.
			G2_ProcessGeneratedSurfaceBolts(ghoul2[i], ghoul2[i].mTempBoneList, currentModel);

		}
	}
	G2_ModelListFree(modelList, modelListStack);
#endif
}

/*
==============
G2_ConstructGhoulSkeleton - builds a complete skeleton for all ghoul models in a CGhoul2Info_v class	- using LOD 0
==============
*/
void G2_ConstructGhoulSkeleton( CGhoul2Info_v &ghoul2, const int frameNum, const qhandle_t *modelPointerList, bool checkForNewOrigin, const vec3_t angles, const vec3_t position, const vec3_t scale, bool modelSet) {
	mdxaHeader_t	*aHeader;
	int				i, j;
	int				*boneUsedList;
	model_t			*currentModel;
	model_t			*animModel;
	int				modelCount;
	int				*modelList;
	int				modelListStack[G2_MODEL_LIST_STACK];
	bool			setNewOrigin = false;
	mdxaBone_t		rootMatrix;

	// if we don't want server ghoul2 models and this is one, then return
	if ((r_noServerGhoul2->integer && !(ghoul2[0].mCreationID & WF_CLIENTONLY)) )
	{
		return;
	}

	// should we be looking to see if any of these models are setting a new origin?
	if (checkForNewOrigin)
	{
		// are any of these models setting a new origin?
		for (size_t i = 0; i < ghoul2.size(); i++)
		{
			if (ghoul2[i].mModelindex != -1)
			{
				if ((ghoul2[i].mFlags & GHOUL2_NEWORIGIN) &&
					(unsigned)ghoul2[i].mNewOrigin < ghoul2[i].mBltlist.size())
				{
					// yes. ooooookkkkkk - now we have to do a GetBoltMatrix for that bone on that model, so we can get it's data into the root matrix for this pass
					// this will call this same function recursively, so we set checkForNewOrigin to false on the GetBoltMatrixCall so we don't do this loop
					G2_ConstructGhoulSkeleton(ghoul2, frameNum-100, modelPointerList,false, angles, position, scale, false);
					// scale the bolt position by the scale factor for this model since at this point its still in model space
					if (scale[0])
					{
						ghoul2[i].mBltlist[ghoul2[i].mNewOrigin].position.matrix[0][3] *= scale[0];
					}
					if (scale[1])
					{
						ghoul2[i].mBltlist[ghoul2[i].mNewOrigin].position.matrix[1][3] *= scale[1];
					}
					if (scale[2])
					{
						ghoul2[i].mBltlist[ghoul2[i].mNewOrigin].position.matrix[2][3] *= scale[2];
					}

					VectorNormalize((float*)&ghoul2[i].mBltlist[ghoul2[i].mNewOrigin].position.matrix[0]);
					VectorNormalize((float*)&ghoul2[i].mBltlist[ghoul2[i].mNewOrigin].position.matrix[1]);
					VectorNormalize((float*)&ghoul2[i].mBltlist[ghoul2[i].mNewOrigin].position.matrix[2]);
					mdxaBone_t		tempMatrix;
					Inverse_Matrix(&ghoul2[i].mBltlist[ghoul2[i].mNewOrigin].position, &tempMatrix);
					Multiply_3x4Matrix(&rootMatrix, &tempMatrix, &identityMatrix);
					setNewOrigin = true;
				}
			}
		}
	}

	modelList = G2_ModelListAlloc(ghoul2, modelListStack);
	// order sort the ghoul 2 models so bolt ons get bolted to the right model
	G2_Sort_Models(ghoul2, modelList, &modelCount);

	// walk each possible model for this entity and try rendering it out
	for (j=0; j<modelCount; j++)
	{
		// get the sorted model to play with
		i = modelList[j];

		// do we really really want to deal with this model?
		if (!(ghoul2[i].mFlags & GHOUL2_NOMODEL))
		{
			if (modelSet)
			{
				currentModel = R_GetModelByHandle(ghoul2[i].mModel);
			}
			else
			if (!ghoul2[i].mFileName[0])
			{
				int iModelIndex = ghoul2[i].mModelindex;
				currentModel = R_GetModelByHandle(modelPointerList[iModelIndex]);
			}
			else
			{
				// RE_RegisterModel( mFileName ), looked up once (FE-3)
				currentModel = R_GetModelByHandle(G2_RegisteredModel(ghoul2[i]));
			}
			animModel =  R_GetModelByHandle(currentModel->mdxm->animIndex);
			aHeader = animModel->mdxa;

			ghoul2[i].mSkelFrameNum = frameNum;

			// the bones used by the surfaces of this model, from its cache (FE-3)
			boneUsedList = &G2_SurfaceCache(ghoul2[i], currentModel).usedBones[0];

			if (ghoul2[i].mTempBoneList.size() != (size_t)animModel->mdxa->numBones+1)
			{
				ghoul2[i].mTempBoneList.resize(animModel->mdxa->numBones+1);
				int k;
				for (k=0;k<animModel->mdxa->numBones;k++)
				{
					ghoul2[i].mTempBoneList[k].first=-10000; //reset it to an invalid time
				}
			}

			// decide what to do about the root matrix

			// if this is the root model, and we have a new root matrix because the model has a new origin, use that
			if (!setNewOrigin || j)
			{
				if (ghoul2[i].mModelBoltLink == -1)
				{
					// we aren't bolted to anything
					rootMatrix = identityMatrix;
				}
				// yes we are bolted to another model, better use the bolt as the root matrix then, so our model is offset correctly for the bone bolt
				else
				{
					unsigned	boltMod = (ghoul2[i].mModelBoltLink >> MODEL_SHIFT) & MODEL_AND;
					unsigned	boltNum = (ghoul2[i].mModelBoltLink >> BOLT_SHIFT) & BOLT_AND;

					if (boltMod >= ghoul2.size() || boltNum >= ghoul2[boltMod].mBltlist.size())
						rootMatrix = identityMatrix;
					else
						rootMatrix = ghoul2[boltMod].mBltlist[boltNum].position;
				}
			}

			// pre-transform all the bones of this model, smooth and unsquash them
			G2_TransformModelBones(ghoul2[i], aHeader, boneUsedList, rootMatrix, frameNum, animModel->mdxa->numBones);

			// call function that will go through the main model and generate all the bolts required
			G2_ProcessBoltSurfaces(ghoul2[i], currentModel);

			// go through all the generated surfaces and create their bolt info if we need it.
			G2_ProcessGeneratedSurfaceBolts(ghoul2[i], ghoul2[i].mTempBoneList, currentModel);

		}
	}
	G2_ModelListFree(modelList, modelListStack);
	return;
}

#ifndef DEDICATED
/*
==============
G2_SkinVertexes

Deform the vertexes of a mesh surface by the lerped bones of bonePtr, one
vec4_t per vertex in xyz and normal. No renderer state: the FE-16
reference tests and benchmarks call it on their own buffers.

This is the portable loop: it sums the weighted, transformed vertex per
bone and leaves xyz[3] and normal[3] untouched.
==============
*/
void G2_SkinVertexes( const mdxmSurface_t *surface, const mdxaBone_v &bonePtr, vec4_t *xyz, vec4_t *normal ) {
	int				 j, k;

	const int *piBoneRefs = (const int *) ((const byte *)surface + surface->ofsBoneReferences);
	const int numVerts = surface->numVerts;
	const mdxmVertex_t 	*v = (const mdxmVertex_t *) ((const byte *)surface + surface->ofsVerts);

	for ( j = 0; j < numVerts; j++, v++ )
	{
		const int iNumWeights = G2_GetVertWeights( v );
//		const mdxmWeight_t	*w = v->weights;
		VectorClear( xyz[j]);
		VectorClear( normal[j]);

		float fTotalWeight = 0.0f;
		for ( k = 0 ; k < iNumWeights ; k++ )
		{
			int		iBoneIndex	= G2_GetVertBoneIndex( v, k );
			float	fBoneWeight	= G2_GetVertBoneWeight( v, k, fTotalWeight, iNumWeights );

			const mdxaBone_t &bone = bonePtr[piBoneRefs[iBoneIndex]].second;

			xyz[j][0] += fBoneWeight * ( DotProduct( bone.matrix[0], v->vertCoords ) + bone.matrix[0][3] );
			xyz[j][1] += fBoneWeight * ( DotProduct( bone.matrix[1], v->vertCoords ) + bone.matrix[1][3] );
			xyz[j][2] += fBoneWeight * ( DotProduct( bone.matrix[2], v->vertCoords ) + bone.matrix[2][3] );

			normal[j][0] += fBoneWeight * DotProduct( bone.matrix[0], v->normal );
			normal[j][1] += fBoneWeight * DotProduct( bone.matrix[1], v->normal );
			normal[j][2] += fBoneWeight * DotProduct( bone.matrix[2], v->normal );
		}
	}
}

#if id386 || idx64
/*
==============
G2_SkinVertexesSSE2

Same job as G2_SkinVertexes, the version RB_SurfaceGhoul uses on x86: it
sums the weighted bone matrices first, then transforms the vertex, and
stores 16-byte aligned vec4_t with w = 0. The sums are associated
differently, so the results differ from the portable loop in the last bits.
==============
*/
void G2_SkinVertexesSSE2( const mdxmSurface_t *surface, const mdxaBone_v &bonePtr, vec4_t *xyz, vec4_t *normal ) {
	int				 j, k;

	const int *piBoneRefs = (const int *) ((const byte *)surface + surface->ofsBoneReferences);
	const int numVerts = surface->numVerts;
	const mdxmVertex_t 	*v = (const mdxmVertex_t *) ((const byte *)surface + surface->ofsVerts);

	// SSE2 version
    __m128 bones[32][4];

	// precache referenced bones
	assert( surface->numBoneReferences <= 32 );
    for ( j = 0; j < surface->numBoneReferences; j++ )
    {
		const mdxaBone_t &bone = bonePtr[piBoneRefs[j]].second;

		bones[j][0] = _mm_loadu_ps( bone.matrix[0] );
		bones[j][1] = _mm_loadu_ps( bone.matrix[1] );
		bones[j][2] = _mm_loadu_ps( bone.matrix[2] );
		bones[j][3] = _mm_setzero_ps();

		// use transposed bone matrix for faster calculations
		_MM_TRANSPOSE4_PS( bones[j][0], bones[j][1], bones[j][2], bones[j][3] );
    }

	for ( j = 0; j < numVerts; j++, v++ )
	{
		const int iNumWeights = G2_GetVertWeights( v );

		__m128 matrix[4] = {
			_mm_setzero_ps(),
			_mm_setzero_ps(),
			_mm_setzero_ps(),
			_mm_setzero_ps()
		};

		// calculate weighted bone matrix
		float fTotalWeight = 0.0f;
		for ( k = 0 ; k < iNumWeights ; k++ )
		{
			int		iBoneIndex	= G2_GetVertBoneIndex( v, k );
			float	fBoneWeight	= G2_GetVertBoneWeight( v, k, fTotalWeight, iNumWeights );
			__m128	weight = _mm_set_ps1( fBoneWeight );

			matrix[0] = _mm_add_ps( matrix[0], _mm_mul_ps( weight, bones[iBoneIndex][0] ) );
			matrix[1] = _mm_add_ps( matrix[1], _mm_mul_ps( weight, bones[iBoneIndex][1] ) );
			matrix[2] = _mm_add_ps( matrix[2], _mm_mul_ps( weight, bones[iBoneIndex][2] ) );
			matrix[3] = _mm_add_ps( matrix[3], _mm_mul_ps( weight, bones[iBoneIndex][3] ) );
		}

		{
			__m128 xyzw[4] = {
				_mm_mul_ps( matrix[0], _mm_set_ps1( v->vertCoords[0] ) ),
				_mm_mul_ps( matrix[1], _mm_set_ps1( v->vertCoords[1] ) ),
				_mm_mul_ps( matrix[2], _mm_set_ps1( v->vertCoords[2] ) ),
				matrix[3] // matrix[3] * 1 - translation
			};

			__m128 result = _mm_add_ps( _mm_add_ps( xyzw[0], xyzw[1] ), _mm_add_ps( xyzw[2], xyzw[3] ) );
			_mm_store_ps( xyz[j], result ); // [3] = 0
		}

		{
			__m128 norm[3] = {
				_mm_mul_ps( matrix[0], _mm_set_ps1( v->normal[0] ) ),
				_mm_mul_ps( matrix[1], _mm_set_ps1( v->normal[1] ) ),
				_mm_mul_ps( matrix[2], _mm_set_ps1( v->normal[2] ) ),
				// no translation
			};

			__m128 result = _mm_add_ps( _mm_add_ps( norm[0], norm[1] ), norm[2] );
			_mm_store_ps( normal[j], result );
		}
	}
}
#endif // id386 || idx64

/*
==============
RB_SurfaceGhoul
==============
*/
void RB_SurfaceGhoul( CRenderableSurface *surf ) {
	int				 j;

	// grab the pointer to the surface info within the loaded mesh file
	mdxmSurface_t	*surface = (mdxmSurface_t *)surf->surfaceData;

	// point us at the bone structure that should have been pre-computed
	mdxaBone_v &bonePtr = *((mdxaBone_v *)surf->boneList);

	// surf lives in the frame's arena (R_AddGhoulDrawSurf): a surface
	// can be drawn several times in a frame (glow pass, mirrors)

	//
	// deform the vertexes by the lerped bones
	//

	// first up, sanity check our numbers
	RB_CHECKOVERFLOW( surface->numVerts, surface->numTriangles * 3 );
	tess.dlightBits |= backEnd.currentEntity->dlightBits;

	// now copy the right number of verts to the temporary area for verts for this shader
	const int baseVertex = tess.numVertexes;
	const int *triangles = (int *) ((byte *)surface + surface->ofsTriangles);
	const int baseIndex = tess.numIndexes;
#if 0
	const int indexes = surface->numTriangles * 3;
	for (j = 0 ; j < indexes ; j++) {
		tess.indexes[baseIndex + j] = baseVertex + triangles[j];
	}
	tess.numIndexes += indexes;
#else
	const int indexes = surface->numTriangles; //*3;	//unrolled 3 times, don't multiply
	unsigned int * tessIndexes = &tess.indexes[baseIndex];
	for (j = 0 ; j < indexes ; j++) {
		*tessIndexes++ = baseVertex + *triangles++;
		*tessIndexes++ = baseVertex + *triangles++;
		*tessIndexes++ = baseVertex + *triangles++;
	}
	tess.numIndexes += indexes*3;
#endif


	// whip through and actually transform each vertex

	const int numVerts = surface->numVerts;
	const mdxmVertex_t 	*v = (mdxmVertex_t *) ((byte *)surface + surface->ofsVerts);
	const mdxmVertexTexCoord_t *pTexCoords = (const mdxmVertexTexCoord_t *) &v[numVerts];

#if id386 || idx64
	G2_SkinVertexesSSE2( surface, bonePtr, &tess.xyz[baseVertex], &tess.normal[baseVertex] );
#else // id386 || idx64
	G2_SkinVertexes( surface, bonePtr, &tess.xyz[baseVertex], &tess.normal[baseVertex] );
#endif // id386 || idx64

	// assumes mdxmVertexTexCoord_t consists only of vec2_t
	Com_Memcpy( tess.texCoords[0][tess.numVertexes], pTexCoords, numVerts * sizeof( vec2_t ) );

	tess.numVertexes += surface->numVerts;
}
#endif // !DEDICATED

/*
=================
R_LoadMDXM - load a Ghoul 2 Mesh file
=================
*/

int NewToOldRemapTable[53] = {
	0,  // JKA Bone 00 model_root           to JK2 Bone 00 model_root
	1,  // JKA Bone 01 pelvis               to JK2 Bone 01 pelvis
	2,  // JKA Bone 02 Motion               to JK2 Bone 02 Motion
	3,  // JKA Bone 03 lfemurYZ             to JK2 Bone 03 lfemurYZ
	4,  // JKA Bone 04 lfemurX              to JK2 Bone 04 lfemurX
	5,  // JKA Bone 05 ltibia               to JK2 Bone 05 ltibia
	6,  // JKA Bone 06 ltalus               to JK2 Bone 06 ltalus
	8,  // JKA Bone 07 rfemurYZ             to JK2 Bone 08 rfemurYZ
	9,  // JKA Bone 08 rfemurX              to JK2 Bone 09 rfemurX
	10, // JKA Bone 09 rtibia               to JK2 Bone 10 rtibia
	11, // JKA Bone 10 rtalus               to JK2 Bone 11 rtalus
	13, // JKA Bone 11 lower_lumbar         to JK2 Bone 13 lower_lumbar
	14, // JKA Bone 12 upper_lumbar         to JK2 Bone 14 upper_lumbar
	15, // JKA Bone 13 thoracic             to JK2 Bone 15 thoracic
	16, // JKA Bone 14 cervical             to JK2 Bone 16 cervical
	17, // JKA Bone 15 cranium              to JK2 Bone 17 cranium
	18, // JKA Bone 16 ceyebrow             to JK2 Bone 18 ceyebrow
	19, // JKA Bone 17 jaw                  to JK2 Bone 19 jaw
	20, // JKA Bone 18 lblip2               to JK2 Bone 20 lblip2
	21, // JKA Bone 19 leye                 to JK2 Bone 21 leye
	22, // JKA Bone 20 rblip2               to JK2 Bone 22 rblip2
	23, // JKA Bone 21 ltlip2               to JK2 Bone 23 ltlip2
	24, // JKA Bone 22 rtlip2               to JK2 Bone 24 rtlip2
	25, // JKA Bone 23 reye                 to JK2 Bone 25 reye
	26, // JKA Bone 24 rclavical            to JK2 Bone 26 rclavical
	27, // JKA Bone 25 rhumerus             to JK2 Bone 27 rhumerus
	28, // JKA Bone 26 rhumerusX            to JK2 Bone 28 rhumerusX
	29, // JKA Bone 27 rradius              to JK2 Bone 29 rradius
	30, // JKA Bone 28 rradiusX             to JK2 Bone 30 rradiusX
	31, // JKA Bone 29 rhand                to JK2 Bone 31 rhand
	36, // JKA Bone 30 r_d1_j1              to JK2 Bone 36 r_d1_j1
	37, // JKA Bone 31 r_d1_j2              to JK2 Bone 37 r_d1_j2
	39, // JKA Bone 32 r_d2_j1              to JK2 Bone 39 r_d2_j1
	40, // JKA Bone 33 r_d2_j2              to JK2 Bone 40 r_d2_j2
	45, // JKA Bone 34 r_d4_j1              to JK2 Bone 45 r_d4_j1
	46, // JKA Bone 35 r_d4_j2              to JK2 Bone 46 r_d4_j2
	48, // JKA Bone 36 rhang_tag_bone       to JK2 Bone 48 rhang_tag_bone
	49, // JKA Bone 37 lclavical            to JK2 Bone 49 lclavical
	50, // JKA Bone 38 lhumerus             to JK2 Bone 50 lhumerus
	51, // JKA Bone 39 lhumerusX            to JK2 Bone 51 lhumerusX
	52, // JKA Bone 40 lradius              to JK2 Bone 52 lradius
	53, // JKA Bone 41 lradiusX             to JK2 Bone 53 lradiusX
	54, // JKA Bone 42 lhand                to JK2 Bone 54 lhand
	59, // JKA Bone 43 l_d4_j1              to JK2 Bone 59 l_d4_j1
	60, // JKA Bone 44 l_d4_j2              to JK2 Bone 60 l_d4_j2
	65, // JKA Bone 45 l_d2_j1              to JK2 Bone 65 l_d2_j1
	66, // JKA Bone 46 l_d2_j2              to JK2 Bone 66 l_d2_j2
	68, // JKA Bone 47 l_d1_j1              to JK2 Bone 68 l_d1_j1
	69, // JKA Bone 48 l_d1_j2              to JK2 Bone 69 l_d1_j2
	3,  // JKA Bone 49 ltail                to JK2 Bone 03 lfemurYZ
	8,  // JKA Bone 50 rtail                to JK2 Bone 08 rfemurYZ
	54, // JKA Bone 51 lhang_tag_bone       to JK2 Bone 54 lhand
	71  // JKA Bone 52 face                 to JK2 Bone 71 face
};

qboolean R_LoadMDXM( model_t *mod, void *buffer, const char *mod_name, qboolean bAlreadyCached ) {
	int					i,l, j;
	mdxmHeader_t		*pinmodel, *mdxm;
	mdxmLOD_t			*lod;
	mdxmSurface_t		*surf;
	int					version;
	int					size;
	mdxmSurfHierarchy_t	*surfInfo;

	pinmodel= (mdxmHeader_t *)buffer;
	//
	// read some fields from the binary, but only LittleLong() them when we know this wasn't an already-cached model...
	//
	version = (pinmodel->version);
	size	= (pinmodel->ofsEnd);

	if (!bAlreadyCached)
	{
		version = LittleLong(version);
		size	= LittleLong(size);
	}

	if (version != MDXM_VERSION) {
		ri.Printf( PRINT_WARNING, "R_LoadMDXM: %s has wrong version (%i should be %i)\n",
				 mod_name, version, MDXM_VERSION);
		return qfalse;
	}

	mod->type	   = MOD_MDXM;
	mod->dataSize += size;

	qboolean bAlreadyFound = qfalse;
	mdxm = mod->mdxm = (mdxmHeader_t*) //ri.Hunk_Alloc( size );
										RE_RegisterModels_Malloc(size, mod_name, &bAlreadyFound, TAG_MODEL_GLM);

	assert(bAlreadyCached == bAlreadyFound);	// I should probably eliminate 'bAlreadyFound', but wtf?

	if (!bAlreadyFound)
	{
		memcpy( mdxm, buffer, size );

		LL(mdxm->ident);
		LL(mdxm->version);
		LL(mdxm->numLODs);
		LL(mdxm->ofsLODs);
		LL(mdxm->numSurfaces);
		LL(mdxm->ofsSurfHierarchy);
		LL(mdxm->ofsEnd);
	}

	// first up, go load in the animation file we need that has the skeletal animation info for this model
	mdxm->animIndex = RE_RegisterModel(va ("%s.gla",mdxm->animName));
	if (!mdxm->animIndex)
	{
		ri.Printf( PRINT_WARNING, "R_LoadMDXM: missing animation file %s for mesh %s\n", mdxm->animName, mdxm->name);
		return qfalse;
	}

	mod->numLods = mdxm->numLODs -1 ;	//copy this up to the model for ease of use - it wil get inced after this.

	if (bAlreadyFound)
	{
		return qtrue;	// All done. Stop, go no further, do not LittleLong(), do not pass Go...
	}

	bool isANewModelFile = false;
	if (r_convertModelBones->integer && mdxm->numBones == 53 && strstr(mdxm->animName, "_humanoid"))
	{
		isANewModelFile = true;
	}

	surfInfo = (mdxmSurfHierarchy_t *)( (byte *)mdxm + mdxm->ofsSurfHierarchy);
	for ( i = 0 ; i < mdxm->numSurfaces ; i++)
	{
		LL(surfInfo->numChildren);
		LL(surfInfo->parentIndex);

		if ( isANewModelFile )
		{
			Q_strlwr(surfInfo->name);	//just in case
			if ( !strcmp( &surfInfo->name[strlen(surfInfo->name)-4],"_off") )
			{
				surfInfo->name[strlen(surfInfo->name)-4]=0;	//remove "_off" from name
			}
		}

		// do all the children indexs
		for (j=0; j<surfInfo->numChildren; j++)
		{
			LL(surfInfo->childIndexes[j]);
		}
#ifdef DEDICATED
		surfInfo->shaderIndex = 0;
#else
		shader_t	*sh;
		// get the shader name
		sh = R_FindShader( surfInfo->shader, lightmapsNone, stylesDefault, qtrue );
		// insert it in the surface list
		if ( sh->defaultShader )
		{
			surfInfo->shaderIndex = 0;
		}
		else
		{
			surfInfo->shaderIndex = sh->index;
		}
#endif
		RE_RegisterModels_StoreShaderRequest(mod_name, &surfInfo->shader[0], &surfInfo->shaderIndex);

		// find the next surface
		surfInfo = (mdxmSurfHierarchy_t *)( (byte *)surfInfo + (size_t)( &((mdxmSurfHierarchy_t *)0)->childIndexes[ surfInfo->numChildren ] ));
	}

#ifdef DEBUG
	ri.Printf(PRINT_ALL, "For Ghoul2 mesh file %s\n", mod_name);
#endif
	// swap all the LOD's	(we need to do the middle part of this even for intel, because of shader reg and err-check)
	lod = (mdxmLOD_t *) ( (byte *)mdxm + mdxm->ofsLODs );
	for ( l = 0 ; l < mdxm->numLODs ; l++)
	{
		int	triCount = 0;

		LL(lod->ofsEnd);
		// swap all the surfaces
		surf = (mdxmSurface_t *) ( (byte *)lod + sizeof (mdxmLOD_t) + (mdxm->numSurfaces * sizeof(mdxmLODSurfOffset_t)) );
		for ( i = 0 ; i < mdxm->numSurfaces ; i++)
		{
			LL(surf->numTriangles);
			LL(surf->ofsTriangles);
			LL(surf->numVerts);
			LL(surf->ofsVerts);
			LL(surf->ofsEnd);
			LL(surf->ofsHeader);
			LL(surf->numBoneReferences);
			LL(surf->ofsBoneReferences);
//			LL(surf->maxVertBoneWeights);

			triCount += surf->numTriangles;

			if ( surf->numVerts > SHADER_MAX_VERTEXES ) {
				ri.Error (ERR_DROP, "R_LoadMDXM: %s has more than %i verts on a surface (%i)",
					mod_name, SHADER_MAX_VERTEXES, surf->numVerts );
			}
			if ( surf->numTriangles*3 > SHADER_MAX_INDEXES ) {
				ri.Error (ERR_DROP, "R_LoadMDXM: %s has more than %i triangles on a surface (%i)",
					mod_name, SHADER_MAX_INDEXES / 3, surf->numTriangles );
			}

			// change to surface identifier
			surf->ident = SF_MDX;

			if (isANewModelFile)
			{
				int *boneRef = (int *) ( (byte *)surf + surf->ofsBoneReferences );
				for ( j = 0 ; j < surf->numBoneReferences ; j++ )
				{
					assert(boneRef[j] >= 0 && boneRef[j] < 53);
					if (boneRef[j] >= 0 && boneRef[j] < 53)
					{
						boneRef[j]=NewToOldRemapTable[boneRef[j]];
					}
					else
					{
						boneRef[j]=0;
					}
				}
			}

			// find the next surface
			surf = (mdxmSurface_t *)( (byte *)surf + surf->ofsEnd );
		}
#ifdef DEBUG
		ri.Printf(PRINT_ALL, "Lod %d has %d tris in %d surfaces with %d bones\n", l, triCount, mdxm->numSurfaces, mdxm->numBones);
#endif
		// find the next LOD
		lod = (mdxmLOD_t *)( (byte *)lod + lod->ofsEnd );
	}

	return qtrue;
}

/*
=================
R_LoadMDXA - load a Ghoul 2 animation file
=================
*/
qboolean R_LoadMDXA( model_t *mod, void *buffer, const char *mod_name, qboolean bAlreadyCached ) {

	mdxaHeader_t		*pinmodel, *mdxa;
	int					version;
	int					size;

 	pinmodel = (mdxaHeader_t *)buffer;
	//
	// read some fields from the binary, but only LittleLong() them when we know this wasn't an already-cached model...
	//
	version = (pinmodel->version);
	size	= (pinmodel->ofsEnd);

	if (!bAlreadyCached)
	{
		version = LittleLong(version);
		size	= LittleLong(size);
	}

	if (version != MDXA_VERSION) {
		ri.Printf( PRINT_WARNING, "R_LoadMDXA: %s has wrong version (%i should be %i)\n",
				 mod_name, version, MDXA_VERSION);
		return qfalse;
	}

	mod->type		= MOD_MDXA;
	mod->dataSize  += size;

	qboolean bAlreadyFound = qfalse;
	mdxa = mod->mdxa = (mdxaHeader_t*) //ri.Hunk_Alloc( size );
										RE_RegisterModels_Malloc(size, mod_name, &bAlreadyFound, TAG_MODEL_GLA);

	assert(bAlreadyCached == bAlreadyFound);	// I should probably eliminate 'bAlreadyFound', but wtf?

	if (!bAlreadyFound)
	{
		memcpy( mdxa, buffer, size );

		LL(mdxa->ident);
		LL(mdxa->version);
		LL(mdxa->numFrames);
		LL(mdxa->numBones);
		LL(mdxa->ofsFrames);
		LL(mdxa->ofsEnd);
	}

	if ( mdxa->numFrames < 1 ) {
		ri.Printf( PRINT_WARNING, "R_LoadMDXA: %s has no frames\n", mod_name );
		return qfalse;
	}

	if (bAlreadyFound)
	{
		return qtrue;	// All done, stop here, do not LittleLong() etc. Do not pass go...
	}

	return qtrue;
}







