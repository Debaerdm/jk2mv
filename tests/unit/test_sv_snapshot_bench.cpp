// test_sv_snapshot_bench.cpp - sv_benchBotSnapshots: bot snapshots encoded
// as for human clients, and the snapshot sending it hooks into
//
// Links the real engine sources: src/server/sv_snapshot.cpp (building,
// encoding and sending snapshots), sv_stats.cpp (the serverstats counts) and
// the message code (msg.cpp, huffman.cpp).  The world is a few dozen
// entities in the one cluster every client sees; the collision model, the
// game module and the netchan are stand-ins.  The bench snapshots are read
// back the way the client parses a snapshot (CL_ParseSnapshot), with the
// engine's MSG_Read* functions.  The last tests are about the client number
// of a playerstate, which the game module chooses.

#include <gtest/gtest.h>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "server/server.h"
#include "mv_limits_stub.h"

// ===========================================================================
// engine state and stubs
// ===========================================================================

serverStatic_t	svs;
server_t		sv;
svStats_t		svStats;
vm_t			*gvm = NULL;
qboolean		mvStructConversionDisabled = qfalse;

static cvar_t	padPacketsCvar, dynamicSnapshotsCvar, pingFixCvar, maxclientsCvar, benchCvar, fastFragmentsCvar;
static cvar_t	shownetCvar, debugMessageCvar;
cvar_t	*sv_padPackets = &padPacketsCvar;
cvar_t	*sv_dynamicSnapshots = &dynamicSnapshotsCvar;
cvar_t	*sv_pingFix = &pingFixCvar;
cvar_t	*sv_fastFragments = &fastFragmentsCvar;
cvar_t	*sv_maxclients = &maxclientsCvar;
cvar_t	*sv_benchBotSnapshots = &benchCvar;
cvar_t	*cl_shownet = &shownetCvar;
cvar_t	*com_debugMessage = &debugMessageCvar;
cvar_t	*com_sv_running = NULL;

void QDECL Com_Printf( const char *, ... ) {
}

void QDECL Com_DPrintf( const char *, ... ) {
}

void QDECL Com_Error( errorParm_t, const char *fmt, ... ) {
	char	buf[4096];
	va_list	ap;

	va_start( ap, fmt );
	vsnprintf( buf, sizeof( buf ), fmt, ap );
	va_end( ap );
	throw std::runtime_error( buf );
}

mvversion_t MV_GetCurrentGameversion() {
	return VERSION_1_04;
}

mvprotocol_t MV_GetCurrentProtocol() {
	return PROTOCOL16;
}

// the Huffman tables are built, not read from or saved to a cache file
unsigned Com_BlockChecksum( const void *, int ) {
	return 0;
}

int FS_SV_FOpenFileRead( const char *, fileHandle_t *fp, module_t ) {
	*fp = 0;
	return -1;
}

fileHandle_t FS_SV_FOpenFileWrite( const char *, module_t ) {
	return 0;
}

int FS_Read( void *, int, fileHandle_t, module_t ) {
	return 0;
}

int FS_Write( const void *, int, fileHandle_t, module_t ) {
	throw std::runtime_error( "FS_Write" );
}

void FS_FCloseFile( fileHandle_t, module_t ) {
	throw std::runtime_error( "FS_FCloseFile" );
}

// --- game module --------------------------------------------------------------

static sharedEntity_t	gentities[MAX_GENTITIES];
static playerState_t	gameClients[MAX_CLIENTS];

sharedEntity_t *SV_GentityNum( int num ) {
	return (sharedEntity_t *)( (byte *)sv.gentities + sv.gentitySize * num );
}

playerState_t *SV_GameClientNum( int num ) {
	return (playerState_t *)( (byte *)sv.gameClients + sv.gameClientSize * num );
}

svEntity_t *SV_SvEntityForGentity( sharedEntity_t *gEnt ) {
	return &sv.svEntities[gEnt->s.number];
}

mvsharedEntity_t *MV_EntityNum( int num ) {
	return (mvsharedEntity_t *)( (byte *)sv.gentitiesMV + sv.gentitySizeMV * num );
}

int VM_MVAPILevel( const vm_t * ) {
	return 0;
}

mvversion_t VM_GetGameversion( const vm_t * ) {
	return VERSION_1_04;
}

intptr_t QDECL VM_Call( vm_t *, int, ... ) {
	throw std::runtime_error( "VM_Call" );
}

