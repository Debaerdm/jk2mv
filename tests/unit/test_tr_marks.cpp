// R_MarkFragments (tr_marks.cpp) projects blob shadows, saber marks and bullet
// holes on the world. It skips the triangles that are entirely behind one of
// the planes of the projection; the result has to stay what the plain
// algorithm returns, bit for bit: same fragments, same points, same order.

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <deque>
#include <vector>

#include "renderer/tr_local.h"

namespace {

typedef std::vector<char> Bytes;

struct Result {
	int				fragments;
	int				points;
	markFragment_t	fragment[384];
	vec3_t			point[2048];
};

// The algorithm before the quick rejects: every triangle of every surface in
// the touched leafs has its normal checked and is chopped by every plane.
class Reference {
public:
	Reference( int numPoints, const vec3_t *points, const vec3_t projection, int maxPoints, int maxFragments )
		: maxPoints_( maxPoints ), maxFragments_( maxFragments ), full_( false ) {
		vec3_t	v1, v2, temp;

		memset( &r, 0, sizeof( r ) );
		VectorNormalize2( projection, dir_ );
		ClearBounds( mins_, maxs_ );
		for ( int i = 0; i < numPoints; i++ ) {
			AddPointToBounds( points[i], mins_, maxs_ );
			VectorAdd( points[i], projection, temp );
			AddPointToBounds( temp, mins_, maxs_ );
			VectorMA( points[i], -20, dir_, temp );
			AddPointToBounds( temp, mins_, maxs_ );
		}
		for ( int i = 0; i < numPoints; i++ ) {
			VectorSubtract( points[( i + 1 ) % numPoints], points[i], v1 );
			VectorAdd( points[i], projection, v2 );
			VectorSubtract( points[i], v2, v2 );
			CrossProduct( v1, v2, normals_[i] );
			VectorNormalizeFast( normals_[i] );
			dists_[i] = DotProduct( normals_[i], points[i] );
		}
		VectorCopy( dir_, normals_[numPoints] );
		dists_[numPoints] = DotProduct( normals_[numPoints], points[0] ) - 32;
		VectorCopy( dir_, normals_[numPoints + 1] );
		VectorInverse( normals_[numPoints + 1] );
		dists_[numPoints + 1] = DotProduct( normals_[numPoints + 1], points[0] ) - 20;
		numPlanes_ = numPoints + 2;

		CollectLeafs( tr.world->nodes );
		for ( size_t i = 0; i < list_.size() && !full_; i++ ) {
			AddSurface( list_[i] );
		}
	}

	Result	r;

private:
	void CollectLeafs( mnode_t *node ) {
		if ( node->contents == -1 ) {
			const int s = BoxOnPlaneSide( mins_, maxs_, node->plane );
			if ( s != 2 ) CollectLeafs( node->children[0] );
			if ( s != 1 ) CollectLeafs( node->children[1] );
			return;
		}
		for ( int i = 0; i < node->nummarksurfaces && list_.size() < 64; i++ ) {
			msurface_t	*surf = node->firstmarksurface[i];
			bool		take = false;

			if ( ( surf->shader->surfaceFlags & ( SURF_NOIMPACT | SURF_NOMARKS ) ) || ( surf->shader->contentFlags & CONTENTS_FOG ) ) {
				take = false;
			} else if ( *surf->data == SF_FACE ) {
				cplane_t *plane = &( (srfSurfaceFace_t *)surf->data )->plane;
				const int s = BoxOnPlaneSide( mins_, maxs_, plane );
				take = s == 3 && DotProduct( plane->normal, dir_ ) <= -0.5f;
			} else {
				take = *surf->data == SF_GRID;
			}
			for ( size_t j = 0; j < list_.size(); j++ ) {
				take = take && list_[j] != surf->data;
			}
			if ( take ) list_.push_back( surf->data );
		}
	}

	void AddSurface( surfaceType_t *data ) {
		if ( *data == SF_GRID ) {
			const srfGridMesh_t *grid = (srfGridMesh_t *)data;
			for ( int m = 0; m < grid->height - 1; m++ ) {
				for ( int n = 0; n < grid->width - 1; n++ ) {
					const drawVert_t *dv = grid->verts + m * grid->width + n;
					AddGridTriangle( dv[0].xyz, dv[grid->width].xyz, dv[1].xyz, -0.1f );
					AddGridTriangle( dv[1].xyz, dv[grid->width].xyz, dv[grid->width + 1].xyz, -0.05f );
				}
			}
		} else {
			const srfSurfaceFace_t *face = (srfSurfaceFace_t *)data;
			const int *indexes = (const int *)( (const byte *)face + face->ofsIndices );
			for ( int k = 0; k < face->numIndices; k += 3 ) {
				AddTriangle( face->points[0] + VERTEXSIZE * indexes[k], face->points[0] + VERTEXSIZE * indexes[k + 1],
					face->points[0] + VERTEXSIZE * indexes[k + 2] );
			}
		}
	}

