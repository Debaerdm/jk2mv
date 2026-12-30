// test_ghoul2.cpp - FE-16: bit-exact reference tests of the Ghoul2 code
//
// What runs is the engine's own code (tr_ghoul2.cpp, ghoul2/*.cpp, matcomp.c,
// q_math.cpp), compiled with the engine's definitions, through the API the
// game and cgame modules call, on synthetic GLA/GLM models (ghoul2_synth.cpp)
// and, when the retail assets0.pk3 is found, on Kyle. Each scenario hashes
// what it produced (bone matrices and their smoothing time stamps, bolt
// matrices, the world-space bolt positions G2API_GetBoltMatrix returns, the
// draw surfaces of the frame, skinned positions and normals, collision records
// and vertexes) and compares the hash with a reference value recorded from the
// code before any optimization: one bit off fails.
//
// For the Ghoul2 optimizations (FE-3 caches, FE-4 SIMD, FE-5 skinning once
// per frame):
//  - every reference value must hold, on x86-64 and, for portable code, on
//    ARM64 too (it checks the scalar skinning values);
//  - ClientStaleBones guards the stale matrices of bones no surface uses any
//    more, which the client smoothing and unsquash keep changing (the dead
//    `if (!boneUsedList)` guard of the unsquash loops must stay dead), and
//    TwoInstancesOneFrame two instances of one model that a cache keyed on
//    the model alone would mix up;
//  - the Cache* scenes change, between two builds or frames, what one of the
//    FE-3 caches depends on (time and frames, bone overrides, surface
//    overrides and bolts, skins, the model of a slot, the model registry, a
//    copied instance, several views of a frame); their reference values were
//    recorded on the code before the caches, and each runs a second time with
//    every cache emptied before each step, which must give the same bits;
//  - G2_DUMP_DIR=<dir> writes every hashed value to <dir>/<name>.txt: dump
//    before and after a change and diff the folders to find what moved;
//  - only a change meant to alter results may update a value, and its commit
//    says why; G2_GOLDEN_PRINT=1 prints the table below with the new values.
//
// The skinning values come in two sets: "skin/scalar" (G2_SkinVertexes, the
// portable loop, checked everywhere) and "skin/sse2" (G2_SkinVertexesSSE2,
// what RB_SurfaceGhoul runs on x86, which associates the sums differently).
// RB_SurfaceGhoul's own output must match the kernel it uses, bit for bit.

#include <gtest/gtest.h>
#include "ghoul2_harness.h"

#include <algorithm>
#include <map>
#include <stdio.h>
#include <stdlib.h>

int G2_DecideTraceLod( CGhoul2Info &ghoul2, int useLod, model_t *mod );

namespace {

//
// reference values
//

struct Golden {
	const char			*name;
	unsigned long long	value;
};

// Recorded on x86-64 (MSVC 2022 and the code before any Ghoul2
// optimization); "skin/sse2" values apply to x86 only, every other value
// to every platform
const Golden kGoldens[] = {
	// the synthetic files: if these differ, the generator is not portable
	{ "files/models/test/g2char.gla", 0xe7f5ae0f6b9d7e39ULL },
	{ "files/models/test/g2char.glm", 0xd93524f0502a7eaaULL },
	{ "files/models/test/g2prop.gla", 0x6f1afabeffa018e8ULL },
	{ "files/models/test/g2prop.glm", 0x431cbbfd42db9395ULL },
	{ "files/models/test/g2char2.gla", 0x467016bd5d7e9fbbULL },
	{ "files/models/test/g2char2.glm", 0x456d7fd61d734464ULL },
	{ "files/models/test/g2char3.glm", 0x5f1e968b8f0e6b89ULL },

	// kernels
	{ "kernel/multiply_3x4", 0xceb841ad22f894c9ULL },
	{ "kernel/uncompress", 0xf77fbcbcdd1ccacaULL },
	{ "kernel/skin/scalar", 0x341ac9d7e7807a04ULL },
	{ "kernel/skin/sse2", 0xc3b5e7fdcf74c610ULL },

	// skeletons on the server (no bone smoothing), bolts, attached model, surfaces
	{ "rest/bones", 0x834e4832bd118bafULL },
	{ "loop/bones", 0xbb7d3c77eac3fb6dULL },
	{ "blend/bones", 0x68c857f3185b21beULL },
	{ "reverse/bones", 0x244c0370d1c68ab1ULL },
	{ "angles/bones", 0x862b9772241f4bfcULL },
	{ "bolts/bones", 0x5d375cf1cd705edcULL },
	{ "bolts/bolts", 0x2fe89d6b0553bf5cULL },
	{ "bolts/world", 0x275ff121469f6e9fULL },
	{ "neworigin/bones", 0xb5ae1d0890ed160aULL },
	{ "neworigin/bolts", 0xa20876fd2ab9d4abULL },
	{ "neworigin/world", 0x9cb648e5d4bbd3c5ULL },
	{ "neworigin/render/draw", 0x7a645b53d6532329ULL },
	{ "neworigin/render/skin/scalar", 0xd61627ac047fad50ULL },
	{ "neworigin/render/skin/sse2", 0x64b3fcd8eb332e2cULL },
	{ "neworigin/render/bones", 0x1624939e299b5eefULL },
	{ "surfaces/bones", 0x2ba6fad17da0ab21ULL },
	{ "surfaces/bolts", 0xdb049a7b1127b835ULL },
	{ "surfaces/world", 0x257d5cfe452f83aaULL },

	// client: bone smoothing and unsquash (stale bones included), the render
	// path, two instances in one frame
	{ "smooth/bones", 0x62ff5f4cc8d09cdaULL },
	{ "smooth/bolts", 0xd601d07a139e8e85ULL },
	{ "smooth/world", 0xffcebb746cade28aULL },
	{ "stale/bones", 0x797b365fed3ff421ULL },
	{ "stale/bolts", 0x9f20ab02fb2e4423ULL },
	{ "stale/world", 0xf5ee6b1885cd467fULL },
	{ "stale/render/draw", 0x61e05d95bdfb82edULL },
	{ "stale/render/skin/scalar", 0x1684b2f2b9280104ULL },
	{ "stale/render/skin/sse2", 0x16ceedd67fb21878ULL },
	{ "render/lod0/draw", 0xd506880ebf11a810ULL },
	{ "render/lod0/skin/scalar", 0x4186f935201c0b03ULL },
	{ "render/lod0/skin/sse2", 0x237fcf3e36d68f5bULL },
	{ "render/lod0/bones", 0x1470c532cad8c4c3ULL },
	{ "render/lod0/bolts", 0x3dfa04bbb3a0145fULL },
	{ "render/lod1/draw", 0x6db2fa9e01a5485cULL },
	{ "render/lod1/skin/scalar", 0x85b9567e37174818ULL },
	{ "render/lod1/skin/sse2", 0xe2f3fa17b2e51022ULL },
	{ "render/lod1/bones", 0x1d7650f95877181dULL },
	{ "render/lod1/bolts", 0x180d228fca22ba89ULL },
	{ "render/lod2/draw", 0xf33038569af9f8c4ULL },
	{ "render/lod2/skin/scalar", 0x84c67c4c9f76192cULL },
	{ "render/lod2/skin/sse2", 0x47fa69de0ecd05ebULL },
	{ "render/lod2/bones", 0x10fc6bd56c40067dULL },
	{ "render/lod2/bolts", 0x9877e01a35471c34ULL },
	{ "render/variants/draw", 0xaf8acd1dfe71c64dULL },
	{ "render/variants/skin/scalar", 0x57fc183821d95989ULL },
	{ "render/variants/skin/sse2", 0x18e693d9d01e6a6dULL },
	{ "instances/bones", 0x8131f7f48830b785ULL },
	{ "instances/bolts", 0x9fcfa0c342b5f467ULL },
	{ "instances/world", 0xe683f8827f3f101cULL },
	{ "instances/render/draw", 0x059e02f070dc85e6ULL },
	{ "instances/render/skin/scalar", 0xb0d4edef22203fd4ULL },
	{ "instances/render/skin/sse2", 0x161bd1fc37078937ULL },

	// recorded later on x86-64 Linux, GCC, with the same Ghoul2 code: one
	// instance in two views of different LOD in one frame, one skin shared
	// by two models
	{ "views/bones", 0x046e97a475d97886ULL },
	{ "views/render/draw", 0x37935b68460bce1dULL },
	{ "views/render/skin/scalar", 0x4b3e2308074ee293ULL },
	{ "views/render/skin/sse2", 0x940a2bf2a7421860ULL },
	{ "sharedskin/render/draw", 0xee414bf56f45f941ULL },
	{ "sharedskin/render/skin/scalar", 0x215766b1c51bc40eULL },
	{ "sharedskin/render/skin/sse2", 0x7b0af19660a794f9ULL },

	// collision
	{ "collision", 0x24adb185bddd584fULL },

	// FE-3 caches: scenes that change what the caches depend on, recorded on
	// the code before the caches (the same digests with every cache emptied
	// before each step are checked too)
	{ "cache/frames/bones", 0xde40152932908b6dULL },
	{ "cache/frames/render/draw", 0x1bd438f11677ec95ULL },
	{ "cache/frames/render/skin/scalar", 0x33f8f0b9ae6355a3ULL },
	{ "cache/frames/render/skin/sse2", 0xf276115da1dff549ULL },
	{ "cache/overrides/bones", 0x604db6c8c1975a1bULL },
	{ "cache/overrides/bolts", 0xb33380b6c8025b31ULL },
	{ "cache/overrides/world", 0x857492d9a034eadcULL },
	{ "cache/surfaces/bones", 0xb3399484c54bf2ebULL },
	{ "cache/surfaces/bolts", 0x8c1c735e2cfc18a5ULL },
	{ "cache/surfaces/world", 0x8f5c727375ea3d69ULL },
	{ "cache/surfaces/render/draw", 0xa5d9a4f85c2ae2fcULL },
	{ "cache/surfaces/render/skin/scalar", 0x144d5954987cd412ULL },
	{ "cache/surfaces/render/skin/sse2", 0xc2e0b2a289ff131eULL },
	{ "cache/models/bones", 0x452ff2cdfb04211eULL },
	{ "cache/models/render/draw", 0xfdc5f30779052fb7ULL },
	{ "cache/models/render/skin/scalar", 0xd5f69f3f807a32daULL },
	{ "cache/models/render/skin/sse2", 0xc10951dd9f6e9b5cULL },
	{ "cache/modelkeys/bones", 0x84ca8b5e293cd0f5ULL },
	{ "cache/modelkeys/bolts", 0x8d1e316ea876e709ULL },
	{ "cache/modelkeys/render/draw", 0x4166e8b88db7b064ULL },
	{ "cache/modelkeys/render/skin/scalar", 0xbd2caad27f661777ULL },
	{ "cache/modelkeys/render/skin/sse2", 0x6764ea172313de83ULL },
	{ "cache/registry/bones", 0xdf6f0230c2344b3eULL },
	{ "cache/registry/bolts", 0xc3bd49b794ca0c31ULL },
	{ "cache/registry/world", 0xb905c3541a50b3a1ULL },
	{ "cache/copy/bones", 0x3489859267932121ULL },
	{ "cache/copy/bolts", 0x764875211e6dd49fULL },
	{ "cache/copy/render/draw", 0x02ea67498545fc45ULL },
	{ "cache/copy/render/skin/scalar", 0xae776303ad055c66ULL },
	{ "cache/copy/render/skin/sse2", 0x0fad1fdc43d78807ULL },
	{ "cache/views/bones", 0xb29b9b445d6fbedeULL },
	{ "cache/views/bolts", 0xc9034346d45a27deULL },
	{ "cache/views/render/draw", 0xb4917ded3b16aec9ULL },
	{ "cache/views/render/skin/scalar", 0xb2fece828740266bULL },
	{ "cache/views/render/skin/sse2", 0x08fca717a5dda4bfULL },

	// Kyle from the retail assets0.pk3 (checked when its files match)
	{ "retail/files/models/players/kyle/model.glm", 0x3a2a9e659aab99d7ULL },
	{ "retail/files/models/players/_humanoid/_humanoid.gla", 0xcb967a89b10ab841ULL },
	{ "retail/bones", 0x3574c7b137ce3869ULL },
	{ "retail/bolts", 0x07ae84c8f4a4a7ddULL },
	{ "retail/world", 0x26e373dface18143ULL },
	{ "retail/render/lod0/draw", 0x971aa6745dedd5acULL },
	{ "retail/render/lod0/skin/scalar", 0xe8259014737824b3ULL },
	{ "retail/render/lod0/skin/sse2", 0xf14101cbd220b449ULL },
	{ "retail/render/lod0/bones", 0x844301a3bfb94d44ULL },
	{ "retail/render/lod0/bolts", 0x6f6d9c558dbf3c11ULL },
	{ "retail/render/lod1/draw", 0xf8dab51a6e4b2589ULL },
	{ "retail/render/lod1/skin/scalar", 0xe4ebf906146b1724ULL },
	{ "retail/render/lod1/skin/sse2", 0x7b3cda51c2b4033eULL },
	{ "retail/render/lod1/bones", 0xac3dfb05ffcc5d3cULL },
	{ "retail/render/lod1/bolts", 0xee51eaa26d0e2c1eULL },
	{ "retail/render/lod2/draw", 0xfa56455739d44ff8ULL },
	{ "retail/render/lod2/skin/scalar", 0x3e05a769a3469a92ULL },
	{ "retail/render/lod2/skin/sse2", 0x2dbdf116c9ecd474ULL },
	{ "retail/render/lod2/bones", 0x5c9c271ab6c314c6ULL },
	{ "retail/render/lod2/bolts", 0x7e0b2e35b6820755ULL },
	{ "retail/render/lod3/draw", 0x9cf2fcb3b7a12820ULL },
	{ "retail/render/lod3/skin/scalar", 0x45540c68c0a5d21aULL },
	{ "retail/render/lod3/skin/sse2", 0x31c2b8b42409ae0eULL },
	{ "retail/render/lod3/bones", 0x5af8cbc39f4e5a1cULL },
	{ "retail/render/lod3/bolts", 0xa5b3be121091f23eULL },
	{ "retail/collision", 0x85185fe69ef27398ULL },
};

bool PrintGoldens( void ) {
	const char *v = getenv( "G2_GOLDEN_PRINT" );
	return v && v[0] && v[0] != '0';
}

const Golden *FindGolden( const std::string &name ) {
	for ( size_t i = 0; i < sizeof( kGoldens ) / sizeof( kGoldens[0] ); i++ ) {
		if ( name == kGoldens[i].name ) {
			return &kGoldens[i];
		}
	}
	return NULL;
}

void ExpectGolden( const g2t::Digest &d ) {
	const unsigned long long value = d.Value();
	if ( PrintGoldens() ) {
		printf( "\t{ \"%s\", 0x%016llxULL },\n", d.Name().c_str(), value );
	}
	const Golden *g = FindGolden( d.Name() );
	if ( !g ) {
		ADD_FAILURE() << "no reference value for \"" << d.Name() << "\": add\n"
			<< "\t{ \"" << d.Name() << "\", 0x" << std::hex << value << "ULL },";
		return;
	}
	EXPECT_EQ( g->value, value )
		<< "\"" << d.Name() << "\" changed: the Ghoul2 results are no longer bit-exact.\n"
		<< "Dump the values with G2_DUMP_DIR=<dir> before and after the change and diff them.\n"
		<< "Only a change meant to alter the results may update the value (G2_GOLDEN_PRINT=1).";
}

//
// helpers
//

const vec3_t kNoAngles = { 0, 0, 0 };
const vec3_t kNoScale = { 0, 0, 0 };
const vec3_t kWorldOrigin = { 128.0f, -64.0f, 24.0f };
const int kT0 = 10000;

void HashFile( g2t::Digest &d, const char *name ) {
	const g2t::Bytes *file = g2t::FindFile( name );
	ASSERT_TRUE( file != NULL ) << name;
	d.Int( (int)file->size() );
	for ( size_t i = 0; i < file->size(); i += 4 ) {
		uint32_t w = 0;
		for ( size_t k = 0; k < 4 && i + k < file->size(); k++ ) {
			w |= (uint32_t)( *file )[i + k] << ( 8 * k );
		}
		d.Int( (int)w );
	}
}

#if id386 || idx64
#define G2_PLATFORM_SKIN G2_SkinVertexesSSE2	// what RB_SurfaceGhoul runs
#else
#define G2_PLATFORM_SKIN G2_SkinVertexes
#endif

void HashSkinned( g2t::Digest &d, const vec4_t *xyz, const vec4_t *normal, int numVerts ) {
	for ( int v = 0; v < numVerts; v++ ) {
		d.Floats( xyz[v], 3 );
		d.Floats( normal[v], 3 );
	}
}

bool SameVertexes( const vec4_t *a, const vec4_t *b, int numVerts ) {
	for ( int v = 0; v < numVerts; v++ ) {
		if ( memcmp( a[v], b[v], 3 * sizeof( float ) ) ) {
			return false;
		}
	}
	return true;
}

// The model whose skeleton a draw surface uses
int ModelOfBoneList( CGhoul2Info_v &ghoul2, const void *boneList ) {
	for ( size_t i = 0; i < ghoul2.size(); i++ ) {
		if ( &ghoul2[i].mTempBoneList == boneList ) {
			return (int)i;
		}
	}
	return -1;
}

// What G2API_GetBoltMatrix gives the game and cgame (saber and muzzle
// positions), for every bolt in use of every model of the instance, without
// and with a model scale. Only the translation is hashed: the rotation goes
// through a 270 degree turn (Create_Matrix) whose sine and cosine depend on
// the C library, while the translation only meets the world matrix of angles
// 0, whose sines and cosines are exact.
void HashWorldBolts( g2t::Digest &d, g2handle_t h, int time ) {
	static const vec3_t scale = { 1.25f, 0.75f, 1.5f };
	CGhoul2Info_v &ghoul2 = *G2API_GetGhoul2Model( h );
	for ( size_t i = 0; i < ghoul2.size(); i++ ) {
		d.Label( "model" );
		d.Int( (int)i );
		for ( size_t b = 0; b < ghoul2[i].mBltlist.size(); b++ ) {
			if ( ghoul2[i].mBltlist[b].boneNumber == -1 && ghoul2[i].mBltlist[b].surfaceNumber == -1 ) {
				continue;
			}
			d.Int( (int)b );
			mdxaBone_t m;
			ASSERT_TRUE( G2API_GetBoltMatrix( h, (int)i, (int)b, &m, kNoAngles, kWorldOrigin, time, NULL, kNoScale ) );
			d.Float( m.matrix[0][3] );
			d.Float( m.matrix[1][3] );
			d.Float( m.matrix[2][3] );
			ASSERT_TRUE( G2API_GetBoltMatrix( h, (int)i, (int)b, &m, kNoAngles, kWorldOrigin, time, NULL, scale ) );
			d.Float( m.matrix[0][3] );
			d.Float( m.matrix[1][3] );
			d.Float( m.matrix[2][3] );
		}
	}
}

bool RecordLess( const CollisionRecord_t *a, const CollisionRecord_t *b ) {
	if ( a->mDistance != b->mDistance ) {
		return a->mDistance < b->mDistance;
	}
	if ( a->mModelIndex != b->mModelIndex ) {
		return a->mModelIndex < b->mModelIndex;
	}
	if ( a->mSurfaceIndex != b->mSurfaceIndex ) {
		return a->mSurfaceIndex < b->mSurfaceIndex;
	}
	return a->mPolyIndex < b->mPolyIndex;
}

//
// fixture: a Ghoul2 instance, driven as the game and cgame drive it
//

class Ghoul2Reference : public ::testing::Test {
protected:
	g2handle_t	handle;
	g2handle_t	handle2;	// a second instance, for the scenes that draw two
	g2t::Bolts	bolts;
	g2t::Bolts	bolts2;
	// the FE-3 cache tests (see "caches" below): no cache kept from a step to
	// the next
	bool		emptyCaches;
	std::map<std::string, unsigned long long> cachedRun;