// --- collision model: one area, one cluster, everything visible ---------------

byte *CM_ClusterPVS( int ) {
	static byte	pvs[MAX_MAP_AREA_BYTES];

	memset( pvs, 0xff, sizeof( pvs ) );
	return pvs;
}

int CM_PointLeafnum( const vec3_t ) {
	return 0;
}

int CM_LeafCluster( int ) {
	return 0;
}

int CM_LeafArea( int ) {
	return 0;
}

qboolean CM_AreasConnected( int, int ) {
	return qtrue;
}

int CM_WriteAreaBits( byte *buffer, int ) {
	buffer[0] = 0x01;
	return 1;
}

// --- system, netchan and the rest of the server -------------------------------

static int64_t	fakeMicroseconds;

int Sys_Milliseconds( bool ) {
	return svs.time;
}

int64_t Sys_Microseconds( void ) {
	return fakeMicroseconds += 3;
}

qboolean Sys_IsLANAddress( netadr_t ) {
	return qfalse;
}

// what each client was sent, message by message
static std::vector<std::vector<byte> >	sentTo[MAX_CLIENTS];

// the bits written: cursize can take one more byte, which nothing wrote yet
// (whatever the buffer held, garbage on the stack)
void SV_Netchan_Transmit( client_t *client, msg_t *msg ) {
	std::vector<byte> data( msg->data, msg->data + ( msg->bit + 7 ) / 8 );

	if ( msg->bit & 7 ) {
		data.back() &= (byte)( ( 1 << ( msg->bit & 7 ) ) - 1 );
	}
	sentTo[client - svs.clients].push_back( data );
	client->netchan.outgoingSequence++;
}

void SV_Netchan_TransmitNextFragment( netchan_t * ) {
	throw std::runtime_error( "SV_Netchan_TransmitNextFragment" );
}

void Netchan_TransmitNextFragment( netchan_t * ) {
	throw std::runtime_error( "Netchan_TransmitNextFragment" );
}

void SV_DemoClientSnapshot( client_t * ) {
}

void SV_WriteDownloadToClient( client_t *, msg_t * ) {
}

int SV_ClientRate( client_t *client ) {
	return client->rate;
}

// what SV_ClientSnaps makes of the bots' userinfo and the snaps cvars
static int	clientSnaps;

int SV_ClientSnaps( client_t * ) {
	return clientSnaps;
}

int64_t SV_StatsLap( int stage, int64_t since ) {
	const int64_t now = Sys_Microseconds();

	svStats.pending.usec[stage] += (uint64_t)( now - since );
	return now;
}

// ===========================================================================
// a small server
// ===========================================================================

static client_t						clientSlots[MAX_CLIENTS];
static std::vector<entityState_t>	ring;

#define	WORLD_ENTITIES	48		// clients 0-7, then map entities

static void ResetServer() {
	memset( &svs, 0, sizeof( svs ) );
	memset( &sv, 0, sizeof( sv ) );
	memset( &svStats, 0, sizeof( svStats ) );
	memset( gentities, 0, sizeof( gentities ) );
	memset( gameClients, 0, sizeof( gameClients ) );
	memset( clientSlots, 0, sizeof( clientSlots ) );
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		sentTo[i].clear();
		SV_BenchBotSnapshotsReset( i );
	}

	ring.assign( 4096, entityState_t() );
	svs.clients = clientSlots;
	svs.snapshotEntities = &ring[0];
	svs.numSnapshotEntities = (int)ring.size();
	svs.nextSnapshotEntities = 0;
	svs.time = 30000;
	sv.time = 30000;
	sv.state = SS_GAME;
	sv.serverId = 4242;
	sv.gentities = gentities;
	sv.gentitySize = sizeof( sharedEntity_t );
	sv.num_entities = WORLD_ENTITIES;
	sv.gameClients = gameClients;
	sv.gameClientSize = sizeof( playerState_t );

	maxclientsCvar.integer = 8;
	benchCvar.integer = 0;
	dynamicSnapshotsCvar.integer = 1;
	fastFragmentsCvar.integer = 1;
	pingFixCvar.integer = 1;
	padPacketsCvar.integer = 0;
	clientSnaps = 20;

	// map entities, all in the one cluster
	for ( int e = 8; e < WORLD_ENTITIES; e++ ) {
		entityState_t *s = &gentities[e].s;

		s->number = e;
		s->eType = ET_GENERAL;
		s->modelindex = 2 + e % 5;
		s->pos.trType = TR_STATIONARY;
		s->pos.trBase[0] = (float)( e * 32 );
		s->pos.trBase[1] = (float)( -e * 8 );
		gentities[e].r.linked = qtrue;
		sv.svEntities[e].numClusters = 1;
		sv.svEntities[e].baseline = *s;
		// what changed since the baseline: in every full snapshot
		s->apos.trBase[1] = (float)( e * 3 );
		s->frame = 1 + e % 4;
		s->origin[0] = s->pos.trBase[0];
		s->origin[1] = s->pos.trBase[1];
	}
}

