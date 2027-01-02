// test_sv_game_data.cpp - the entity arrays a game module gives the server
// (SV_LocateGameData and MVAPI_LocateGameData in src/server/sv_game_data.h)
//
// Includes the real engine header. sv.num_entities is the count of both
// arrays, and sv.svEntities has MAX_GENTITIES elements.

#include <gtest/gtest.h>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <vector>

#include "server/server.h"
#include "mv_limits_stub.h"

// ===========================================================================
// engine state and stubs
// ===========================================================================

server_t	sv;
vm_t		*gvm = NULL;

mvversion_t VM_GetGameversion( const vm_t * ) {
	return VERSION_1_04;
}

void QDECL Com_Error( errorParm_t, const char *fmt, ... ) {
	char	text[1024];
	va_list	ap;

	va_start( ap, fmt );
	vsnprintf( text, sizeof( text ), fmt, ap );
	va_end( ap );
	throw std::runtime_error( text );
}

namespace {

// an array in the module's memory and the number of elements checked
struct Check {
	const void	*data;
	int			entitySize;
	int			count;
};

std::vector<Check>	g_checks;

} // namespace

void VM_LocateGameDataCheck( const void *data, int entitySize, int num_entities ) {
	const Check	check = { data, entitySize, num_entities };
	g_checks.push_back( check );
}

#include "server/sv_game_data.h"

// ===========================================================================
// the tests
// ===========================================================================

namespace {

sharedEntity_t		gentities[MAX_GENTITIES];
mvsharedEntity_t	mvEntities[MAX_GENTITIES];
playerState_t		clients[MAX_CLIENTS];

class SvGameData : public ::testing::Test {
protected:
	void SetUp() override {
		memset( &sv, 0, sizeof( sv ) );
		g_checks.clear();
	}
	static void Locate( int count ) {
		SV_LocateGameData( gentities, count, sizeof( gentities[0] ), clients, sizeof( clients[0] ) );
	}
	static void LocateMV( int count ) {
		MVAPI_LocateGameData( mvEntities, count, sizeof( mvEntities[0] ) );
	}
};

TEST_F( SvGameData, TakesEveryEntityOfTheProtocol ) {
	Locate( 1024 );
	EXPECT_EQ( 1024, sv.num_entities );
	EXPECT_EQ( gentities, sv.gentities );

	LocateMV( 1024 );
	EXPECT_EQ( 1024, sv.num_entities );
	EXPECT_EQ( mvEntities, sv.gentitiesMV );
}

TEST_F( SvGameData, RefusesMoreEntitiesThanTheProtocolHas ) {
	Locate( 100 );

	EXPECT_THROW( Locate( 1025 ), std::runtime_error );
	EXPECT_THROW( LocateMV( 1025 ), std::runtime_error );
	EXPECT_THROW( Locate( -1 ), std::runtime_error );
	EXPECT_THROW( LocateMV( -1 ), std::runtime_error );
	EXPECT_EQ( 100, sv.num_entities );
}

// the count matters without an array too: it is what the server loops over
TEST_F( SvGameData, RefusesTheCountWithoutAnArray ) {
	EXPECT_THROW( SV_LocateGameData( NULL, 1025, sizeof( gentities[0] ), NULL, 0 ), std::runtime_error );
	EXPECT_THROW( MVAPI_LocateGameData( NULL, 1025, sizeof( mvEntities[0] ) ), std::runtime_error );
	EXPECT_EQ( 0, sv.num_entities );
}

TEST_F( SvGameData, FollowsTheLimitsInUse ) {
	ScopedLimits	small( kSmallLimits );		// 512 entities

	Locate( 512 );
	EXPECT_EQ( 512, sv.num_entities );
	EXPECT_THROW( Locate( 513 ), std::runtime_error );
	EXPECT_THROW( LocateMV( 513 ), std::runtime_error );
}

// Each call sets the count of both arrays, and the syscall has only checked
// that its own array has that many elements: the other one is checked again.
TEST_F( SvGameData, TheOtherArrayIsCheckedForTheNewCount ) {
	Locate( 100 );
	LocateMV( 900 );
	ASSERT_FALSE( g_checks.empty() );
	EXPECT_EQ( gentities, g_checks.back().data );
	EXPECT_EQ( (int)sizeof( gentities[0] ), g_checks.back().entitySize );
	EXPECT_EQ( 900, g_checks.back().count );

	Locate( 1000 );
	EXPECT_EQ( mvEntities, g_checks.back().data );
	EXPECT_EQ( (int)sizeof( mvEntities[0] ), g_checks.back().entitySize );
	EXPECT_EQ( 1000, g_checks.back().count );
}

} // namespace