	void SetUp() {
		g2t::Init();
		g2t::AddSyntheticModels();
		handle = 0;
		handle2 = 0;
		emptyCaches = false;
	}

	// Before each step of a scene (skeleton build, frame): in the second run
	// of a cache test, every cache of the Ghoul2 code is emptied, so the step
	// computes everything again, as the code did before the caches
	void CacheStep( void ) {
		if ( emptyCaches ) {
			G2Cache_NewGeneration();
		}
	}

	// A cache test runs its scene twice from the same start: first as the
	// engine runs it, its caches kept from one step to the next (pass 0),
	// then with every cache emptied before each step (pass 1)
	void BeginCachePass( int pass ) {
		if ( pass ) {
			if ( handle2 ) {
				G2API_CleanGhoul2Models( &handle2 );
			}
			if ( handle ) {
				G2API_CleanGhoul2Models( &handle );
			}
			g2t::Init();
			g2t::AddSyntheticModels();
		}
		bolts = g2t::Bolts();
		bolts2 = g2t::Bolts();
		emptyCaches = pass != 0;
	}

	// the name of a digest of a cache test: the second run dumps its values
	// apart (G2_DUMP_DIR)
	static std::string CacheDigestName( int pass, const char *name ) {
		return pass ? std::string( name ) + "#uncached" : std::string( name );
	}

	// Steps of a cache test: a skeleton build at kT0 + each time, through
	// G2_ConstructGhoulSkeleton, or through R_AddGhoulSurfaces on every third
	// step, then the bones
	void CacheBuilds( const int *times, int count, int &step, g2t::Digest &bones,
					  g2t::Digest &draw, g2t::Digest &scalar, g2t::Digest &sse2 ) {
		for ( int k = 0; k < count; k++, step++ ) {
			const int t = kT0 + times[k];
			if ( step % 3 == 2 ) {
				RenderFrame( t, draw, scalar, sse2 );
			} else {
				tr.refdef.time = t;
				BuildSkeleton( t );
			}
			g2t::HashBones( bones, G2() );
		}
	}

	// The first run must give the reference value, the second the same bits
	void CheckCacheDigest( int pass, const g2t::Digest &d ) {
		if ( !pass ) {
			ExpectGolden( d );
			cachedRun[d.Name()] = d.Value();
			return;
		}
		const std::string name = d.Name().substr( 0, d.Name().find( '#' ) );
		ASSERT_TRUE( cachedRun.count( name ) ) << name;
		EXPECT_EQ( cachedRun[name], d.Value() )
			<< "\"" << name << "\" differs when no cache is kept from one step to the next: a cache gave a stale result.\n"
			<< "Dump the values with G2_DUMP_DIR=<dir>: " << name << ".txt and " << d.Name() << ".txt.";
	}

	void TearDown() {
		if ( handle2 ) {
			G2API_CleanGhoul2Models( &handle2 );
		}
		if ( handle ) {
			G2API_CleanGhoul2Models( &handle );
		}
		g2t::Init();
	}

	CGhoul2Info_v &G2( void ) {
		return *G2API_GetGhoul2Model( handle );
	}

	// The skeleton build the game and cgame trigger through
	// G2API_GetBoltMatrix; with a digest, then the world-space bolts they get
	// back (HashWorldBolts)
	void BuildThroughBolt( int time, g2t::Digest *world = NULL ) {
		BuildInstance( handle, bolts.rHand, time, world );
	}

	void BuildInstance( g2handle_t h, int bolt, int time, g2t::Digest *world ) {
		CacheStep();
		mdxaBone_t m;
		ASSERT_TRUE( G2API_GetBoltMatrix( h, 0, bolt, &m, kNoAngles, kWorldOrigin, time, NULL, kNoScale ) );
		EXPECT_EQ( time, ( *G2API_GetGhoul2Model( h ) )[0].mSkelFrameNum );
		if ( world ) {
			HashWorldBolts( *world, h, time );
		}
	}

	void BuildSkeleton( int time ) {
		CacheStep();
		G2_ConstructGhoulSkeleton( G2(), time, NULL, true, kNoAngles, vec3_origin, kNoScale, false );
	}

	// One client frame: R_AddGhoulSurfaces, then RB_SurfaceGhoul for each
	// draw surface, twice (the dynamic glow pass draws them again), checked
	// against the skinning kernel it uses
	void RenderFrame( int time, g2t::Digest &draw, g2t::Digest &scalar, g2t::Digest &sse2,
					  qhandle_t customShader = 0, qhandle_t customSkin = 0, int renderfx = 0 ) {
		RenderEntities( &handle, 1, time, draw, scalar, sse2, customShader, customSkin, renderfx );
	}

	// The same with one entity per instance, added in this order
	void RenderEntities( const g2handle_t *handles, int numEntities, int time, g2t::Digest &draw, g2t::Digest &scalar, g2t::Digest &sse2,
						 qhandle_t customShader = 0, qhandle_t customSkin = 0, int renderfx = 0 ) {
		BeginFrame( time );
		AddEntities( handles, numEntities, customShader, customSkin, renderfx );
		DrawSurfaces( g2t::drawSurfs, handles, numEntities, draw, scalar, sse2 );
	}