static client_t *Join( int num, bool bot ) {
	client_t		*cl = &svs.clients[num];
	sharedEntity_t	*ent = &gentities[num];

	cl->state = CS_ACTIVE;
	cl->gentity = ent;
	cl->lastClientCommand = 5 + num;
	cl->rate = bot ? 16384 : 90000;
	cl->snapshotMsec = 50;
	cl->deltaMessage = -1;
	cl->netchan.remoteAddress.type = bot ? NA_BOT : NA_IP;
	cl->netchan.outgoingSequence = 100 + 10 * num;
	if ( bot ) {
		SV_BenchBotSnapshotsReset( num );
	}

	ent->s.number = num;
	ent->s.eType = ET_PLAYER;
	ent->s.modelindex = 1;
	ent->r.linked = qtrue;
	ent->r.svFlags = bot ? SVF_BOT : 0;
	sv.svEntities[num].numClusters = 1;

	gameClients[num].clientNum = num;
	gameClients[num].viewheight = 26;
	gameClients[num].stats[STAT_HEALTH] = 100;
	return cl;
}

// a server frame: the game moves the players and a few things, then the
// snapshots go out; the human clients acknowledge every snapshot they get
static void Frame( int msec ) {
	sv.time += msec;
	svs.time += msec;

	for ( int e = 8; e < WORLD_ENTITIES; e++ ) {
		if ( e % 5 == 0 ) {
			gentities[e].s.pos.trBase[2] += (float)( e % 7 + 1 );
			gentities[e].s.pos.trTime = sv.time;
		}
	}
	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		if ( svs.clients[i].state == CS_ACTIVE ) {
			gameClients[i].commandTime = sv.time;
			gameClients[i].origin[0] += 12.5f;
			gameClients[i].origin[1] = (float)( ( sv.time / 25 ) % 40 );
			gameClients[i].stats[STAT_HEALTH] = 100 - ( sv.time / 100 ) % 50;
			gentities[i].s.pos.trBase[0] = gameClients[i].origin[0];
		}
	}

	SV_SendClientMessages();

	for ( int i = 0; i < MAX_CLIENTS; i++ ) {
		client_t *cl = &svs.clients[i];

		if ( cl->state == CS_ACTIVE && cl->netchan.remoteAddress.type != NA_BOT ) {
			cl->deltaMessage = cl->netchan.outgoingSequence - 1;
		}
	}
}

// the latest frames, recorded into the history serverstats reads
static svStatsSummary_t Summary() {
	static uint32_t		scratch[SVSTATS_HISTORY];
	svStatsSummary_t	s;

	SVStats_Record( &svStats.history, &svStats.pending, (uint32_t)svs.time, 1, 50 );
	SVStats_Summarize( &svStats.history, svStats.history.count, scratch, &s );
	return s;
}

// ===========================================================================
// reading a bench message back like the client
// ===========================================================================

struct Snap {
	int								lastClientCommand;
	int								serverTime;
	int								deltaNum;
	playerState_t					ps;
	std::map<int, entityState_t>	ents;
};