	void AddGridTriangle( const float *a, const float *b, const float *c, float maxDot ) {
		vec3_t	v1, v2, normal;

		VectorSubtract( a, b, v1 );
		VectorSubtract( c, b, v2 );
		CrossProduct( v1, v2, normal );
		VectorNormalizeFast( normal );
		if ( DotProduct( normal, dir_ ) < maxDot ) AddTriangle( a, b, c );
	}

	void AddTriangle( const float *a, const float *b, const float *c ) {
		vec3_t	poly[2][MAX_POLY];
		int		count = 3, in = 0;

		if ( full_ || r.fragments + 1 > maxFragments_ ) {
			full_ = true;
			return;
		}
		VectorCopy( a, poly[0][0] );
		VectorCopy( b, poly[0][1] );
		VectorCopy( c, poly[0][2] );
		for ( int i = 0; i < numPlanes_ && count; i++, in ^= 1 ) {
			count = Chop( count, poly[in], poly[!in], normals_[i], dists_[i] );
		}
		if ( !count || r.points + count > maxPoints_ ) return;
		r.fragment[r.fragments].firstPoint = r.points;
		r.fragment[r.fragments].numPoints = count;
		memcpy( r.point[r.points], poly[in], count * sizeof( vec3_t ) );
		r.points += count;
		r.fragments++;
	}

	static int Chop( int count, const vec3_t *in, vec3_t *out, const vec3_t normal, float dist ) {
		float	d[MAX_POLY + 1];
		int		front = 0, back = 0, n = 0;

		if ( count >= MAX_POLY - 2 ) return 0;
		for ( int i = 0; i < count; i++ ) {
			d[i] = DotProduct( in[i], normal );
			d[i] -= dist;
			front += Side( d[i] ) > 0;
			back += Side( d[i] ) < 0;
		}
		d[count] = d[0];
		if ( !front ) return 0;
		if ( !back ) {
			memcpy( out, in, count * sizeof( vec3_t ) );
			return count;
		}
		for ( int i = 0; i < count; i++ ) {
			const int	side = Side( d[i] ), next = Side( d[i + 1] );

			if ( side >= 0 ) {
				VectorCopy( in[i], out[n] );
				n++;
			}
			if ( side == 0 || next == 0 || next == side ) continue;
			const float	*p1 = in[i], *p2 = in[( i + 1 ) % count];
			const float	t = d[i] / ( d[i] - d[i + 1] );
			for ( int j = 0; j < 3; j++ ) {
				out[n][j] = p1[j] + t * ( p2[j] - p1[j] );
			}
			n++;
		}
		return n;
	}

	static int Side( float d ) {
		return d > 0.5f ? 1 : d < -0.5f ? -1 : 0;
	}

	enum { MAX_POLY = 64 };

	std::vector<surfaceType_t *> list_;
	vec3_t	dir_, mins_, maxs_;
	vec3_t	normals_[MAX_POLY + 2];
	float	dists_[MAX_POLY + 2];
	int		numPlanes_, maxPoints_, maxFragments_;
	bool	full_;
};

class MarksTest : public ::testing::Test {
protected:
	void SetUp() override {
		oldWorld_ = tr.world;
		seed_ = 20261230u;
		memset( &world_, 0, sizeof( world_ ) );
		memset( &solid_, 0, sizeof( solid_ ) );
		memset( &noMarks_, 0, sizeof( noMarks_ ) );
		noMarks_.surfaceFlags = SURF_NOMARKS;
		tr.world = &world_;
	}

	void TearDown() override {
		tr.world = oldWorld_;
	}

	float Rand( float lo, float hi ) {
		seed_ = seed_ * 1664525u + 1013904223u;
		return lo + ( hi - lo ) * ( ( seed_ >> 8 ) / 16777216.0f );
	}

	int RandInt( int lo, int hi ) {	// both included
		return lo + (int)( Rand( 0, 1 ) * 0.9999f * ( hi - lo + 1 ) );
	}

	void RandDir( vec3_t v ) {
		do {
			VectorSet( v, Rand( -1, 1 ), Rand( -1, 1 ), Rand( -1, 1 ) );
		} while ( VectorNormalize( v ) < 0.1f );
	}

	void AddSurface( Bytes &data, const shader_t *shader ) {
		blobs_.push_back( Bytes() );
		blobs_.back().swap( data );
		surfaces_.push_back( msurface_t() );
		msurface_t &surf = surfaces_.back();
		memset( &surf, 0, sizeof( surf ) );
		surf.shader = const_cast<shader_t *>( shader );
		surf.data = (surfaceType_t *)&blobs_.back()[0];
	}