	// One frame of several views of the instance (a mirror or a portal, a
	// second scene), each at its projected radius: the front end adds the
	// surfaces of every view, then the backend draws each view's in turn
	void RenderViews( const float *radius, int numViews, int time, g2t::Digest &draw, g2t::Digest &scalar, g2t::Digest &sse2 ) {
		BeginFrame( time );
		std::vector<std::vector<g2t::DrawSurf> > views( numViews );
		for ( int v = 0; v < numViews; v++ ) {
			g2t::projectedRadius = radius[v];
			g2t::ClearDrawSurfs();
			AddEntities( &handle, 1, 0, 0, 0 );
			views[v] = g2t::drawSurfs;
		}
		for ( int v = 0; v < numViews; v++ ) {
			DrawSurfaces( views[v], &handle, 1, draw, scalar, sse2 );
		}
	}

	void BeginFrame( int time ) {
		CacheStep();
		tr.refdef.time = time;
		R_ResetRenderableSurfaces();
		g2t::ClearDrawSurfs();
	}

	void AddEntities( const g2handle_t *handles, int numEntities, qhandle_t customShader, qhandle_t customSkin, int renderfx ) {
		for ( int e = 0; e < numEntities; e++ ) {
			AddEntity( handles[e], e, customShader, customSkin, renderfx );
		}
		ASSERT_FALSE( g2t::drawSurfs.empty() );
	}

	// R_AddGhoulSurfaces for the entity number e of a frame
	void AddEntity( g2handle_t h, int e, qhandle_t customShader, qhandle_t customSkin, int renderfx ) {
		trRefEntity_t ent;
		memset( &ent, 0, sizeof( ent ) );
		ent.e.ghoul2 = h;
		ent.e.radius = 64.0f;
		ent.e.origin[0] = 256.0f + 128.0f * e;
		ent.e.customShader = customShader;
		ent.e.customSkin = customSkin;
		ent.e.renderfx = renderfx;
		R_AddGhoulSurfaces( &ent );
	}

	// RB_SurfaceGhoul for each draw surface, twice (the dynamic glow pass
	// draws them again), checked against the skinning kernel it uses
	void DrawSurfaces( const std::vector<g2t::DrawSurf> &drawSurfs, const g2handle_t *handles, int numEntities,
					   g2t::Digest &draw, g2t::Digest &scalar, g2t::Digest &sse2 ) {
		draw.Int( (int)drawSurfs.size() );
		for ( int pass = 0; pass < 2; pass++ ) {
			for ( size_t i = 0; i < drawSurfs.size(); i++ ) {
				const g2t::DrawSurf &ds = drawSurfs[i];
				const mdxmSurface_t *surface = ds.surf->surfaceData;
				const mdxaBone_v &bones = *(const mdxaBone_v *)ds.surf->boneList;

				// batches start anywhere in tess
				const int base = (int)( ( i * 7 + pass * 3 ) % 32 );
				tess.numVertexes = base;
				tess.numIndexes = base * 3;
				RB_SurfaceGhoul( ds.surf );
				ASSERT_EQ( base + surface->numVerts, tess.numVertexes );
				ASSERT_EQ( base * 3 + surface->numTriangles * 3, tess.numIndexes );

				G2_PLATFORM_SKIN( surface, bones, g2t::skinXyz, g2t::skinNormal );
				EXPECT_TRUE( SameVertexes( &tess.xyz[base], g2t::skinXyz, surface->numVerts ) );
				EXPECT_TRUE( SameVertexes( &tess.normal[base], g2t::skinNormal, surface->numVerts ) );
				if ( pass ) {
					continue;
				}

				// the entity (when there are several) and the model whose
				// skeleton the surface uses
				int entity = 0, model = -1;
				for ( ; entity < numEntities; entity++ ) {
					model = ModelOfBoneList( *G2API_GetGhoul2Model( handles[entity] ), ds.surf->boneList );
					if ( model >= 0 ) {
						break;
					}
				}
				if ( numEntities > 1 ) {
					draw.Int( entity );
				}
				draw.Int( model );
				draw.Int( surface->thisSurfaceIndex );
				draw.Int( surface->numVerts );
				draw.String( ds.shader ? ds.shader->name : "<none>" );
				draw.Int( ds.fogIndex );
				for ( int k = 0; k < surface->numTriangles * 3; k++ ) {
					draw.Int( (int)tess.indexes[base * 3 + k] - base );
				}
				draw.Floats( &tess.texCoords[0][base][0], 2 * surface->numVerts );

				G2_SkinVertexes( surface, bones, g2t::skinXyz, g2t::skinNormal );
				HashSkinned( scalar, g2t::skinXyz, g2t::skinNormal, surface->numVerts );
#if id386 || idx64
				G2_SkinVertexesSSE2( surface, bones, g2t::skinXyz, g2t::skinNormal );
				HashSkinned( sse2, g2t::skinXyz, g2t::skinNormal, surface->numVerts );
#endif
			}
		}
		EXPECT_EQ( 0, g2t::tessOverflows );
	}

	// A view of a frame: a mirror or a portal draws the entities again, in
	// another LOD (what ProjectRadius gives), and the cgame can give an
	// entity another skin or shader there
	struct View {
		float		projectedRadius;
		qhandle_t	customShader;
		qhandle_t	customSkin;
	};

	// One frame of several views of the same entities: the skeletons are built
	// in the first one, the others draw them again at the same time
	void RenderViews( const g2handle_t *handles, int numEntities, int time, const View *views, int numViews,
					  g2t::Digest &draw, g2t::Digest &scalar, g2t::Digest &sse2 ) {
		BeginFrame( time );
		for ( int v = 0; v < numViews; v++ ) {
			CacheStep();
			g2t::projectedRadius = views[v].projectedRadius;
			AddEntities( handles, numEntities, views[v].customShader, views[v].customSkin, 0 );
		}
		DrawSurfaces( g2t::drawSurfs, handles, numEntities, draw, scalar, sse2 );
	}