static Snap Parse( const msg_t &written, const Snap *old ) {
	msg_t	m = written;
	Snap	s;
	byte	areamask[MAX_MAP_AREA_BYTES];

	memset( &s.ps, 0, sizeof( s.ps ) );
	MSG_BeginReading( &m );
	s.lastClientCommand = MSG_ReadLong( &m );
	if ( MSG_ReadByte( &m ) != svc_snapshot ) {
		throw std::runtime_error( "not a snapshot" );
	}
	s.serverTime = MSG_ReadLong( &m );
	s.deltaNum = MSG_ReadByte( &m );
	if ( s.deltaNum && !old ) {
		throw std::runtime_error( "delta without a base" );
	}
	MSG_ReadByte( &m );		// snapFlags
	int len = MSG_ReadByte( &m );
	if ( len > (int)sizeof( areamask ) ) {
		throw std::runtime_error( "areamask too long" );
	}
	MSG_ReadData( &m, areamask, len );

	const Snap *base = s.deltaNum ? old : NULL;
	MSG_ReadDeltaPlayerstate( &m, base ? const_cast<playerState_t *>( &base->ps ) : NULL, &s.ps );

	// CL_ParsePacketEntities
	std::map<int, entityState_t>::const_iterator oldIt;
	if ( base ) {
		oldIt = base->ents.begin();
	}
	while ( 1 ) {
		int newnum = MSG_ReadBits( &m, GENTITYNUM_BITS );
		if ( newnum == MAX_GENTITIES - 1 ) {
			break;
		}
		if ( m.readcount > m.cursize ) {
			throw std::runtime_error( "end of message in the entities" );
		}
		while ( base && oldIt != base->ents.end() && oldIt->first < newnum ) {
			s.ents[oldIt->first] = oldIt->second;
			++oldIt;
		}
		entityState_t from, to;
		memset( &to, 0, sizeof( to ) );
		if ( base && oldIt != base->ents.end() && oldIt->first == newnum ) {
			from = oldIt->second;
			++oldIt;
		} else {
			from = sv.svEntities[newnum].baseline;
		}
		MSG_ReadDeltaEntity( &m, &from, &to, newnum );
		if ( to.number != MAX_GENTITIES - 1 ) {
			s.ents[newnum] = to;
		}
	}
	while ( base && oldIt != base->ents.end() ) {
		s.ents[oldIt->first] = oldIt->second;
		++oldIt;
	}
	if ( m.readcount > m.cursize ) {
		throw std::runtime_error( "read past the end of the message" );
	}
	return s;
}

// the snapshot the server built for the client, as the client should read it
static void ExpectSnapshotOf( const client_t *cl, const Snap &got ) {
	const clientSnapshot_t *frame = &cl->frames[cl->netchan.outgoingSequence & PACKET_MASK];

	EXPECT_EQ( got.lastClientCommand, cl->lastClientCommand );
	EXPECT_EQ( got.serverTime, sv.time );
	EXPECT_EQ( got.ps.clientNum, frame->ps.clientNum );
	EXPECT_EQ( got.ps.commandTime, frame->ps.commandTime );
	EXPECT_EQ( got.ps.origin[0], frame->ps.origin[0] );
	EXPECT_EQ( got.ps.origin[1], frame->ps.origin[1] );
	EXPECT_EQ( got.ps.stats[STAT_HEALTH], frame->ps.stats[STAT_HEALTH] );
	ASSERT_EQ( (int)got.ents.size(), frame->num_entities );
	for ( int i = 0; i < frame->num_entities; i++ ) {
		const entityState_t *e = SV_SnapshotEntity( frame->first_entity + i );

		ASSERT_TRUE( got.ents.count( e->number ) ) << "entity " << e->number;
		const entityState_t &g = got.ents.find( e->number )->second;
		EXPECT_EQ( g.eType, e->eType );
		EXPECT_EQ( g.modelindex, e->modelindex );
		EXPECT_EQ( g.pos.trTime, e->pos.trTime );
		EXPECT_EQ( g.pos.trBase[0], e->pos.trBase[0] );
		EXPECT_EQ( g.pos.trBase[1], e->pos.trBase[1] );
		EXPECT_EQ( g.pos.trBase[2], e->pos.trBase[2] );
	}
}

class SvBenchBotSnapshots : public ::testing::Test {
protected:
	virtual void SetUp() {
		ResetServer();
	}
};

// ===========================================================================
// counted in serverstats
// ===========================================================================

TEST_F( SvBenchBotSnapshots, OnlyTheServerFrameEncodes ) {
	client_t *bot = Join( 1, true );

	benchCvar.integer = 1;
	// SV_FinalMessage at shutdown and the pure check send snapshots outside
	// of the frame
	sv.time += 50;
	svs.time += 50;
	SV_SendClientSnapshot( bot );
	EXPECT_EQ( Summary().snapshots, 0u );

	Frame( 50 );
	EXPECT_EQ( Summary().snapshots, 1u );
}