	// a curved sheet of width x height points around origin
	void AddGrid( const vec3_t origin, int width, int height, float step, const shader_t *shader ) {
		Bytes			data( sizeof( srfGridMesh_t ) + width * height * sizeof( drawVert_t ) );
		srfGridMesh_t	*grid = (srfGridMesh_t *)&data[0];
		vec3_t			normal, right, up;
		const float		bend = Rand( 0, 0.02f );

		RandDir( normal );
		PerpendicularVector( right, normal );
		CrossProduct( normal, right, up );
		grid->surfaceType = SF_GRID;
		grid->width = width;
		grid->height = height;
		ClearBounds( grid->meshBounds[0], grid->meshBounds[1] );
		for ( int m = 0; m < height; m++ ) {
			for ( int n = 0; n < width; n++ ) {
				drawVert_t	*dv = &grid->verts[m * width + n];
				const float	x = ( n - width / 2 ) * step, y = ( m - height / 2 ) * step;
				VectorMA( origin, x, right, dv->xyz );
				VectorMA( dv->xyz, y, up, dv->xyz );
				VectorMA( dv->xyz, bend * x * x, normal, dv->xyz );
				VectorCopy( normal, dv->normal );
				AddPointToBounds( dv->xyz, grid->meshBounds[0], grid->meshBounds[1] );
			}
		}
		AddSurface( data, shader );
	}

	// a regular polygon around origin, as a fan
	void AddFace( const vec3_t origin, int numPoints, float radius, const shader_t *shader ) {
		const int			points = sizeof( srfSurfaceFace_t ) + ( numPoints - 1 ) * VERTEXSIZE * sizeof( float );
		Bytes				data( points + ( numPoints - 2 ) * 3 * sizeof( int ) );
		srfSurfaceFace_t	*face = (srfSurfaceFace_t *)&data[0];
		vec3_t				right, up;

		RandDir( face->plane.normal );
		PerpendicularVector( right, face->plane.normal );
		CrossProduct( face->plane.normal, right, up );
		face->surfaceType = SF_FACE;
		face->plane.dist = DotProduct( origin, face->plane.normal );
		face->plane.type = PLANE_NON_AXIAL;
		SetPlaneSignbits( &face->plane );
		face->numPoints = numPoints;
		face->numIndices = ( numPoints - 2 ) * 3;
		face->ofsIndices = points;
		for ( int i = 0; i < numPoints; i++ ) {
			const float a = 2 * (float)M_PI * i / numPoints;
			VectorMA( origin, radius * cosf( a ), right, face->points[i] );
			VectorMA( face->points[i], radius * sinf( a ), up, face->points[i] );
		}
		int *indexes = (int *)&data[points];
		for ( int i = 0; i < numPoints - 2; i++ ) {
			indexes[i * 3] = 0;
			indexes[i * 3 + 1] = i + 1;
			indexes[i * 3 + 2] = i + 2;
		}
		AddSurface( data, shader );
	}

	// four leafs around the planes x = 0 and y = 0 of the center; each surface
	// is in several of them, as in a compiled map
	void BuildWorld( const vec3_t center, int numGrids, int numFaces ) {
		blobs_.clear();
		surfaces_.clear();
		for ( int i = 0; i < numGrids + numFaces; i++ ) {
			vec3_t			origin;
			const shader_t	*shader = RandInt( 0, 9 ) ? &solid_ : &noMarks_;

			for ( int j = 0; j < 3; j++ ) origin[j] = center[j] + Rand( -96, 96 );
			if ( i < numGrids ) {
				AddGrid( origin, RandInt( 2, 17 ), RandInt( 2, 17 ), Rand( 2, 24 ), shader );
			} else {
				AddFace( origin, RandInt( 3, 12 ), Rand( 8, 256 ), shader );
			}
		}
		memset( nodes_, 0, sizeof( nodes_ ) );
		memset( planes_, 0, sizeof( planes_ ) );
		for ( int i = 0; i < 2; i++ ) {
			planes_[i].normal[i] = 1;
			planes_[i].dist = center[i];
			planes_[i].type = i;
		}
		for ( int i = 0; i < 3; i++ ) {
			nodes_[i].contents = -1;
			nodes_[i].plane = &planes_[i != 0];
			nodes_[i].children[0] = &nodes_[i * 2 + 1];
			nodes_[i].children[1] = &nodes_[i * 2 + 2];
		}
		for ( int i = 0; i < 4; i++ ) {
			marks_[i].clear();
			for ( size_t j = 0; j < surfaces_.size(); j++ ) {
				if ( RandInt( 0, 3 ) ) marks_[i].push_back( &surfaces_[j] );
			}
			nodes_[3 + i].firstmarksurface = marks_[i].empty() ? NULL : &marks_[i][0];
			nodes_[3 + i].nummarksurfaces = (int)marks_[i].size();
		}
		world_.nodes = nodes_;
	}