	// G2API_CollisionDetect, as the game traces a shot or a saber: the
	// records in a canonical order (qsort is not stable), then the vertexes
	// of the collision skinning. Returns the number of hits.
	int Collide( int time, const vec3_t start, const vec3_t end, int useLod, float radius, g2t::Digest &d ) {
		CacheStep();
		CollisionRecord_t records[MAX_G2_COLLISIONS];
		memset( records, 0, sizeof( records ) );
		for ( int i = 0; i < MAX_G2_COLLISIONS; i++ ) {
			records[i].mEntityNum = -1;
			records[i].mDistance = 100000.0f;
		}
		CMiniHeap heap( 2 * 1024 * 1024 );
		const vec3_t origin = { 16.0f, 8.0f, 0.0f };
		G2API_CollisionDetect( records, handle, kNoAngles, origin, time, 5, start, end, kNoScale, &heap, G2_COLLIDE, useLod, radius );

		std::vector<const CollisionRecord_t *> hits;
		for ( int i = 0; i < MAX_G2_COLLISIONS; i++ ) {
			if ( records[i].mEntityNum != -1 ) {
				hits.push_back( &records[i] );
			}
		}
		std::sort( hits.begin(), hits.end(), RecordLess );
		d.Int( (int)hits.size() );
		for ( size_t i = 0; i < hits.size(); i++ ) {
			const CollisionRecord_t &r = *hits[i];
			d.Float( r.mDistance );
			d.Int( r.mEntityNum );
			d.Int( r.mModelIndex );
			d.Int( r.mPolyIndex );
			d.Int( r.mSurfaceIndex );
			d.Floats( r.mCollisionPosition, 3 );
			d.Floats( r.mCollisionNormal, 3 );
			d.Int( r.mFlags );
			d.Int( r.mMaterial );
			d.Int( r.mLocation );
			d.Float( r.mBarycentricI );
			d.Float( r.mBarycentricJ );
		}

		CGhoul2Info_v &ghoul2 = G2();
		for ( size_t i = 0; i < ghoul2.size(); i++ ) {
			model_t *mod = R_GetModelByHandle( RE_RegisterModel( ghoul2[i].mFileName ) );
			const int lod = G2_DecideTraceLod( ghoul2[i], useLod, mod );
			for ( int s = 0; s < mod->mdxm->numSurfaces; s++ ) {
				const float *verts = (const float *)ghoul2[i].mTransformedVertsArray[s];
				d.Int( verts ? 1 : 0 );
				if ( verts ) {
					const mdxmSurface_t *surface = (const mdxmSurface_t *)G2_FindSurface( mod, s, lod );
					d.Floats( verts, surface->numVerts * 5 );
				}
			}
		}
		return (int)hits.size();
	}
};

//
// inputs
//

// The generator must give the same bytes everywhere, or no other value can hold
TEST_F( Ghoul2Reference, SyntheticFilesAreIdenticalEverywhere ) {
	const char *files[] = { g2t::kCharGLA, g2t::kCharGLM, g2t::kPropGLA, g2t::kPropGLM, g2t::kChar2GLA, g2t::kChar2GLM, g2t::kChar3GLM };
	for ( size_t i = 0; i < sizeof( files ) / sizeof( files[0] ); i++ ) {
		g2t::Digest d( std::string( "files/" ) + files[i] );
		HashFile( d, files[i] );
		ExpectGolden( d );
	}
}

TEST_F( Ghoul2Reference, SyntheticModelsLoad ) {
	model_t *glm = g2t::ModelByName( g2t::kCharGLM );
	ASSERT_EQ( MOD_MDXM, glm->type );
	EXPECT_EQ( (int)g2t::kCharLods, glm->numLods );
	EXPECT_EQ( (int)g2t::kCharSurfaces, glm->mdxm->numSurfaces );
	model_t *gla = R_GetModelByHandle( glm->mdxm->animIndex );
	ASSERT_EQ( MOD_MDXA, gla->type );
	EXPECT_EQ( (int)g2t::kCharBones, gla->mdxa->numBones );
	EXPECT_EQ( (int)g2t::kCharFrames, gla->mdxa->numFrames );

	model_t *prop = g2t::ModelByName( g2t::kPropGLM );
	ASSERT_EQ( MOD_MDXM, prop->type );
	EXPECT_EQ( MOD_MDXA, R_GetModelByHandle( prop->mdxm->animIndex )->type );

	EXPECT_EQ( 0, RE_RegisterModel( "models/test/missing.glm" ) );
	EXPECT_EQ( MOD_BAD, R_GetModelByHandle( 0 )->type );
}

//
// kernels
//

TEST_F( Ghoul2Reference, Multiply3x4Matrix ) {
	g2t::Digest d( "kernel/multiply_3x4" );
	uint32_t s = 12345;
	for ( int n = 0; n < 2048; n++ ) {
		mdxaBone_t a, b, out;
		float *fa = &a.matrix[0][0], *fb = &b.matrix[0][0];
		for ( int i = 0; i < 12; i++ ) {
			s = s * 1664525u + 1013904223u;
			fa[i] = (float)( (int)( s >> 16 ) - 32768 ) / 4096.0f;
			s = s * 1664525u + 1013904223u;
			fb[i] = (float)( (int)( s >> 16 ) - 32768 ) / 4096.0f;
		}
		Multiply_3x4Matrix( &out, &a, &b );
		d.Matrix( out );
	}
	ExpectGolden( d );
}

TEST_F( Ghoul2Reference, UncompressBones ) {
	g2t::Digest d( "kernel/uncompress" );
	model_t *gla = R_GetModelByHandle( g2t::ModelByName( g2t::kCharGLM )->mdxm->animIndex );
	for ( int f = 0; f < gla->mdxa->numFrames; f++ ) {
		for ( int b = 0; b < gla->mdxa->numBones; b++ ) {
			mdxaBone_t m;
			UnCompressBone( m.matrix, b, gla->mdxa, f );
			d.Matrix( m );
		}
	}
	ExpectGolden( d );
}

// Every surface of every LOD, skinned by both kernels with an animated skeleton
TEST_F( Ghoul2Reference, SkinningKernels ) {
	ASSERT_TRUE( g2t::SetupCharacter( &handle, kT0, &bolts ) );
	BuildThroughBolt( kT0 + 210 );
	const mdxaBone_v &bones = G2()[0].mTempBoneList;
	model_t *mod = g2t::ModelByName( g2t::kCharGLM );

	g2t::Digest scalar( "kernel/skin/scalar" );
	g2t::Digest sse2( "kernel/skin/sse2" );
	int verts = 0;
	for ( int lod = 0; lod < mod->numLods; lod++ ) {
		for ( int s = 0; s < mod->mdxm->numSurfaces; s++ ) {
			const mdxmSurface_t *surface = (const mdxmSurface_t *)G2_FindSurface( mod, s, lod );
			G2_SkinVertexes( surface, bones, g2t::skinXyz, g2t::skinNormal );
			HashSkinned( scalar, g2t::skinXyz, g2t::skinNormal, surface->numVerts );
#if id386 || idx64
			G2_SkinVertexesSSE2( surface, bones, g2t::skinXyz, g2t::skinNormal );
			HashSkinned( sse2, g2t::skinXyz, g2t::skinNormal, surface->numVerts );
#endif
			verts += surface->numVerts;
		}
	}
	EXPECT_GT( verts, 1000 );
	ExpectGolden( scalar );
#if id386 || idx64
	ExpectGolden( sse2 );
#endif
}

//
// skeletons (server: the bone smoothing cvars do not exist)
//

TEST_F( Ghoul2Reference, RestPose ) {
	ASSERT_TRUE( g2t::CreateCharacter( &handle ) );
	g2t::Digest bones( "rest/bones" );
	BuildSkeleton( kT0 );
	g2t::HashBones( bones, G2() );
	ExpectGolden( bones );
}

// One looping animation, fractional frames, wrapping around its end
TEST_F( Ghoul2Reference, LoopingAnimation ) {
	ASSERT_TRUE( g2t::CreateCharacter( &handle ) );
	ASSERT_TRUE( G2API_SetBoneAnim( handle, 0, "model_root", 3, 40, BONE_ANIM_OVERRIDE_LOOP, 1.3f, kT0, -1, -1 ) );
	g2t::Digest bones( "loop/bones" );
	for ( int k = 0; k < 12; k++ ) {
		BuildSkeleton( kT0 + k * 137 );
		g2t::HashBones( bones, G2() );
	}
	ExpectGolden( bones );
}

// A blend between two animations (BONE_ANIM_BLEND), during and after it,
// with the torso on its own animation
TEST_F( Ghoul2Reference, AnimationBlend ) {
	ASSERT_TRUE( g2t::CreateCharacter( &handle ) );
	ASSERT_TRUE( G2API_SetBoneAnim( handle, 0, "model_root", 2, 20, BONE_ANIM_OVERRIDE_LOOP, 1.0f, kT0, -1, -1 ) );
	ASSERT_TRUE( G2API_SetBoneAnim( handle, 0, "lower_lumbar", 10, 30, BONE_ANIM_OVERRIDE_LOOP | BONE_ANIM_BLEND, 0.8f, kT0, 12.5f, 150 ) );
	ASSERT_TRUE( G2API_SetBoneAnim( handle, 0, "model_root", 25, 45, BONE_ANIM_OVERRIDE_FREEZE | BONE_ANIM_BLEND, 1.0f, kT0 + 400, -1, 300 ) );
	g2t::Digest bones( "blend/bones" );
	static const int times[] = { 400, 475, 550, 625, 699, 701, 800, 1500 };
	for ( size_t k = 0; k < sizeof( times ) / sizeof( times[0] ); k++ ) {
		BuildSkeleton( kT0 + times[k] );
		g2t::HashBones( bones, G2() );
	}
	ExpectGolden( bones );
}

// Negative speeds (looping, frozen), a paused animation, freezes at the
// end, an animation that stops at its end, animations of a single frame
TEST_F( Ghoul2Reference, ReverseFrozenPaused ) {
	ASSERT_TRUE( g2t::CreateCharacter( &handle ) );
	ASSERT_TRUE( G2API_SetBoneAnim( handle, 0, "model_root", 40, 10, BONE_ANIM_OVERRIDE_LOOP, -1.0f, kT0, -1, -1 ) );
	ASSERT_TRUE( G2API_SetBoneAnim( handle, 0, "rhumerus", 30, 20, BONE_ANIM_OVERRIDE_FREEZE, -0.7f, kT0, -1, -1 ) );
	ASSERT_TRUE( G2API_SetBoneAnim( handle, 0, "lhumerus", 5, 25, BONE_ANIM_OVERRIDE_LOOP, 1.0f, kT0, -1, -1 ) );
	ASSERT_TRUE( G2API_SetBoneAnim( handle, 0, "rfemurYZ", 30, 34, BONE_ANIM_OVERRIDE_FREEZE, 2.0f, kT0, -1, -1 ) );
	ASSERT_TRUE( G2API_SetBoneAnim( handle, 0, "lhand", 5, 15, BONE_ANIM_OVERRIDE, 1.0f, kT0, -1, -1 ) );
	ASSERT_TRUE( G2API_SetBoneAnim( handle, 0, "ltibia", 12, 12, BONE_ANIM_OVERRIDE_LOOP, 1.0f, kT0, -1, -1 ) );
	ASSERT_TRUE( G2API_SetBoneAnim( handle, 0, "rtibia", 20, 20, BONE_ANIM_OVERRIDE_LOOP, -1.0f, kT0, -1, -1 ) );
	ASSERT_TRUE( G2API_PauseBoneAnim( &G2()[0], "lhumerus", kT0 + 330 ) );
	g2t::Digest bones( "reverse/bones" );
	// at 1475 model_root is between frames 11 and 10: the reversed loop's virtual frame
	static const int times[] = { 0, 173, 346, 519, 692, 865, 1038, 1211, 1384, 1475, 1557, 2000 };
	for ( size_t k = 0; k < sizeof( times ) / sizeof( times[0] ); k++ ) {
		BuildSkeleton( kT0 + times[k] );
		g2t::HashBones( bones, G2() );
	}
	ExpectGolden( bones );
}

// Bone angle overrides: POSTMULT (torso aim, head look), REPLACE, PREMULT
// on the root and on another bone, and a REPLACE from angles with a blend
// time (its blend branch runs once the blend time is over)
TEST_F( Ghoul2Reference, BoneAngleOverrides ) {
	ASSERT_TRUE( g2t::CreateCharacter( &handle ) );
	ASSERT_TRUE( g2t::AnimateCharacter( handle, kT0 ) );
	ASSERT_TRUE( G2API_SetBoneAnglesMatrix( &G2()[0], "lhumerus", g2t::RotationMatrix( 0.95, -0.2, 0.2, 0.1 ), BONE_ANGLES_REPLACE, NULL, 0, kT0 ) );
	ASSERT_TRUE( G2API_SetBoneAnglesMatrix( &G2()[0], "lclavical", g2t::RotationMatrix( 0.98, 0.1, 0.0, -0.15, 0.0f, 0.5f, 0.0f ), BONE_ANGLES_PREMULT, NULL, 0, kT0 ) );
	ASSERT_TRUE( G2API_SetBoneAngles( handle, 0, "rclavical", kNoAngles, BONE_ANGLES_REPLACE, POSITIVE_Z, NEGATIVE_Y, NEGATIVE_X, NULL, 200, kT0 ) );
	g2t::Digest bones( "angles/bones" );
	static const int times[] = { 0, 50, 199, 201, 260, 640 };
	for ( size_t k = 0; k < sizeof( times ) / sizeof( times[0] ); k++ ) {
		BuildSkeleton( kT0 + times[k] );
		g2t::HashBones( bones, G2() );
	}
	ExpectGolden( bones );
}

// Bolts on tag surfaces (one with a single bone, one blending three), on
// bones (always transformed, never transformed, used by no surface), on a
// generated surface, and a model bolted to another; in model space and in
// world space
TEST_F( Ghoul2Reference, BoltsAndAttachedModel ) {
	ASSERT_TRUE( g2t::SetupCharacter( &handle, kT0, &bolts ) );
	g2t::Digest bones( "bolts/bones" );
	g2t::Digest boltDigest( "bolts/bolts" );
	g2t::Digest world( "bolts/world" );
	for ( int k = 0; k < 12; k++ ) {
		BuildThroughBolt( kT0 + k * 50 + ( k * k ) % 7, &world );
		g2t::HashBones( bones, G2() );
		g2t::HashBolts( boltDigest, G2() );
	}
	ExpectGolden( bones );
	ExpectGolden( boltDigest );
	ExpectGolden( world );
}

// A model whose origin is one of its bolts (G2API_SetNewOrigin)
TEST_F( Ghoul2Reference, NewOrigin ) {
	ASSERT_TRUE( g2t::SetupCharacter( &handle, kT0, &bolts ) );
	ASSERT_TRUE( G2API_SetNewOrigin( handle, bolts.lumbar ) );
	g2t::Digest bones( "neworigin/bones" );
	g2t::Digest boltDigest( "neworigin/bolts" );
	g2t::Digest world( "neworigin/world" );
	for ( int k = 0; k < 6; k++ ) {
		BuildThroughBolt( kT0 + 30 + k * 90, &world );
		g2t::HashBones( bones, G2() );
		g2t::HashBolts( boltDigest, G2() );
	}
	ExpectGolden( bones );
	ExpectGolden( boltDigest );
	ExpectGolden( world );

	// R_AddGhoulSurfaces has its own new origin code
	g2t::Digest draw( "neworigin/render/draw" );
	g2t::Digest scalar( "neworigin/render/skin/scalar" );
	g2t::Digest sse2( "neworigin/render/skin/sse2" );
	g2t::Digest renderBones( "neworigin/render/bones" );
	for ( int k = 0; k < 2; k++ ) {
		RenderFrame( kT0 + 700 + k * 45, draw, scalar, sse2 );
		g2t::HashBones( renderBones, G2() );
	}
	ExpectGolden( draw );
	ExpectGolden( scalar );
#if id386 || idx64
	ExpectGolden( sse2 );
#endif
	ExpectGolden( renderBones );
}

// Surfaces turned off and on, then another root surface: the bones no
// surface uses any more keep their stale matrices. No bolt on a generated
// surface here: G2_RemoveRedundantBolts (called by G2_SetRootSurface) reads
// past the end of the bolt list after it removes one (G2_FindOverrideSurface
// never finds a generated surface), and what it reads there is undefined.
TEST_F( Ghoul2Reference, SurfaceOverridesAndRoot ) {
	ASSERT_TRUE( g2t::CreateCharacter( &handle ) );
	ASSERT_TRUE( g2t::AnimateCharacter( handle, kT0 ) );
	ASSERT_TRUE( g2t::AddCharacterBolts( handle, &bolts, false ) );
	ASSERT_TRUE( g2t::AttachProp( handle, kT0, &bolts ) );
	g2t::Digest bones( "surfaces/bones" );
	g2t::Digest boltDigest( "surfaces/bolts" );
	g2t::Digest world( "surfaces/world" );
	BuildThroughBolt( kT0 + 40 );
	ASSERT_TRUE( G2API_SetSurfaceOnOff( handle, "cloak", G2SURFACEFLAG_OFF ) );
	ASSERT_TRUE( G2API_SetSurfaceOnOff( handle, "l_leg", G2SURFACEFLAG_OFF | G2SURFACEFLAG_NODESCENDANTS ) );
	ASSERT_TRUE( G2API_SetSurfaceOnOff( handle, "head_cap_torso_off", 0 ) );
	BuildThroughBolt( kT0 + 95, &world );
	g2t::HashBones( bones, G2() );
	g2t::HashBolts( boltDigest, G2() );
	ASSERT_TRUE( G2API_SetRootSurface( handle, 0, "torso" ) );
	BuildThroughBolt( kT0 + 160, &world );
	g2t::HashBones( bones, G2() );
	g2t::HashBolts( boltDigest, G2() );
	ExpectGolden( bones );
	ExpectGolden( boltDigest );
	ExpectGolden( world );
}

//
// client: bone smoothing and unsquash, the render path
//

// r_ghoul2animsmooth .3 and r_ghoul2unsqashaftersmooth 1 blend each bone
// with the previous skeleton, so every frame depends on the ones before
TEST_F( Ghoul2Reference, ClientSmoothing ) {
	g2t::SetEngineCvars( true );
	ASSERT_TRUE( g2t::SetupCharacter( &handle, kT0, &bolts ) );
	g2t::Digest bones( "smooth/bones" );
	g2t::Digest boltDigest( "smooth/bolts" );
	g2t::Digest world( "smooth/world" );
	static const int times[] = { 0, 16, 32, 48, 56, 72, 88, 104, 120, 620, 636, 652 };
	for ( size_t k = 0; k < sizeof( times ) / sizeof( times[0] ); k++ ) {
		tr.refdef.time = kT0 + times[k];
		BuildThroughBolt( kT0 + times[k], &world );
		g2t::HashBones( bones, G2() );
		g2t::HashBolts( boltDigest, G2() );
	}
	ExpectGolden( bones );
	ExpectGolden( boltDigest );
	ExpectGolden( world );
}

// Client smoothing and unsquash on bones that stop being used, then are used
// again: surfaces turned off, another root surface, the whole body back. A
// bone no surface uses keeps the matrix of the last frame it was built, but
// both unsquash loops still go over it (their `if (!boneUsedList)` guard is
// dead), so each frame changes that stale matrix a little; the bolts on the
// bone follow it, and once the bone is used again the smoothing blends its new
// pose with it. The FE-3 caches must keep this as it is (ROADMAP.md: do not
// "fix" the guard). Even frames build the skeleton through a bolt
// (G2_ConstructGhoulSkeleton) and draw it, odd frames build it in
// R_AddGhoulSurfaces: each of the two unsquash loops runs on stale bones.
TEST_F( Ghoul2Reference, ClientStaleBones ) {
	g2t::SetEngineCvars( true );
	ASSERT_TRUE( g2t::CreateCharacter( &handle ) );
	ASSERT_TRUE( g2t::AnimateCharacter( handle, kT0 ) );
	// no bolt on a generated surface: see SurfaceOverridesAndRoot
	ASSERT_TRUE( g2t::AddCharacterBolts( handle, &bolts, false ) );
	ASSERT_TRUE( g2t::AttachProp( handle, kT0, &bolts ) );
	ASSERT_GE( G2API_AddBolt( handle, 0, "ltibia" ), 0 );
	ASSERT_GE( G2API_AddBolt( handle, 0, "rtibia" ), 0 );

	g2t::Digest bones( "stale/bones" );
	g2t::Digest boltDigest( "stale/bolts" );
	g2t::Digest world( "stale/world" );
	g2t::Digest draw( "stale/render/draw" );
	g2t::Digest scalar( "stale/render/skin/scalar" );
	g2t::Digest sse2( "stale/render/skin/sse2" );
	for ( int k = 0; k < 24; k++ ) {
		if ( k == 3 ) {
			// no surface uses ltibia and ltalus any more
			ASSERT_TRUE( G2API_SetSurfaceOnOff( handle, "cloak", G2SURFACEFLAG_OFF ) );
			ASSERT_TRUE( G2API_SetSurfaceOnOff( handle, "l_leg", G2SURFACEFLAG_OFF | G2SURFACEFLAG_NODESCENDANTS ) );
		} else if ( k == 9 ) {
			// below the torso, no surface uses a leg bone. G2_SetRootSurface
			// also drops the overrides and the bolts it finds outside the new
			// root (the cloak comes back, the bolts on the shins go): turn the
			// cloak off and bolt the shins again
			ASSERT_TRUE( G2API_SetRootSurface( handle, 0, "torso" ) );
			ASSERT_TRUE( G2API_SetSurfaceOnOff( handle, "cloak", G2SURFACEFLAG_OFF ) );
			ASSERT_GE( G2API_AddBolt( handle, 0, "rtibia" ), 0 );
			ASSERT_GE( G2API_AddBolt( handle, 0, "ltibia" ), 0 );
		} else if ( k == 15 ) {
			// the whole body again (this drops the cloak override too): the
			// leg bones are smoothed from their stale matrices
			ASSERT_TRUE( G2API_SetRootSurface( handle, 0, "hips" ) );
		}
		const int t = kT0 + 16 * k;
		if ( !( k & 1 ) ) {
			tr.refdef.time = t;
			BuildThroughBolt( t, &world );
		}
		RenderFrame( t, draw, scalar, sse2 );
		g2t::HashBones( bones, G2() );
		g2t::HashBolts( boltDigest, G2() );
	}
	ExpectGolden( bones );
	ExpectGolden( boltDigest );
	ExpectGolden( world );
	ExpectGolden( draw );
	ExpectGolden( scalar );
#if id386 || idx64
	ExpectGolden( sse2 );
#endif
}

// R_AddGhoulSurfaces then RB_SurfaceGhoul, in each LOD
TEST_F( Ghoul2Reference, RenderLods ) {
	g2t::SetEngineCvars( true );
	ASSERT_TRUE( g2t::SetupCharacter( &handle, kT0, &bolts ) );

	// what ProjectRadius returns for LOD 0, 1 and 2 (r_lodscale 5)
	static const float radius[3] = { 0.0f, 0.12f, 0.04f };
	for ( int lod = 0; lod < 3; lod++ ) {
		char name[64];
		Com_sprintf( name, sizeof( name ), "render/lod%d/", lod );
		g2t::Digest draw( std::string( name ) + "draw" );
		g2t::Digest scalar( std::string( name ) + "skin/scalar" );
		g2t::Digest sse2( std::string( name ) + "skin/sse2" );
		g2t::Digest bones( std::string( name ) + "bones" );
		g2t::Digest boltDigest( std::string( name ) + "bolts" );
		g2t::projectedRadius = radius[lod];
		for ( int k = 0; k < 3; k++ ) {
			RenderFrame( kT0 + 1000 * lod + k * 40, draw, scalar, sse2 );
			EXPECT_EQ( 10u, g2t::drawSurfs.size() );	// 8 surfaces of the character, 2 of the prop
			g2t::HashBones( bones, G2() );
			g2t::HashBolts( boltDigest, G2() );
		}
		ExpectGolden( draw );
		ExpectGolden( scalar );
#if id386 || idx64
		ExpectGolden( sse2 );
#endif
		ExpectGolden( bones );
		ExpectGolden( boltDigest );
	}
}

// Shadows (cg_shadows 2, stencil, and 3, projected) add a second draw
// surface per surface; skins (the instance's, the entity's, the model's) and
// a custom shader change the shaders
TEST_F( Ghoul2Reference, RenderShadowsSkinsShader ) {
	g2t::SetEngineCvars( true );
	ASSERT_TRUE( g2t::SetupCharacter( &handle, kT0, &bolts ) );
	g2t::Digest draw( "render/variants/draw" );
	g2t::Digest scalar( "render/variants/skin/scalar" );
	g2t::Digest sse2( "render/variants/skin/sse2" );

	g2t::shadows.integer = 2;
	RenderFrame( kT0 + 10, draw, scalar, sse2 );
	EXPECT_EQ( 20u, g2t::drawSurfs.size() );
	g2t::shadows.integer = 3;
	RenderFrame( kT0 + 30, draw, scalar, sse2, 0, 0, RF_SHADOW_PLANE );
	EXPECT_EQ( 20u, g2t::drawSurfs.size() );
	g2t::shadows.integer = 1;

	std::vector<std::string> red, blue;
	red.push_back( "torso" );
	red.push_back( "skins/red_torso" );
	red.push_back( "head" );
	red.push_back( "skins/red_head" );
	blue.push_back( "blade" );
	blue.push_back( "skins/blue_blade" );
	const qhandle_t redSkin = g2t::RegisterSkin( "skins/red", red );
	const qhandle_t blueSkin = g2t::RegisterSkin( "skins/blue", blue );

	G2()[0].mCustomSkin = redSkin;		// model 0; the entity's skin for model 1
	RenderFrame( kT0 + 50, draw, scalar, sse2, 0, blueSkin );
	G2()[0].mCustomSkin = 0;
	G2()[0].mSkin = redSkin;
	RenderFrame( kT0 + 70, draw, scalar, sse2 );
	RenderFrame( kT0 + 90, draw, scalar, sse2, g2t::ShaderHandle( "custom/glow" ) );

	ExpectGolden( draw );
	ExpectGolden( scalar );
#if id386 || idx64
	ExpectGolden( sse2 );
#endif
}

// Two instances of the same model in one frame, one drawn after the other,
// that differ in surfaces (cloak and left leg off, the head replaced by its
// cap), skin, animation and, every other frame, LOD: what FE-3 caches per
// model and state (used bones, skin shaders) and FE-5 per surface must keep
// them apart, whichever comes first, in the same LOD or not
TEST_F( Ghoul2Reference, TwoInstancesOneFrame ) {
	g2t::SetEngineCvars( true );
	ASSERT_TRUE( g2t::SetupCharacter( &handle, kT0, &bolts ) );
	ASSERT_TRUE( g2t::CreateCharacter( &handle2 ) );
	ASSERT_TRUE( g2t::AnimateCharacter( handle2, kT0 - 270 ) );
	ASSERT_TRUE( g2t::AddCharacterBolts( handle2, &bolts2, false ) );
	ASSERT_TRUE( G2API_SetSurfaceOnOff( handle2, "cloak", G2SURFACEFLAG_OFF ) );
	ASSERT_TRUE( G2API_SetSurfaceOnOff( handle2, "l_leg", G2SURFACEFLAG_OFF | G2SURFACEFLAG_NODESCENDANTS ) );
	ASSERT_TRUE( G2API_SetSurfaceOnOff( handle2, "head", G2SURFACEFLAG_OFF ) );
	ASSERT_TRUE( G2API_SetSurfaceOnOff( handle2, "head_cap_torso_off", 0 ) );

	// a skin each, as every player has
	std::vector<std::string> blue, red;
	blue.push_back( "torso" );
	blue.push_back( "skins/blue_torso" );
	blue.push_back( "head" );
	blue.push_back( "skins/blue_head" );
	red.push_back( "torso" );
	red.push_back( "skins/red_torso" );
	red.push_back( "head_cap_torso_off" );
	red.push_back( "skins/red_cap" );
	CGhoul2Info_v &second = *G2API_GetGhoul2Model( handle2 );
	ASSERT_TRUE( G2API_SetSkin( &G2()[0], g2t::RegisterSkin( "skins/blue", blue ) ) );
	ASSERT_TRUE( G2API_SetSkin( &second[0], g2t::RegisterSkin( "skins/red", red ) ) );

	g2t::Digest bones( "instances/bones" );
	g2t::Digest boltDigest( "instances/bolts" );
	g2t::Digest world( "instances/world" );
	g2t::Digest draw( "instances/render/draw" );
	g2t::Digest scalar( "instances/render/skin/scalar" );
	g2t::Digest sse2( "instances/render/skin/sse2" );
	for ( int k = 0; k < 6; k++ ) {
		const int t = kT0 + 40 + 16 * k;
		if ( k % 3 != 2 ) {
			// the cgame asks both for a bolt first; on every third frame the
			// renderer builds both skeletons itself
			tr.refdef.time = t;
			BuildInstance( handle, bolts.rHand, t, &world );
			BuildInstance( handle2, bolts2.lHand, t, &world );
		}
		// the second in LOD 0 like the first (the same mesh surfaces) on
		// even frames, in LOD 1 on odd ones, and then drawn first
		ASSERT_TRUE( G2API_SetLodBias( &second[0], k & 1 ) );
		const g2handle_t order[2] = { ( k & 1 ) ? handle2 : handle, ( k & 1 ) ? handle : handle2 };
		RenderEntities( order, 2, t, draw, scalar, sse2 );
		// the first: 8 surfaces and the prop's 2; the second: 6 surfaces
		EXPECT_EQ( 16u, g2t::drawSurfs.size() );
		g2t::HashBones( bones, G2() );
		g2t::HashBones( bones, second );
		g2t::HashBolts( boltDigest, G2() );
		g2t::HashBolts( boltDigest, second );
	}
	ExpectGolden( bones );
	ExpectGolden( boltDigest );
	ExpectGolden( world );
	ExpectGolden( draw );
	ExpectGolden( scalar );
#if id386 || idx64
	ExpectGolden( sse2 );
#endif
}

// One instance in two views of the same frame (a mirror or a portal, a
// second scene), in LOD 0 in one and LOD 1 in the other: the first view
// builds the skeleton, the second reuses it, and the backend draws the
// surfaces of both views after the front end has added them all. What FE-3
// and FE-5 cache per instance and frame must keep the two LODs apart,
// whichever view comes first
TEST_F( Ghoul2Reference, OneInstanceTwoViews ) {
	g2t::SetEngineCvars( true );
	ASSERT_TRUE( g2t::SetupCharacter( &handle, kT0, &bolts ) );

	g2t::Digest bones( "views/bones" );
	g2t::Digest draw( "views/render/draw" );
	g2t::Digest scalar( "views/render/skin/scalar" );
	g2t::Digest sse2( "views/render/skin/sse2" );
	for ( int k = 0; k < 4; k++ ) {
		const int t = kT0 + 40 + 16 * k;
		if ( k == 2 ) {
			// the cgame asks for a bolt first: no view builds the skeleton
			tr.refdef.time = t;
			BuildThroughBolt( t );
		}
		// what ProjectRadius returns for LOD 0 and 1 (r_lodscale 5), LOD 1
		// first on odd frames
		const float radius[2] = { ( k & 1 ) ? 0.12f : 0.0f, ( k & 1 ) ? 0.0f : 0.12f };
		RenderViews( radius, 2, t, draw, scalar, sse2 );
		EXPECT_EQ( t, G2()[0].mSkelFrameNum );
		EXPECT_EQ( t, G2()[1].mSkelFrameNum );
		g2t::HashBones( bones, G2() );
	}
	ExpectGolden( bones );
	ExpectGolden( draw );
	ExpectGolden( scalar );
#if id386 || idx64
	ExpectGolden( sse2 );
#endif
}

// One skin shared by two models: the character and its prop (the entity's
// skin, then each model's own), then two instances of the character, one
// without the prop, in the same frame. The surfaces of the same index in
// the two models (hips and blade, head and hilt) take different shaders, and
// the surfaces the skin does not name the default shader: what FE-3 caches
// per skin must depend on the model too
TEST_F( Ghoul2Reference, SharedSkin ) {
	g2t::SetEngineCvars( true );
	ASSERT_TRUE( g2t::SetupCharacter( &handle, kT0, &bolts ) );
	ASSERT_TRUE( g2t::CreateCharacter( &handle2 ) );
	ASSERT_TRUE( g2t::AnimateCharacter( handle2, kT0 - 270 ) );

	static const char *const pairs[] = {
		"hips", "skins/shared_hips", "torso", "skins/shared_torso", "head", "skins/shared_head",
		"blade", "skins/shared_blade", "hilt", "skins/shared_hilt",
	};
	const qhandle_t shared = g2t::RegisterSkin( "skins/shared",
		std::vector<std::string>( pairs, pairs + sizeof( pairs ) / sizeof( pairs[0] ) ) );

	g2t::Digest draw( "sharedskin/render/draw" );
	g2t::Digest scalar( "sharedskin/render/skin/scalar" );
	g2t::Digest sse2( "sharedskin/render/skin/sse2" );
	RenderFrame( kT0 + 40, draw, scalar, sse2, 0, shared );
	EXPECT_EQ( 10u, g2t::drawSurfs.size() );
	ASSERT_TRUE( G2API_SetSkin( &G2()[0], shared ) );
	ASSERT_TRUE( G2API_SetSkin( &G2()[1], shared ) );
	RenderFrame( kT0 + 56, draw, scalar, sse2 );

	CGhoul2Info_v &second = *G2API_GetGhoul2Model( handle2 );
	ASSERT_TRUE( G2API_SetSkin( &second[0], shared ) );
	for ( int k = 0; k < 2; k++ ) {
		const g2handle_t order[2] = { k ? handle2 : handle, k ? handle : handle2 };
		RenderEntities( order, 2, kT0 + 72 + 16 * k, draw, scalar, sse2 );
		EXPECT_EQ( 18u, g2t::drawSurfs.size() );	// 8 surfaces and the prop's 2, then 8
	}
	ExpectGolden( draw );
	ExpectGolden( scalar );
#if id386 || idx64
	ExpectGolden( sse2 );
#endif
}

//
// collision (server): the collision skinning and the ray tests
//

TEST_F( Ghoul2Reference, Collision ) {
	ASSERT_TRUE( g2t::SetupCharacter( &handle, kT0, &bolts ) );
	g2t::Digest d( "collision" );
	const vec3_t torsoStart = { 80.0f, 8.0f, 50.0f }, torsoEnd = { -60.0f, 8.0f, 50.0f };
	const vec3_t armStart = { 18.0f, 60.0f, 46.0f }, armEnd = { 18.0f, -60.0f, 40.0f };
	for ( int useLod = 0; useLod < 2; useLod++ ) {
		EXPECT_GT( Collide( kT0 + 60, torsoStart, torsoEnd, useLod, 0.0f, d ), 0 );
		EXPECT_GT( Collide( kT0 + 333, armStart, armEnd, useLod, 0.0f, d ), 0 );
		EXPECT_GT( Collide( kT0 + 333, torsoStart, torsoEnd, useLod, 6.0f, d ), 0 );
	}
	ExpectGolden( d );
}

//
// FE-3 caches: what the Ghoul2 code keeps from one skeleton build or frame to
// the next (the used bone list and the bolt surfaces of a model, its
// decompressed animation frames, the skin surface of each of its surfaces,
// its model handle: see ghoul2_shared.h). Each scene changes what a cache
// depends on between two of its steps, and runs twice (BeginCachePass): its
// values must be the reference values, recorded on the code before the
// caches, and stay the same bits when every cache is emptied before each step.
//

// The animation frames a build decompresses: builds again at the same time,
// within one frame of the animation and across frames, back in time, around
// the end of a loop; a reversed animation, a paused one, a blend (four frames
// for each bone), new animations halfway
TEST_F( Ghoul2Reference, CacheFramesAndTime ) {
	static const int times[] = { 0, 0, 5, 16, 49, 50, 51, 120, 60, 60, 1960, 2016, 2033 };
	static const int blendTimes[] = { 2050, 2066, 2083, 2100, 2116, 2200, 2349, 2351, 2400, 3000 };
	static const int lastTimes[] = { 3000, 3016, 3033, 3100, 3150, 3151, 3300 };
	for ( int pass = 0; pass < 2; pass++ ) {
		BeginCachePass( pass );
		// a client: with the bone smoothing, every build counts, even one at the same time
		g2t::SetEngineCvars( true );
		ASSERT_TRUE( g2t::CreateCharacter( &handle ) );
		ASSERT_TRUE( G2API_SetBoneAnim( handle, 0, "model_root", 2, 40, BONE_ANIM_OVERRIDE_LOOP, 1.0f, kT0, -1, -1 ) );
		ASSERT_TRUE( G2API_SetBoneAnim( handle, 0, "lower_lumbar", 30, 10, BONE_ANIM_OVERRIDE_LOOP, -0.6f, kT0, -1, -1 ) );
		ASSERT_TRUE( G2API_SetBoneAnim( handle, 0, "lhumerus", 5, 25, BONE_ANIM_OVERRIDE_LOOP, 1.0f, kT0, -1, -1 ) );
		ASSERT_TRUE( G2API_PauseBoneAnim( &G2()[0], "lhumerus", kT0 + 70 ) );
		g2t::Digest bones( CacheDigestName( pass, "cache/frames/bones" ) );
		g2t::Digest draw( CacheDigestName( pass, "cache/frames/render/draw" ) );
		g2t::Digest scalar( CacheDigestName( pass, "cache/frames/render/skin/scalar" ) );
		g2t::Digest sse2( CacheDigestName( pass, "cache/frames/render/skin/sse2" ) );

		int step = 0;
		CacheBuilds( times, (int)ARRAY_LEN( times ), step, bones, draw, scalar, sse2 );
		// a new animation, blended with the old one for 300 ms
		ASSERT_TRUE( G2API_SetBoneAnim( handle, 0, "model_root", 25, 45, BONE_ANIM_OVERRIDE_FREEZE | BONE_ANIM_BLEND, 1.0f, kT0 + 2050, -1, 300 ) );
		CacheBuilds( blendTimes, (int)ARRAY_LEN( blendTimes ), step, bones, draw, scalar, sse2 );
		// the paused animation goes on, the torso blends into another loop
		ASSERT_TRUE( G2API_PauseBoneAnim( &G2()[0], "lhumerus", kT0 + 3000 ) );
		ASSERT_TRUE( G2API_SetBoneAnim( handle, 0, "lower_lumbar", 12, 30, BONE_ANIM_OVERRIDE_LOOP | BONE_ANIM_BLEND, 1.5f, kT0 + 3000, 14.5f, 150 ) );
		CacheBuilds( lastTimes, (int)ARRAY_LEN( lastTimes ), step, bones, draw, scalar, sse2 );

		CheckCacheDigest( pass, bones );
		CheckCacheDigest( pass, draw );
		CheckCacheDigest( pass, scalar );
#if id386 || idx64
		CheckCacheDigest( pass, sse2 );
#endif
	}
}

// The bone list a build looks the override of each bone up in: overrides
// added and changed, stopped (their entries freed, the list cut short) and
// their entries taken by other bones, animations started and stopped on
// bones of their own
TEST_F( Ghoul2Reference, CacheBoneOverrides ) {
	for ( int pass = 0; pass < 2; pass++ ) {
		BeginCachePass( pass );
		g2t::SetEngineCvars( true );
		ASSERT_TRUE( g2t::CreateCharacter( &handle ) );
		ASSERT_TRUE( g2t::AnimateCharacter( handle, kT0 ) );
		ASSERT_TRUE( g2t::AddCharacterBolts( handle, &bolts, false ) );
		g2t::Digest bones( CacheDigestName( pass, "cache/overrides/bones" ) );
		g2t::Digest boltDigest( CacheDigestName( pass, "cache/overrides/bolts" ) );
		g2t::Digest world( CacheDigestName( pass, "cache/overrides/world" ) );

		int t = kT0;
		for ( int k = 0; k < 8; k++ ) {
			switch ( k ) {
			case 1:
				// another bone replaced, with a blend time, and the head turned
				ASSERT_TRUE( G2API_SetBoneAngles( handle, 0, "lclavical", kNoAngles, BONE_ANGLES_REPLACE, POSITIVE_Z, NEGATIVE_Y, NEGATIVE_X, NULL, 100, t ) );
				ASSERT_TRUE( G2API_SetBoneAnglesMatrix( &G2()[0], "cranium", g2t::RotationMatrix( 0.9, 0.2, 0.1, -0.1 ), BONE_ANGLES_POSTMULT, NULL, 0, t ) );
				break;
			case 2:
				// angles stopped: their entries are freed
				ASSERT_TRUE( G2API_StopBoneAngles( &G2()[0], "cranium" ) );
				ASSERT_TRUE( G2API_StopBoneAngles( &G2()[0], "rhumerus" ) );
				break;
			case 3:
				// animations of bones of their own take the freed entries
				ASSERT_TRUE( G2API_SetBoneAnim( handle, 0, "rradius", 5, 20, BONE_ANIM_OVERRIDE_LOOP, 1.0f, t, -1, -1 ) );
				ASSERT_TRUE( G2API_SetBoneAnim( handle, 0, "ltibia", 30, 40, BONE_ANIM_OVERRIDE_FREEZE, 2.0f, t, -1, -1 ) );
				break;
			case 5:
				// the torso animation stopped, the root premultiplied by another matrix
				ASSERT_TRUE( G2API_StopBoneAnim( &G2()[0], "lower_lumbar" ) );
				ASSERT_TRUE( G2API_SetBoneAnglesMatrix( &G2()[0], "model_root", g2t::RotationMatrix( 0.98, 0.0, 0.15, 0.0 ), BONE_ANGLES_PREMULT, NULL, 0, t ) );
				break;
			case 6:
				// the last entry freed: the list is cut short
				ASSERT_TRUE( G2API_StopBoneAngles( &G2()[0], "lclavical" ) );
				ASSERT_TRUE( G2API_StopBoneAnim( &G2()[0], "ltibia" ) );
				break;
			}
			tr.refdef.time = t;
			BuildThroughBolt( t, &world );
			g2t::HashBones( bones, G2() );
			g2t::HashBolts( boltDigest, G2() );
			t += 16 + 9 * k;
		}

		CheckCacheDigest( pass, bones );
		CheckCacheDigest( pass, boltDigest );
		CheckCacheDigest( pass, world );
	}
}

// The used bone list and the bolt surfaces of a model, each change followed
// by a build through a bolt (G2_ConstructGhoulSkeleton) and a frame at
// another time (R_AddGhoulSurfaces): surfaces turned off, then on again with
// the same number of overrides (a branch with a tag surface under it, a leg
// whose last bones only it uses), a bolt freed and its entry taken by another
// one, bolts added, the root surface of the attached prop moved (nothing
// else changes), the model not drawn (GHOUL2_NORENDER) but its bolts still
// made, the root of the character moved and moved back
TEST_F( Ghoul2Reference, CacheSurfacesAndBolts ) {
	for ( int pass = 0; pass < 2; pass++ ) {
		BeginCachePass( pass );
		g2t::SetEngineCvars( true );
		ASSERT_TRUE( g2t::CreateCharacter( &handle ) );
		ASSERT_TRUE( g2t::AnimateCharacter( handle, kT0 ) );
		// no bolt on a generated surface: see SurfaceOverridesAndRoot
		ASSERT_TRUE( g2t::AddCharacterBolts( handle, &bolts, false ) );
		ASSERT_TRUE( g2t::AttachProp( handle, kT0, &bolts ) );
		g2t::Digest bones( CacheDigestName( pass, "cache/surfaces/bones" ) );
		g2t::Digest boltDigest( CacheDigestName( pass, "cache/surfaces/bolts" ) );
		g2t::Digest world( CacheDigestName( pass, "cache/surfaces/world" ) );
		g2t::Digest draw( CacheDigestName( pass, "cache/surfaces/render/draw" ) );
		g2t::Digest scalar( CacheDigestName( pass, "cache/surfaces/render/skin/scalar" ) );
		g2t::Digest sse2( CacheDigestName( pass, "cache/surfaces/render/skin/sse2" ) );

		for ( int k = 0; k < 12; k++ ) {
			const int t = kT0 + 30 * k;
			switch ( k ) {
			case 1:
				// the right arm cut, and its hand with it
				ASSERT_TRUE( G2API_SetSurfaceOnOff( handle, "r_arm", G2SURFACEFLAG_OFF | G2SURFACEFLAG_NODESCENDANTS ) );
				break;
			case 2:
				// back: as many overrides, the hand in the walk again
				ASSERT_TRUE( G2API_SetSurfaceOnOff( handle, "r_arm", 0 ) );
				break;
			case 3:
				// the cloak (it uses most bones) and the left leg off: the two last
				// bones of the leg are used by no surface
				ASSERT_TRUE( G2API_SetSurfaceOnOff( handle, "cloak", G2SURFACEFLAG_OFF ) );
				ASSERT_TRUE( G2API_SetSurfaceOnOff( handle, "l_leg", G2SURFACEFLAG_OFF | G2SURFACEFLAG_NODESCENDANTS ) );
				break;
			case 4:
				// the leg back: as many overrides, its bones used again
				ASSERT_TRUE( G2API_SetSurfaceOnOff( handle, "l_leg", 0 ) );
				break;
			case 5:
				// the bolt on the left hand freed, its entry taken by a bolt on the
				// bone of the hand: as many bolts
				ASSERT_TRUE( G2API_RemoveBolt( &G2()[0], bolts.lHand ) );
				ASSERT_EQ( bolts.lHand, G2API_AddBolt( handle, 0, "lhand" ) );
				break;
			case 6:
				// and the left hand bolted again, in a new entry
				bolts.lHand = G2API_AddBolt( handle, 0, "*l_hand" );
				ASSERT_GE( bolts.lHand, 0 );
				break;
			case 7:
				// the root of the prop moved to its hilt: its blade, its tip bone
				// and its tag surface are out (and the bolt on the tag goes)
				ASSERT_TRUE( G2API_SetRootSurface( handle, 1, "hilt" ) );
				break;
			case 8:
				ASSERT_TRUE( G2API_SetGhoul2ModelFlags( &G2()[0], GHOUL2_NORENDER ) );
				break;
			case 9:
				// the torso as the root: it drops the overrides and bolts out of it
				ASSERT_TRUE( G2API_SetRootSurface( handle, 0, "torso" ) );
				break;
			case 10:
				// the whole body again
				ASSERT_TRUE( G2API_SetGhoul2ModelFlags( &G2()[0], 0 ) );
				ASSERT_TRUE( G2API_SetRootSurface( handle, 0, "hips" ) );
				ASSERT_TRUE( G2API_SetSurfaceOnOff( handle, "head", G2SURFACEFLAG_OFF ) );
				ASSERT_TRUE( G2API_SetSurfaceOnOff( handle, "head_cap_torso_off", 0 ) );
				break;
			}
			tr.refdef.time = t;
			BuildThroughBolt( t, &world );
			g2t::HashBones( bones, G2() );
			g2t::HashBolts( boltDigest, G2() );
			RenderFrame( t + 10, draw, scalar, sse2 );
			g2t::HashBones( bones, G2() );
			g2t::HashBolts( boltDigest, G2() );
		}

		CheckCacheDigest( pass, bones );
		CheckCacheDigest( pass, boltDigest );
		CheckCacheDigest( pass, world );
		CheckCacheDigest( pass, draw );
		CheckCacheDigest( pass, scalar );
#if id386 || idx64
		CheckCacheDigest( pass, sse2 );
#endif
	}
}

// The skin surfaces and the caches of a model when its skin or its model
// changes: the skin of a model (its own, the entity's, one with the same
// surface names but other shaders, one registered later, back to the first),
// a custom shader; the model of a slot replaced by one with as many bones
// (other frames), then by one with fewer, a model copied from another
// instance
TEST_F( Ghoul2Reference, CacheModelsAndSkins ) {
	for ( int pass = 0; pass < 2; pass++ ) {
		BeginCachePass( pass );
		g2t::SetEngineCvars( true );
		ASSERT_TRUE( g2t::SetupCharacter( &handle, kT0, &bolts ) );
		std::vector<std::string> red, blue, red2;
		red.push_back( "torso" );	red.push_back( "skins/red_torso" );
		red.push_back( "head" );	red.push_back( "skins/red_head" );
		red.push_back( "blade" );	red.push_back( "skins/red_blade" );
		blue.push_back( "hips" );	blue.push_back( "skins/blue_hips" );
		blue.push_back( "blade" );	blue.push_back( "skins/blue_blade" );
		blue.push_back( "torso" );	blue.push_back( "skins/blue_torso" );
		red2.push_back( "torso" );	red2.push_back( "skins/red2_torso" );
		red2.push_back( "head" );	red2.push_back( "skins/red2_head" );
		red2.push_back( "blade" );	red2.push_back( "skins/red2_blade" );
		const qhandle_t redSkin = g2t::RegisterSkin( "skins/red", red );
		const qhandle_t blueSkin = g2t::RegisterSkin( "skins/blue", blue );
		const qhandle_t red2Skin = g2t::RegisterSkin( "skins/red2", red2 );
		g2t::Digest bones( CacheDigestName( pass, "cache/models/bones" ) );
		g2t::Digest draw( CacheDigestName( pass, "cache/models/render/draw" ) );
		g2t::Digest scalar( CacheDigestName( pass, "cache/models/render/skin/scalar" ) );
		g2t::Digest sse2( CacheDigestName( pass, "cache/models/render/skin/sse2" ) );

		for ( int k = 0; k < 11; k++ ) {
			const int t = kT0 + 30 * k;
			qhandle_t entityShader = 0, entitySkin = 0;
			switch ( k ) {
			case 1:
				ASSERT_TRUE( G2API_SetSkin( &G2()[0], redSkin ) );
				break;
			case 2:
				// the prop, which has no skin of its own, takes the entity's
				entitySkin = blueSkin;
				break;
			case 3:
				ASSERT_TRUE( G2API_SetSkin( &G2()[0], red2Skin ) );
				entitySkin = blueSkin;
				break;
			case 4:
				ASSERT_TRUE( G2API_SetSkin( &G2()[0], redSkin ) );
				break;
			case 5:
				entityShader = g2t::ShaderHandle( "custom/glow" );
				break;
			case 6: {
				// a skin registered now
				std::vector<std::string> green;
				green.push_back( "hips" );	green.push_back( "skins/green_hips" );
				green.push_back( "cloak" );	green.push_back( "skins/green_cloak" );
				ASSERT_TRUE( G2API_SetSkin( &G2()[0], g2t::RegisterSkin( "skins/green", green ) ) );
				break;
			}
			case 7:
				// the first slot freed and taken by the second character: as many
				// bones and surfaces, other frames (the prop now hangs on a bolt
				// the new model does not have)
				ASSERT_TRUE( G2API_RemoveGhoul2Model( &handle, 0 ) );
				ASSERT_EQ( 0, G2API_InitGhoul2Model( &handle, g2t::kChar2GLM, 3 ) );
				ASSERT_TRUE( G2API_SetBoneAnim( handle, 0, "model_root", 4, 30, BONE_ANIM_OVERRIDE_LOOP, 1.0f, t, -1, -1 ) );
				ASSERT_TRUE( G2API_SetSkin( &G2()[0], blueSkin ) );
				ASSERT_GE( G2API_AddBolt( handle, 0, "*r_hand" ), 0 );
				break;
			case 8:
				// then by the prop: fewer bones
				ASSERT_TRUE( G2API_RemoveGhoul2Model( &handle, 0 ) );
				ASSERT_EQ( 0, G2API_InitGhoul2Model( &handle, g2t::kPropGLM, 4 ) );
				ASSERT_TRUE( G2API_SetBoneAnim( handle, 0, "prop_root", 0, 7, BONE_ANIM_OVERRIDE_LOOP, 0.5f, t, -1, -1 ) );
				break;
			case 9:
				// the second slot gets a copy of the model of another instance
				ASSERT_TRUE( g2t::CreateCharacter( &handle2 ) );
				ASSERT_TRUE( g2t::AnimateCharacter( handle2, t - 500 ) );
				G2API_CopySpecificG2Model( handle2, 0, handle, 1 );
				break;
			}
			if ( !( k & 1 ) ) {
				tr.refdef.time = t;
				BuildSkeleton( t );
			}
			RenderFrame( t + 8, draw, scalar, sse2, entityShader, entitySkin );
			g2t::HashBones( bones, G2() );
		}

		CheckCacheDigest( pass, bones );
		CheckCacheDigest( pass, draw );
		CheckCacheDigest( pass, scalar );
#if id386 || idx64
		CheckCacheDigest( pass, sse2 );
#endif
	}
}

// A slot whose two skeleton builds see other models: R_AddGhoulSurfaces
// takes the model of the slot from mModel, G2_ConstructGhoulSkeleton from its
// file name, so the two disagree when mModel no longer is the model of the
// file (here set by hand). Builds through each in turn, first with another
// mesh on the same skeleton (other used bones, a surface of another name),
// then with another animation on a skeleton of as many bones; with a skin
// that names both the cloak and the cape
TEST_F( Ghoul2Reference, CacheModelKeys ) {
	for ( int pass = 0; pass < 2; pass++ ) {
		BeginCachePass( pass );
		g2t::SetEngineCvars( true );
		ASSERT_TRUE( g2t::CreateCharacter( &handle ) );
		ASSERT_TRUE( g2t::AnimateCharacter( handle, kT0 ) );
		ASSERT_TRUE( g2t::AddCharacterBolts( handle, &bolts, false ) );
		std::vector<std::string> skin;
		skin.push_back( "cloak" );	skin.push_back( "skins/key_cloak" );
		skin.push_back( "cape" );	skin.push_back( "skins/key_cape" );
		skin.push_back( "torso" );	skin.push_back( "skins/key_torso" );
		ASSERT_TRUE( G2API_SetSkin( &G2()[0], g2t::RegisterSkin( "skins/key", skin ) ) );
		const qhandle_t mesh3 = RE_RegisterModel( g2t::kChar3GLM );
		const qhandle_t char2 = RE_RegisterModel( g2t::kChar2GLM );
		ASSERT_NE( 0, mesh3 );
		ASSERT_NE( 0, char2 );
		g2t::Digest bones( CacheDigestName( pass, "cache/modelkeys/bones" ) );
		g2t::Digest boltDigest( CacheDigestName( pass, "cache/modelkeys/bolts" ) );
		g2t::Digest draw( CacheDigestName( pass, "cache/modelkeys/render/draw" ) );
		g2t::Digest scalar( CacheDigestName( pass, "cache/modelkeys/render/skin/scalar" ) );
		g2t::Digest sse2( CacheDigestName( pass, "cache/modelkeys/render/skin/sse2" ) );

		for ( int k = 0; k < 10; k++ ) {
			const int t = kT0 + 16 * k;
			if ( k == 1 ) {
				G2()[0].mModel = mesh3;
			} else if ( k == 6 ) {
				G2()[0].mModel = char2;
			}
			if ( k & 1 ) {
				RenderFrame( t, draw, scalar, sse2 );
			} else {
				tr.refdef.time = t;
				BuildSkeleton( t );
			}
			g2t::HashBones( bones, G2() );
			g2t::HashBolts( boltDigest, G2() );
		}

		CheckCacheDigest( pass, bones );
		CheckCacheDigest( pass, boltDigest );
		CheckCacheDigest( pass, draw );
		CheckCacheDigest( pass, scalar );
#if id386 || idx64
		CheckCacheDigest( pass, sse2 );
#endif
	}
}

// The model registry started over (a vid_restart) while an instance lives
// on, as the server's do on a listen server: its models are registered
// again, after others this time (other handles), when its skeleton is built
// or a bone of it is set
TEST_F( Ghoul2Reference, CacheModelRegistryRestart ) {
	for ( int pass = 0; pass < 2; pass++ ) {
		BeginCachePass( pass );
		g2t::SetEngineCvars( true );
		ASSERT_TRUE( g2t::SetupCharacter( &handle, kT0, &bolts ) );
		g2t::Digest bones( CacheDigestName( pass, "cache/registry/bones" ) );
		g2t::Digest boltDigest( CacheDigestName( pass, "cache/registry/bolts" ) );
		g2t::Digest world( CacheDigestName( pass, "cache/registry/world" ) );

		for ( int k = 0; k < 7; k++ ) {
			const int t = kT0 + 25 * k;
			if ( k == 2 || k == 5 ) {
				g2t::RestartModelRegistry();
				ASSERT_NE( 0, RE_RegisterModel( k == 2 ? g2t::kPropGLM : g2t::kChar2GLM ) );
			} else if ( k == 3 ) {
				CacheStep();
				ASSERT_TRUE( G2API_SetBoneAngles( handle, 0, "cervical", kNoAngles, BONE_ANGLES_POSTMULT, POSITIVE_X, NEGATIVE_Y, NEGATIVE_Z, NULL, 0, t ) );
			}
			tr.refdef.time = t;
			BuildThroughBolt( t, &world );
			g2t::HashBones( bones, G2() );
			g2t::HashBolts( boltDigest, G2() );
		}

		CheckCacheDigest( pass, bones );
		CheckCacheDigest( pass, boltDigest );
		CheckCacheDigest( pass, world );
	}
}

// Two instances of one model, the second a copy of the first (made after the
// first has its caches, it starts with none): built in turn at the same
// times, changed one after the other (surfaces, skin, animation), drawn in
// the same frames, each first in turn
TEST_F( Ghoul2Reference, CacheCopiedInstance ) {
	for ( int pass = 0; pass < 2; pass++ ) {
		BeginCachePass( pass );
		g2t::SetEngineCvars( true );
		ASSERT_TRUE( g2t::SetupCharacter( &handle, kT0, &bolts ) );
		for ( int k = 0; k < 3; k++ ) {
			tr.refdef.time = kT0 + 16 * k;
			BuildThroughBolt( kT0 + 16 * k );
		}
		G2API_DuplicateGhoul2Instance( handle, &handle2 );
		ASSERT_NE( 0, handle2 );
		CGhoul2Info_v &second = *G2API_GetGhoul2Model( handle2 );
		std::vector<std::string> red, blue;
		red.push_back( "torso" );	red.push_back( "skins/red_torso" );
		red.push_back( "cloak" );	red.push_back( "skins/red_cloak" );
		blue.push_back( "torso" );	blue.push_back( "skins/blue_torso" );
		blue.push_back( "hips" );	blue.push_back( "skins/blue_hips" );
		ASSERT_TRUE( G2API_SetSurfaceOnOff( handle2, "cloak", G2SURFACEFLAG_OFF ) );
		ASSERT_TRUE( G2API_SetBoneAnim( handle2, 0, "model_root", 20, 46, BONE_ANIM_OVERRIDE_LOOP, 0.7f, kT0 + 40, -1, -1 ) );
		ASSERT_TRUE( G2API_SetSkin( &second[0], g2t::RegisterSkin( "skins/red", red ) ) );
		const qhandle_t blueSkin = g2t::RegisterSkin( "skins/blue", blue );
		g2t::Digest bones( CacheDigestName( pass, "cache/copy/bones" ) );
		g2t::Digest boltDigest( CacheDigestName( pass, "cache/copy/bolts" ) );
		g2t::Digest draw( CacheDigestName( pass, "cache/copy/render/draw" ) );
		g2t::Digest scalar( CacheDigestName( pass, "cache/copy/render/skin/scalar" ) );
		g2t::Digest sse2( CacheDigestName( pass, "cache/copy/render/skin/sse2" ) );

		for ( int k = 0; k < 8; k++ ) {
			const int t = kT0 + 48 + 16 * k;
			if ( k == 4 ) {
				// the first one changes now
				ASSERT_TRUE( G2API_SetSurfaceOnOff( handle, "l_arm", G2SURFACEFLAG_OFF | G2SURFACEFLAG_NODESCENDANTS ) );
				ASSERT_TRUE( G2API_SetSkin( &G2()[0], blueSkin ) );
				ASSERT_TRUE( G2API_SetBoneAnim( handle, 0, "lower_lumbar", 20, 40, BONE_ANIM_OVERRIDE_LOOP | BONE_ANIM_BLEND, 1.0f, t, -1, 100 ) );
			}
			if ( !( k & 1 ) ) {
				tr.refdef.time = t;
				BuildInstance( handle, bolts.rHand, t, NULL );
				BuildInstance( handle2, bolts.rHand, t, NULL );
			}
			const g2handle_t order[2] = { ( k & 1 ) ? handle2 : handle, ( k & 1 ) ? handle : handle2 };
			RenderEntities( order, 2, t, draw, scalar, sse2 );
			g2t::HashBones( bones, G2() );
			g2t::HashBones( bones, second );
			g2t::HashBolts( boltDigest, G2() );
			g2t::HashBolts( boltDigest, second );
		}

		CheckCacheDigest( pass, bones );
		CheckCacheDigest( pass, boltDigest );
		CheckCacheDigest( pass, draw );
		CheckCacheDigest( pass, scalar );
#if id386 || idx64
		CheckCacheDigest( pass, sse2 );
#endif
	}
}

// Two instances seen in several views of one frame (a mirror, a portal): the
// skeletons built in the first view, the others drawing them again at the
// same time in another LOD, with another skin for the models without one of
// their own, or a custom shader; the views in another order each frame
TEST_F( Ghoul2Reference, CacheTwoViews ) {
	for ( int pass = 0; pass < 2; pass++ ) {
		BeginCachePass( pass );
		g2t::SetEngineCvars( true );
		ASSERT_TRUE( g2t::SetupCharacter( &handle, kT0, &bolts ) );
		ASSERT_TRUE( g2t::CreateCharacter( &handle2 ) );
		ASSERT_TRUE( g2t::AnimateCharacter( handle2, kT0 - 90 ) );
		ASSERT_TRUE( g2t::AddCharacterBolts( handle2, &bolts2, false ) );
		ASSERT_TRUE( G2API_SetSurfaceOnOff( handle2, "cloak", G2SURFACEFLAG_OFF ) );
		std::vector<std::string> red, blue;
		red.push_back( "torso" );	red.push_back( "skins/red_torso" );
		red.push_back( "head" );	red.push_back( "skins/red_head" );
		blue.push_back( "torso" );	blue.push_back( "skins/blue_torso" );
		blue.push_back( "blade" );	blue.push_back( "skins/blue_blade" );
		blue.push_back( "hips" );	blue.push_back( "skins/blue_hips" );
		ASSERT_TRUE( G2API_SetSkin( &G2()[0], g2t::RegisterSkin( "skins/red", red ) ) );
		const qhandle_t blueSkin = g2t::RegisterSkin( "skins/blue", blue );
		const qhandle_t mirrorShader = g2t::ShaderHandle( "custom/mirror" );
		g2t::Digest bones( CacheDigestName( pass, "cache/views/bones" ) );
		g2t::Digest boltDigest( CacheDigestName( pass, "cache/views/bolts" ) );
		g2t::Digest draw( CacheDigestName( pass, "cache/views/render/draw" ) );
		g2t::Digest scalar( CacheDigestName( pass, "cache/views/render/skin/scalar" ) );
		g2t::Digest sse2( CacheDigestName( pass, "cache/views/render/skin/sse2" ) );

		// LOD 0; LOD 2 and the entities' skin; LOD 1 and a custom shader
		const View views[3] = {
			{ 0.0f, 0, 0 },
			{ 0.04f, 0, blueSkin },
			{ 0.12f, mirrorShader, 0 },
		};
		const g2handle_t both[2] = { handle, handle2 };
		for ( int k = 0; k < 6; k++ ) {
			const View order[3] = { views[k % 3], views[( k + 1 ) % 3], views[( k + 2 ) % 3] };
			RenderViews( both, 2, kT0 + 16 * k, order, 3, draw, scalar, sse2 );
			g2t::HashBones( bones, G2() );
			g2t::HashBones( bones, *G2API_GetGhoul2Model( handle2 ) );
			g2t::HashBolts( boltDigest, G2() );
			g2t::HashBolts( boltDigest, *G2API_GetGhoul2Model( handle2 ) );
		}

		CheckCacheDigest( pass, bones );
		CheckCacheDigest( pass, boltDigest );
		CheckCacheDigest( pass, draw );
		CheckCacheDigest( pass, scalar );
#if id386 || idx64
		CheckCacheDigest( pass, sse2 );
#endif
	}
}

//
// Kyle, from the retail assets0.pk3 when there is one (read only, never
// copied): the same checks on a real player model. Its reference values
// hold for the original JK2 files, which the first check recognizes; other
// files skip the test.
//

class Ghoul2Retail : public Ghoul2Reference {
protected:
	void SetUp() {
		Ghoul2Reference::SetUp();
		std::string reason;
		if ( !Load( &reason ) ) {
			GTEST_SKIP() << reason;
		}
	}