TEST_F( SvBenchBotSnapshots, OffBotsAreNotEncoded ) {
	Join( 0, false );
	Join( 1, true );
	Join( 2, true );
	for ( int i = 0; i < 10; i++ ) {
		Frame( 50 );
	}

	const svStatsSummary_t s = Summary();
	EXPECT_EQ( s.snapshots, 10u );		// the human's
	EXPECT_EQ( s.fullSnapshots, 1u );
	EXPECT_EQ( sentTo[0].size(), 10u );
	EXPECT_TRUE( sentTo[1].empty() );
	EXPECT_TRUE( sentTo[2].empty() );
}

TEST_F( SvBenchBotSnapshots, OnEachBotGetsAFullSnapshotThenDeltas ) {
	Join( 1, true );
	Join( 2, true );
	benchCvar.integer = 1;

	Frame( 50 );
	svStatsSummary_t s = Summary();
	EXPECT_EQ( s.snapshots, 2u );
	EXPECT_EQ( s.fullSnapshots, 2u );
	EXPECT_EQ( s.fallbackSnapshots, 0u );
	const uint64_t fullBytes = s.snapshotBytes;
	EXPECT_EQ( s.fullSnapshotBytes, fullBytes );
	EXPECT_EQ( s.snapshotEntities, (uint64_t)( 2 * ( WORLD_ENTITIES - 8 + 1 ) ) );	// the other bot and the map

	for ( int i = 0; i < 9; i++ ) {
		Frame( 50 );
	}
	s = Summary();
	EXPECT_EQ( s.snapshots, 20u );
	EXPECT_EQ( s.fullSnapshots, 2u );
	EXPECT_EQ( s.fallbackSnapshots, 0u );
	// the deltas only carry what moved
	const uint64_t perFull = fullBytes / 2;
	const uint64_t perDelta = ( s.snapshotBytes - fullBytes ) / 18;
	EXPECT_GT( perDelta, 0u );
	EXPECT_LT( perDelta, perFull / 2 );
	// and nothing went out
	EXPECT_TRUE( sentTo[1].empty() );
	EXPECT_TRUE( sentTo[2].empty() );
}

TEST_F( SvBenchBotSnapshots, PacedByTheBotsSnaps ) {
	Join( 1, true );
	benchCvar.integer = 1;

	// 20 snapshots a second on a 40 Hz server: every other frame
	for ( int i = 0; i < 10; i++ ) {
		Frame( 25 );
	}
	EXPECT_EQ( Summary().snapshots, 5u );

	// sv_enforceSnaps: every frame
	clientSnaps = 40;
	for ( int i = 0; i < 10; i++ ) {
		Frame( 25 );
	}
	EXPECT_EQ( Summary().snapshots, 15u );

	// a frame that runs no game frame builds the bots' snapshots again, but
	// a client gets nothing new
	SV_SendClientMessages();
	EXPECT_EQ( Summary().snapshots, 15u );
}

TEST_F( SvBenchBotSnapshots, FullAgainAfterANewMapOrANewBot ) {
	Join( 1, true );
	benchCvar.integer = 1;

	Frame( 50 );
	Frame( 50 );
	EXPECT_EQ( Summary().fullSnapshots, 1u );

	// map_restart or a new map
	sv.serverId++;
	Frame( 50 );
	Frame( 50 );
	EXPECT_EQ( Summary().fullSnapshots, 2u );

	// another bot in the slot, right away even if the last one just got one
	clientSnaps = 1;
	Frame( 50 );
	EXPECT_EQ( Summary().snapshots, 5u );
	Frame( 50 );
	EXPECT_EQ( Summary().snapshots, 5u );
	Join( 1, true );
	Frame( 50 );
	svStatsSummary_t s = Summary();
	EXPECT_EQ( s.snapshots, 6u );
	EXPECT_EQ( s.fullSnapshots, 3u );
	EXPECT_EQ( s.fallbackSnapshots, 0u );
}

TEST_F( SvBenchBotSnapshots, FallbackWhenTheBaseLeftTheRing ) {
	Join( 1, true );
	benchCvar.integer = 1;

	Frame( 50 );
	Frame( 50 );
	// a ring's worth of entities built for other clients since
	svs.nextSnapshotEntities += svs.numSnapshotEntities;
	Frame( 50 );
	Frame( 50 );

	const svStatsSummary_t s = Summary();
	EXPECT_EQ( s.snapshots, 4u );
	EXPECT_EQ( s.fullSnapshots, 2u );
	EXPECT_EQ( s.fallbackSnapshots, 1u );
}