	void Compare( int numPoints, const vec3_t *points, const vec3_t projection, int maxPoints, int maxFragments ) {
		static Result	got;
		int				gotPoints = 0;

		memset( &got, 0, sizeof( got ) );
		const Reference	want( numPoints, points, projection, maxPoints, maxFragments );
		got.fragments = R_MarkFragments( numPoints, points, projection, maxPoints, got.point, maxFragments, got.fragment );
		for ( int i = 0; i < got.fragments; i++ ) gotPoints += got.fragment[i].numPoints;
		ASSERT_EQ( want.r.fragments, got.fragments );
		ASSERT_EQ( want.r.points, gotPoints );
		ASSERT_EQ( 0, memcmp( want.r.fragment, got.fragment, sizeof( got.fragment ) ) );
		ASSERT_EQ( 0, memcmp( want.r.point, got.point, sizeof( got.point ) ) );
		fragments_ += got.fragments;
		empty_ += got.fragments == 0;
	}

	// a regular polygon, as CG_ImpactMark and the saber marks send them
	void RandomMark( const vec3_t center, int numPoints, vec3_t *points, vec3_t projection ) {
		vec3_t		origin, dir, right, up;
		const float	radius = Rand( 1, 64 );

		for ( int j = 0; j < 3; j++ ) origin[j] = center[j] + Rand( -96, 96 );
		RandDir( dir );
		PerpendicularVector( right, dir );
		CrossProduct( right, dir, up );
		for ( int i = 0; i < numPoints; i++ ) {
			const float a = 2 * (float)M_PI * i / numPoints;
			VectorMA( origin, radius * cosf( a ), right, points[i] );
			VectorMA( points[i], radius * sinf( a ), up, points[i] );
		}
		VectorScale( dir, RandInt( 0, 3 ) ? -20 : Rand( -128, -1 ), projection );
	}

	world_t		*oldWorld_;
	world_t		world_;
	shader_t	solid_, noMarks_;
	cplane_t	planes_[2];
	mnode_t		nodes_[7];
	std::vector<msurface_t *>	marks_[4];
	std::deque<msurface_t>		surfaces_;
	std::deque<Bytes>			blobs_;
	uint32_t	seed_;
	int			fragments_ = 0;
	int			empty_ = 0;
};

TEST_F( MarksTest, MatchesThePlainAlgorithm ) {
	const vec3_t	centers[] = { { 0, 0, 0 }, { 3000, -2000, 512 }, { -30000, 31000, -8000 } };
	vec3_t			points[8], projection;
	int				marks = 0;

	for ( int w = 0; w < 60; w++ ) {
		const vec_t	*center = centers[w % 3];

		BuildWorld( center, RandInt( 0, 12 ), RandInt( 0, 20 ) );
		for ( int i = 0; i < 100; i++, marks++ ) {
			const int numPoints = RandInt( 0, 2 ) ? 4 : RandInt( 3, 8 );

			RandomMark( center, numPoints, points, projection );
			Compare( numPoints, points, projection, 2048, 384 );
			if ( HasFatalFailure() ) FAIL() << "world " << w << ", mark " << i;
		}
	}
	// the comparison is worth something only if there is a bit of everything
	EXPECT_GT( fragments_, 5 * marks );
	EXPECT_GT( empty_, marks / 50 );
}

// the callers give small buffers: the same fragments have to be dropped
TEST_F( MarksTest, MatchesWithFullBuffers ) {
	const vec3_t	center = { 100, 200, 300 };
	vec3_t			points[4], projection;

	for ( int w = 0; w < 30; w++ ) {
		BuildWorld( center, 8, 12 );
		for ( int i = 0; i < 100; i++ ) {
			RandomMark( center, 4, points, projection );
			Compare( 4, points, projection, RandInt( 1, 60 ), RandInt( 1, 12 ) );
			if ( HasFatalFailure() ) FAIL() << "world " << w << ", mark " << i;
		}
	}
	EXPECT_GT( fragments_, 3000 );
}

// a polygon without area gives planes that nothing is in front of
TEST_F( MarksTest, MatchesWithDegeneratePolygons ) {
	const vec3_t	center = { 0, 0, 0 };
	vec3_t			points[4], projection;

	BuildWorld( center, 10, 10 );
	for ( int i = 0; i < 200; i++ ) {
		RandomMark( center, 4, points, projection );
		VectorCopy( points[0], points[1] );
		if ( i & 1 ) VectorCopy( points[0], points[2] );
		if ( i & 2 ) VectorClear( projection );
		Compare( 4, points, projection, 2048, 384 );
		if ( HasFatalFailure() ) FAIL() << "mark " << i;
	}
}

}  // namespace