	static bool Load( std::string *reason ) {
		static int state = 0;	// 0 not tried, 1 loaded, -1 unavailable
		static std::string why;
		if ( state == 0 ) {
			state = -1;
			const std::string base = g2t::FindRetailBase( g2t::ProgramPath().c_str() );
			std::vector<std::string> names;
			names.push_back( g2t::kKyleGLM );
			names.push_back( g2t::kHumanoidGLA );
			if ( base.empty() ) {
				why = "no retail assets0.pk3 (set JK2MV_TEST_BASE to the folder that holds it)";
			} else if ( !g2t::LoadFromPk3( base + "/assets0.pk3", names ) ) {
				why = "the Kyle model is not in " + base + "/assets0.pk3";
			} else if ( !IsReferenceFile( g2t::kKyleGLM ) || !IsReferenceFile( g2t::kHumanoidGLA ) ) {
				why = "not the original JK2 files, the reference values do not apply";
			} else {
				state = 1;
			}
		}
		*reason = why;
		return state == 1;
	}

	static bool IsReferenceFile( const char *name ) {
		g2t::Digest d( std::string( "retail/files/" ) + name );
		HashFile( d, name );
		if ( PrintGoldens() ) {
			printf( "\t{ \"%s\", 0x%016llxULL },\n", d.Name().c_str(), (unsigned long long)d.Value() );
		}
		const Golden *g = FindGolden( d.Name() );
		return !g || g->value == d.Value();	// no value yet: recording
	}
};

TEST_F( Ghoul2Retail, KyleSkeletonAndBolts ) {
	ASSERT_TRUE( g2t::SetupKyle( &handle, kT0, &bolts ) );
	g2t::Digest bones( "retail/bones" );
	g2t::Digest boltDigest( "retail/bolts" );
	g2t::Digest world( "retail/world" );
	for ( int k = 0; k < 8; k++ ) {
		BuildThroughBolt( kT0 + k * 61, &world );
		g2t::HashBones( bones, G2() );
		g2t::HashBolts( boltDigest, G2() );
	}
	ExpectGolden( bones );
	ExpectGolden( boltDigest );
	ExpectGolden( world );
}

TEST_F( Ghoul2Retail, KyleRenderLods ) {
	g2t::SetEngineCvars( true );
	ASSERT_TRUE( g2t::SetupKyle( &handle, kT0, &bolts ) );
	ASSERT_EQ( 4, g2t::ModelByName( g2t::kKyleGLM )->numLods );

	// ProjectRadius values that pick LOD 0 to 3 (r_lodscale 5, 4 LODs)
	static const float radius[4] = { 0.0f, 0.12f, 0.06f, 0.02f };
	for ( int lod = 0; lod < 4; lod++ ) {
		char name[64];
		Com_sprintf( name, sizeof( name ), "retail/render/lod%d/", lod );
		g2t::Digest draw( std::string( name ) + "draw" );
		g2t::Digest scalar( std::string( name ) + "skin/scalar" );
		g2t::Digest sse2( std::string( name ) + "skin/sse2" );
		g2t::Digest bones( std::string( name ) + "bones" );
		g2t::Digest boltDigest( std::string( name ) + "bolts" );
		g2t::projectedRadius = radius[lod];
		for ( int k = 0; k < 3; k++ ) {
			RenderFrame( kT0 + 1000 * lod + k * 33, draw, scalar, sse2 );
			g2t::HashBones( bones, G2() );
			g2t::HashBolts( boltDigest, G2() );
		}
		ExpectGolden( draw );
		ExpectGolden( scalar );
#if id386 || idx64
		ExpectGolden( sse2 );
#endif
		ExpectGolden( bones );
		ExpectGolden( boltDigest );
	}
}

TEST_F( Ghoul2Retail, KyleCollision ) {
	ASSERT_TRUE( g2t::SetupKyle( &handle, kT0, &bolts ) );
	g2t::Digest d( "retail/collision" );
	// the model origin is at the waist
	const vec3_t chestStart = { 80.0f, 8.0f, 20.0f }, chestEnd = { -60.0f, 8.0f, 20.0f };
	const vec3_t hipsStart = { 19.0f, 60.0f, 2.0f }, hipsEnd = { 19.0f, -60.0f, 2.0f };
	for ( int useLod = 0; useLod < 2; useLod++ ) {
		EXPECT_GT( Collide( kT0 + 75, chestStart, chestEnd, useLod, 0.0f, d ), 0 );
		EXPECT_GT( Collide( kT0 + 75, hipsStart, hipsEnd, useLod, 0.0f, d ), 0 );
		EXPECT_GT( Collide( kT0 + 75, chestStart, chestEnd, useLod, 6.0f, d ), 0 );
	}
	ExpectGolden( d );
}

} // namespace

int main( int argc, char **argv ) {
	g2t::SetProgramPath( argc > 0 ? argv[0] : "" );
	::testing::InitGoogleTest( &argc, argv );
	return RUN_ALL_TESTS();
}