// ===========================================================================
// the message
// ===========================================================================

TEST_F( SvBenchBotSnapshots, ReadsBackAsTheBotsSnapshot ) {
	client_t	*bot = Join( 1, true );
	byte		buf[MAX_MSGLEN];
	msg_t		msg;

	Join( 2, true );
	Join( 0, false );

	// bench off: SV_SendClientMessages builds, the test encodes
	Frame( 50 );
	MSG_Init( &msg, buf, sizeof( buf ) );
	msg.allowoverflow = qtrue;
	const uint64_t bytesBefore = svStats.pending.snapshotBytes;
	ASSERT_EQ( SV_BenchBotSnapshot( bot, &msg ), SVSTAT_SNAP_FULL );
	const Snap first = Parse( msg, NULL );
	EXPECT_EQ( first.deltaNum, 0 );
	ExpectSnapshotOf( bot, first );

	// serverstats counts the snapshot without what comes before it in the
	// message, as for the other clients
	byte	headerBuf[16];
	msg_t	header;
	MSG_Init( &header, headerBuf, sizeof( headerBuf ) );
	MSG_WriteLong( &header, bot->lastClientCommand );
	EXPECT_EQ( svStats.pending.snapshotBytes - bytesBefore, (uint64_t)( msg.cursize - header.cursize ) );

	Snap last = first;
	for ( int i = 0; i < 6; i++ ) {
		Frame( 50 );
		MSG_Init( &msg, buf, sizeof( buf ) );
		msg.allowoverflow = qtrue;
		ASSERT_EQ( SV_BenchBotSnapshot( bot, &msg ), SVSTAT_SNAP_DELTA );
		const Snap next = Parse( msg, &last );
		EXPECT_EQ( next.deltaNum, 1 );
		ExpectSnapshotOf( bot, next );
		last = next;
	}

	// not due again in the same frame
	MSG_Init( &msg, buf, sizeof( buf ) );
	EXPECT_EQ( SV_BenchBotSnapshot( bot, &msg ), -1 );
	EXPECT_EQ( msg.cursize, 0 );
}

TEST_F( SvBenchBotSnapshots, ASnapshotThatDoesNotFitIsDropped ) {
	client_t	*bot = Join( 1, true );
	byte		buf[MAX_MSGLEN];
	msg_t		msg;

	Frame( 50 );
	MSG_Init( &msg, buf, 64 );
	msg.allowoverflow = qtrue;
	EXPECT_EQ( SV_BenchBotSnapshot( bot, &msg ), -1 );
	EXPECT_TRUE( msg.overflowed );
	EXPECT_EQ( Summary().snapshots, 0u );

	// still no base: the next one is full
	Frame( 50 );
	MSG_Init( &msg, buf, sizeof( buf ) );
	msg.allowoverflow = qtrue;
	EXPECT_EQ( SV_BenchBotSnapshot( bot, &msg ), SVSTAT_SNAP_FULL );
	ExpectSnapshotOf( bot, Parse( msg, NULL ) );
}

// ===========================================================================
// nothing changes for the clients
// ===========================================================================

struct ServerCopy {
	std::vector<byte>					clients;
	std::vector<entityState_t>			ring;
	int									nextSnapshotEntities;
	int									snapshotCounter;
	std::vector<std::vector<byte> >		sentToHuman;
};

static ServerCopy RunGame( int bench ) {
	ServerCopy	copy;

	ResetServer();
	benchCvar.integer = bench;
	Join( 0, false );
	Join( 1, true );
	Join( 2, true );
	Join( 3, true );
	for ( int i = 0; i < 12; i++ ) {
		Frame( i % 4 ? 25 : 50 );
		if ( i == 6 ) {
			sv.serverId++;
		}
	}
	SV_SendClientMessages();

	copy.clients.assign( (byte *)clientSlots, (byte *)clientSlots + sizeof( clientSlots ) );
	copy.ring = ring;
	copy.nextSnapshotEntities = svs.nextSnapshotEntities;
	copy.snapshotCounter = sv.snapshotCounter;
	copy.sentToHuman = sentTo[0];
	return copy;
}

TEST_F( SvBenchBotSnapshots, ClientsAndTheRingStayTheSame ) {
	const ServerCopy off = RunGame( 0 );
	const ServerCopy on = RunGame( 1 );

	EXPECT_GT( Summary().snapshots, 12u );		// the bench ran
	EXPECT_TRUE( off.clients == on.clients );
	EXPECT_EQ( off.nextSnapshotEntities, on.nextSnapshotEntities );
	EXPECT_EQ( off.snapshotCounter, on.snapshotCounter );
	ASSERT_EQ( off.ring.size(), on.ring.size() );
	EXPECT_EQ( memcmp( &off.ring[0], &on.ring[0], off.ring.size() * sizeof( entityState_t ) ), 0 );
	EXPECT_FALSE( off.sentToHuman.empty() );
	EXPECT_TRUE( off.sentToHuman == on.sentToHuman );
}

// ===========================================================================
// the client number of a playerstate
// ===========================================================================

// an entity number: the server takes it, but the arrays and the bits an
// entity has for the clients end before it
static const int	kNotAClient = 200;

static std::set<int> EntitiesOfTheLastSnapshot( const client_t *cl ) {
	const clientSnapshot_t	*frame = &cl->frames[( cl->netchan.outgoingSequence - 1 ) & PACKET_MASK];
	std::set<int>			numbers;

	for ( int i = 0; i < frame->num_entities; i++ ) {
		numbers.insert( SV_SnapshotEntity( frame->first_entity + i )->number );
	}
	return numbers;
}

TEST( SvSnapshotClientNumber, OneThatIsNotAClientHasNoBroadcastBits ) {
	// where the bits of that client would be: in the state of the next entity
	static_assert( offsetof( sharedEntity_t, r ) + offsetof( entityShared_t, broadcastClients ) + 4 * ( kNotAClient / 32 )
		== sizeof( sharedEntity_t ) + offsetof( entityState_t, pos ) + offsetof( trajectory_t, trTime ), "choose another field" );

	ResetServer();
	client_t	*cl = Join( 0, false );

	sv.svEntities[21].numClusters = 0;		// out of sight
	gentities[22].s.pos.trTime = -1;
	gameClients[0].clientNum = kNotAClient;
	Frame( 50 );
	EXPECT_EQ( 0u, EntitiesOfTheLastSnapshot( cl ).count( 21 ) );
	EXPECT_EQ( 1u, EntitiesOfTheLastSnapshot( cl ).count( 22 ) );

	// its own bits work for a client
	gameClients[0].clientNum = 0;
	gentities[21].r.broadcastClients[0] = 1;
	Frame( 50 );
	EXPECT_EQ( 1u, EntitiesOfTheLastSnapshot( cl ).count( 21 ) );
}

TEST( SvSnapshotClientNumber, OneThatIsNotAClientHasNoFilters ) {
	static mvsharedEntity_t	mvEntities[WORLD_ENTITIES];
	byte					*bytes = (byte *)mvEntities;

	ResetServer();
	client_t	*cl = Join( 0, false );

	memset( mvEntities, 0, sizeof( mvEntities ) );
	sv.gentitiesMV = mvEntities;
	sv.gentitySizeMV = sizeof( mvEntities[0] );
	sv.svEntities[31].numClusters = 0;		// out of sight

	// where the filters of that client would be: in those of later entities
	bytes[21 * sizeof( mvEntities[0] ) + offsetof( mvsharedEntity_t, snapshotIgnore ) + kNotAClient] = 1;
	bytes[31 * sizeof( mvEntities[0] ) + offsetof( mvsharedEntity_t, snapshotEnforce ) + kNotAClient] = 1;
	gameClients[0].clientNum = kNotAClient;
	Frame( 50 );
	EXPECT_EQ( 1u, EntitiesOfTheLastSnapshot( cl ).count( 21 ) );
	EXPECT_EQ( 0u, EntitiesOfTheLastSnapshot( cl ).count( 31 ) );

	// its own filters work for a client
	gameClients[0].clientNum = 0;
	mvEntities[21].snapshotIgnore[0] = 1;
	mvEntities[31].snapshotEnforce[0] = 1;
	Frame( 50 );
	EXPECT_EQ( 0u, EntitiesOfTheLastSnapshot( cl ).count( 21 ) );
	EXPECT_EQ( 1u, EntitiesOfTheLastSnapshot( cl ).count( 31 ) );
}
