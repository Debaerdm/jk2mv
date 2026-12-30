// test_sv_fragments.cpp - the rest of a fragmented message at the client's rate (SV-5)
//
// Links the real engine sources: src/server/sv_fragments.cpp and the netchan
// (src/qcommon/net_chan.cpp, with msg.cpp and huffman.cpp under it). The
// server's packets go to a capture instead of a socket, stamped with a fake
// clock, and a second netchan takes them with Netchan_Process as a client
// does: that code is the one of 1.02 to 1.04 clients. The server loop is
// modelled as Com_Frame runs it: it wakes up when SV_SendDueFragments says
// the next fragment is due, rounded up to the millisecond, sometimes late.

#include <gtest/gtest.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <vector>

#include "qcommon/q_shared.h"
#include "qcommon/qcommon.h"
#include "server/sv_fragments.h"
#include "mv_limits_stub.h"

// ===========================================================================
// engine stubs
// ===========================================================================

static cvar_t	zeroCvar;			// showpackets, showdrop, com_debugMessage, cl_shownet: 0
static cvar_t	qportCvar;
cvar_t *com_debugMessage = &zeroCvar;
cvar_t *cl_shownet = &zeroCvar;

void QDECL Com_Printf( const char *fmt, ... ) {
}

void QDECL Com_DPrintf( const char *fmt, ... ) {
}

void QDECL Com_Error( errorParm_t code, const char *fmt, ... ) {
	char	text[1024];
	va_list	ap;

	va_start( ap, fmt );
	vsnprintf( text, sizeof( text ), fmt, ap );
	va_end( ap );
	throw std::runtime_error( text );
}

cvar_t *Cvar_Get( const char *var_name, const char *var_value, int flags ) {
	if ( !strcmp( var_name, "net_qport" ) ) {
		qportCvar.integer = atoi( var_value );
		return &qportCvar;
	}
	return &zeroCvar;
}

fileHandle_t FS_SV_FOpenFileWrite( const char *filename, module_t module ) {
	return 0;
}

int FS_SV_FOpenFileRead( const char *filename, fileHandle_t *fp, module_t module ) {
	*fp = 0;
	return -1;
}

int FS_Write( const void *buffer, int len, fileHandle_t f, module_t module ) {
	return 0;
}

int FS_Read( void *buffer, int len, fileHandle_t f, module_t module ) {
	return 0;
}

void FS_FCloseFile( fileHandle_t f, module_t module ) {
}

unsigned Com_BlockChecksum( const void *buffer, int length ) {
	return 0;
}

mvversion_t MV_GetCurrentGameversion() {
	return VERSION_1_04;
}

qboolean Sys_StringToAdr( const char *s, netadr_t *a ) {
	return qfalse;
}

// the packets sent, stamped with the fake clock
struct Packet {
	int64_t						usec;
	std::vector<unsigned char>	data;
};

static std::vector<Packet>	sent;
static int64_t				clockUsec;

void Sys_SendPacket( int length, const void *data, netadr_t to ) {
	Packet	p;

	p.usec = clockUsec;
	p.data.assign( (const unsigned char *)data, (const unsigned char *)data + length );
	sent.push_back( p );
}

// ===========================================================================
// helpers
// ===========================================================================

namespace {

const int	FRAGMENT_BYTES = 1300;		// FRAGMENT_SIZE of net_chan.cpp
const int	START_USEC = 1000000000;	// Sys_Microseconds is the time since boot

// message bytes a captured server packet carries: the header is the
// sequence, then for a fragment its start and length
int PayloadBytes( const Packet &p ) {
	int	raw;

	memcpy( &raw, p.data.data(), 4 );
	const unsigned sequence = (unsigned)LittleLong( raw );
	return (int)p.data.size() - ( ( sequence & 0x80000000u ) ? 8 : 4 );
}

std::vector<unsigned char> MakeMessage( int length, unsigned seed ) {
	std::vector<unsigned char>	m( length );

	for ( int i = 0; i < length; i++ ) {
		seed = seed * 1103515245u + 12345u;
		m[i] = (unsigned char)( seed >> 16 );
	}
	return m;
}

class Fragments : public ::testing::Test {
protected:
	netchan_t		server;		// the server's channel to the client
	netchan_t		client;		// the client's channel to the server
	fragmentPacer_t	pacer;
	std::vector< std::vector<unsigned char> >	received;
	size_t			delivered;

	void SetUp() override {
		netadr_t	clientAdr, serverAdr;

		Netchan_Init( 27960 );
		memset( &clientAdr, 0, sizeof( clientAdr ) );
		clientAdr.type = NA_IP;
		clientAdr.ip[0] = 192;
		clientAdr.port = BigShort( 27961 );
		serverAdr = clientAdr;
		serverAdr.port = BigShort( 28070 );
		Netchan_Setup( NS_SERVER, &server, clientAdr, 27960 );
		Netchan_Setup( NS_CLIENT, &client, serverAdr, 27960 );
		memset( &pacer, 0, sizeof( pacer ) );
		sent.clear();
		received.clear();
		delivered = 0;
		clockUsec = START_USEC;
	}

	// as SV_SendMessageToClient: Netchan_Transmit sends the message whole or
	// its first fragment, then the pacer starts counting
	void Send( const std::vector<unsigned char> &m, int rate ) {
		Netchan_Transmit( &server, (int)m.size(), m.data() );
		SV_FragmentsStarted( &server, &pacer, rate, clockUsec );
	}

	// as Com_Frame between server frames: wake up when the next fragment is
	// due, plus 'lateUsec(n)' for the n-th wake-up, until all are sent;
	// returns the number of wake-ups
	template <typename Late>
	int RunLoop( int rate, Late lateUsec ) {
		int		wakeups = 0;

		for ( ;; ) {
			const int64_t	wait = SV_SendDueFragments( &server, &pacer, rate, clockUsec );

			if ( wait < 0 ) {
				return wakeups;
			}
			EXPECT_GT( wait, 0 );
			clockUsec += SV_FragmentWaitMsec( wait ) * 1000 + lateUsec( wakeups );
			if ( ++wakeups > 100000 ) {
				ADD_FAILURE() << "the fragments never finish";
				return wakeups;
			}
		}
	}

	int RunLoop( int rate ) {
		return RunLoop( rate, []( int ) { return (int64_t)0; } );
	}

	// gives the packets sent so far to the client's netchan
	void Deliver() {
		for ( ; delivered < sent.size(); delivered++ ) {
			byte	buf[MAX_MSGLEN + 4];
			msg_t	msg;

			memset( &msg, 0, sizeof( msg ) );
			msg.data = buf;
			msg.maxsize = sizeof( buf );
			msg.cursize = (int)sent[delivered].data.size();
			memcpy( buf, sent[delivered].data.data(), msg.cursize );
			if ( Netchan_Process( &client, &msg ) ) {
				received.push_back( std::vector<unsigned char>( buf + msg.readcount, buf + msg.cursize ) );
			}
		}
	}
};

// ===========================================================================
// what a packet costs
// ===========================================================================

TEST( FragmentCost, CountsTheMessageBytesAndTheOverheadAtTheRate ) {
	// a full fragment at the usual rates
	EXPECT_EQ( SV_FragmentCostUsec( 1300, 90000 ), 1348LL * 1000000 / 90000 );	// 14.98 ms
	EXPECT_EQ( SV_FragmentCostUsec( 1300, 25000 ), 53920 );
	EXPECT_EQ( SV_FragmentCostUsec( 1300, 4000 ), 337000 );
	// the empty fragment that ends a message of a multiple of 1300 bytes
	EXPECT_EQ( SV_FragmentCostUsec( 0, 48000 ), 1000 );
	EXPECT_EQ( SV_FragmentCostUsec( -10, 48000 ), 1000 );
	// a rate of 0 counts as 1 byte per second instead of dividing by zero
	EXPECT_EQ( SV_FragmentCostUsec( 0, 0 ), 48LL * 1000000 );
}

TEST( FragmentCost, WaitsAreRoundedUpToTheMillisecond ) {
	EXPECT_EQ( SV_FragmentWaitMsec( -5 ), 0 );
	EXPECT_EQ( SV_FragmentWaitMsec( 0 ), 0 );
	EXPECT_EQ( SV_FragmentWaitMsec( 1 ), 1 );
	EXPECT_EQ( SV_FragmentWaitMsec( 1000 ), 1 );
	EXPECT_EQ( SV_FragmentWaitMsec( 1001 ), 2 );
	EXPECT_EQ( SV_FragmentWaitMsec( 14977 ), 15 );
	EXPECT_EQ( SV_FragmentWaitMsec( 999999 ), 1000 );
	EXPECT_EQ( SV_FragmentWaitMsec( 400000000 ), 1000 );
}

// ===========================================================================
// messages and fragments
// ===========================================================================

TEST_F( Fragments, AMessageSentWholeLeavesThePacerAlone ) {
	const std::vector<unsigned char>	m = MakeMessage( FRAGMENT_BYTES - 1, 1 );

	Send( m, 90000 );
	EXPECT_EQ( sent.size(), 1u );
	EXPECT_EQ( pacer.readyUsec, 0 );
	EXPECT_EQ( SV_SendDueFragments( &server, &pacer, 90000, clockUsec ), -1 );
	EXPECT_FALSE( SV_FragmentsHoldNextMessage( &server, &pacer, 90000, clockUsec ) );

	Deliver();
	ASSERT_EQ( received.size(), 1u );
	EXPECT_EQ( received[0], m );
}

// a gamestate as big as it gets, at every usual rate and far above
TEST_F( Fragments, AFullGamestateArrivesWholeAtTheClientsRate ) {
	const int	rates[] = { 1000, 4000, 25000, 50000, 90000, 1000000 };

	for ( int rate : rates ) {
		SetUp();
		const std::vector<unsigned char>	m = MakeMessage( 16000, rate );
		const int64_t						t0 = clockUsec;

		Send( m, rate );
		RunLoop( rate );
		Deliver();

		// 12 fragments of 1300 bytes and one of 400
		ASSERT_EQ( sent.size(), 13u ) << rate;
		ASSERT_EQ( received.size(), 1u ) << rate;
		EXPECT_EQ( received[0], m ) << rate;

		// each fragment leaves once the ones before it had their time, and
		// within the millisecond of the wake-up; the first one starts the
		// schedule a slack early, as the line was idle
		int64_t		due = t0 - FRAGMENT_RATE_SLACK_USEC;
		for ( size_t i = 1; i < sent.size(); i++ ) {
			due += SV_FragmentCostUsec( PayloadBytes( sent[i - 1] ), rate );
			EXPECT_GE( sent[i].usec, due ) << rate << " fragment " << i;
			EXPECT_LT( sent[i].usec, due + 1000 ) << rate << " fragment " << i;
		}
	}
}

TEST_F( Fragments, AtRate90000AGamestateTakes180Milliseconds ) {
	const std::vector<unsigned char>	m = MakeMessage( 16000, 7 );

	Send( m, 90000 );
	RunLoop( 90000 );
	ASSERT_EQ( sent.size(), 13u );

	// 12 full fragments of 14.98 ms each before the last one, against 12
	// server frames (600 ms at sv_fps 20) when they go one per frame
	const int64_t	took = sent.back().usec - sent.front().usec;
	EXPECT_GE( took, 12 * SV_FragmentCostUsec( 1300, 90000 ) - FRAGMENT_RATE_SLACK_USEC );
	EXPECT_LE( took, 12 * SV_FragmentCostUsec( 1300, 90000 ) );
}

// the netchan puts an empty fragment after a message of a multiple of the
// fragment size, so the client knows it ended
TEST_F( Fragments, AMultipleOfTheFragmentSizeEndsWithAnEmptyFragment ) {
	const int	lengths[] = { FRAGMENT_BYTES, 2 * FRAGMENT_BYTES };

	for ( int length : lengths ) {
		SetUp();
		const std::vector<unsigned char>	m = MakeMessage( length, length );

		Send( m, 25000 );
		RunLoop( 25000 );
		Deliver();

		ASSERT_EQ( sent.size(), (size_t)( length / FRAGMENT_BYTES + 1 ) );
		EXPECT_EQ( PayloadBytes( sent.back() ), 0 );
		ASSERT_EQ( received.size(), 1u );
		EXPECT_EQ( received[0], m );
		// the empty fragment still holds the line for the overhead
		EXPECT_GE( sent.back().usec - sent[sent.size() - 2].usec,
			SV_FragmentCostUsec( FRAGMENT_BYTES, 25000 ) - FRAGMENT_RATE_SLACK_USEC );
	}
}

// the timing changes, the packets do not: the same bytes as when the
// netchan sends every fragment at once (the [ISM] flush of 1.04 servers)
TEST_F( Fragments, ThePacketsAreTheOnesOfABurst ) {
	const std::vector<unsigned char>	a = MakeMessage( 9000, 3 );
	const std::vector<unsigned char>	b = MakeMessage( 200, 4 );
	const std::vector<unsigned char>	c = MakeMessage( 5200, 5 );
	std::vector<Packet>					paced, burst;

	// paced at 25000, with a message sent whole between two large ones
	Send( a, 25000 );
	RunLoop( 25000 );
	clockUsec = pacer.readyUsec;
	Send( b, 25000 );
	Send( c, 25000 );
	RunLoop( 25000 );
	paced = sent;

	// the same messages on a fresh channel, every fragment at once
	SetUp();
	Netchan_Transmit( &server, (int)a.size(), a.data() );
	while ( server.unsentFragments ) {
		Netchan_TransmitNextFragment( &server );
	}
	Netchan_Transmit( &server, (int)b.size(), b.data() );
	Netchan_Transmit( &server, (int)c.size(), c.data() );
	while ( server.unsentFragments ) {
		Netchan_TransmitNextFragment( &server );
	}
	burst = sent;

	ASSERT_EQ( paced.size(), burst.size() );
	for ( size_t i = 0; i < paced.size(); i++ ) {
		EXPECT_EQ( paced[i].data, burst[i].data ) << "packet " << i;
	}

	// and the client gets the three messages
	sent = paced;
	Deliver();
	ASSERT_EQ( received.size(), 3u );
	EXPECT_EQ( received[0], a );
	EXPECT_EQ( received[1], b );
	EXPECT_EQ( received[2], c );
}

// ===========================================================================
// the client's rate
// ===========================================================================

// over any run of packets, the line never carries more than the rate allows
// plus the slack, however late or early in their millisecond the server
// wakes up, and with long stalls (a busy server frame)
TEST_F( Fragments, LateWakeupsNeverExceedTheRate ) {
	const int	rates[] = { 4000, 25000, 90000, 400000, 10000000 };

	for ( int rate : rates ) {
		SetUp();
		unsigned	seed = (unsigned)rate;

		for ( int message = 0; message < 6; message++ ) {
			const std::vector<unsigned char>	m = MakeMessage( 2000 + message * 2700, seed );

			// the next message waits for the rate, as SV_SendClientMessages does
			while ( SV_FragmentsHoldNextMessage( &server, &pacer, rate, clockUsec ) ) {
				clockUsec += 1000;
			}
			Send( m, rate );
			RunLoop( rate, [&seed]( int n ) {
				seed = seed * 1103515245u + 12345u;
				// mostly up to 3 ms late, and one wake-up in 7 a 20 to 60 ms stall
				return (int64_t)( ( seed >> 16 ) % 3000 ) + ( n % 7 == 3 ? 20000 + ( seed >> 8 ) % 40000 : 0 );
			} );
		}

		Deliver();
		EXPECT_EQ( received.size(), 6u ) << rate;

		for ( size_t i = 0; i < sent.size(); i++ ) {
			int64_t		owed = 0;

			for ( size_t j = i + 1; j < sent.size(); j++ ) {
				owed += SV_FragmentCostUsec( PayloadBytes( sent[j - 1] ), rate );
				// the slack is the only advance the line ever gets
				ASSERT_LE( owed, sent[j].usec - sent[i].usec + FRAGMENT_RATE_SLACK_USEC )
					<< rate << " packets " << i << " to " << j;
			}
		}
	}
}

// a server that wakes up 100 ms late sends one fragment, not the backlog
TEST_F( Fragments, AStallDoesNotSendTheBacklogAtOnce ) {
	const std::vector<unsigned char>	m = MakeMessage( 12000, 9 );
	const int64_t						cost = SV_FragmentCostUsec( FRAGMENT_BYTES, 90000 );

	Send( m, 90000 );
	clockUsec += 100000;
	EXPECT_GT( SV_SendDueFragments( &server, &pacer, 90000, clockUsec ), cost - FRAGMENT_RATE_SLACK_USEC - 1 );
	ASSERT_EQ( sent.size(), 2u );
	EXPECT_EQ( sent[1].usec, clockUsec );

	RunLoop( 90000 );
	ASSERT_GE( sent.size(), 3u );
	EXPECT_GE( sent[2].usec - sent[1].usec, cost - FRAGMENT_RATE_SLACK_USEC );
}

// far above the usual rates a wake-up sends all the fragments the slack
// covers, instead of one per millisecond
TEST_F( Fragments, AHighRateSendsSeveralFragmentsPerWakeup ) {
	const std::vector<unsigned char>	m = MakeMessage( 16000, 11 );

	Send( m, 100000000 );
	EXPECT_EQ( RunLoop( 100000000 ), 0 );
	EXPECT_EQ( sent.size(), 13u );
	for ( size_t i = 0; i < sent.size(); i++ ) {
		EXPECT_EQ( sent[i].usec, START_USEC );
	}
}

// ===========================================================================
// the next message
// ===========================================================================

// SV_SendClientMessages sends no new message while fragments remain, then
// waits for the time the rate gives the last one
TEST_F( Fragments, TheNextMessageWaitsForTheLastFragmentAndItsTime ) {
	const std::vector<unsigned char>	m = MakeMessage( 3000, 13 );

	Send( m, 25000 );
	EXPECT_TRUE( SV_FragmentsHoldNextMessage( &server, &pacer, 25000, clockUsec ) );
	ASSERT_EQ( sent.size(), 1u );

	// the second fragment is due after the first one's time
	clockUsec += SV_FragmentCostUsec( FRAGMENT_BYTES, 25000 ) - FRAGMENT_RATE_SLACK_USEC - 1;
	EXPECT_TRUE( SV_FragmentsHoldNextMessage( &server, &pacer, 25000, clockUsec ) );
	EXPECT_EQ( sent.size(), 1u );
	clockUsec++;
	EXPECT_TRUE( SV_FragmentsHoldNextMessage( &server, &pacer, 25000, clockUsec ) );
	EXPECT_EQ( sent.size(), 2u );

	// the last one, 400 bytes
	clockUsec = pacer.readyUsec;
	EXPECT_TRUE( SV_FragmentsHoldNextMessage( &server, &pacer, 25000, clockUsec ) );
	ASSERT_EQ( sent.size(), 3u );
	EXPECT_FALSE( server.unsentFragments );
	EXPECT_EQ( PayloadBytes( sent[2] ), 400 );

	// on time, so the next message may go when its 400 bytes had their time
	const int64_t	free = clockUsec + SV_FragmentCostUsec( 400, 25000 );
	EXPECT_EQ( pacer.readyUsec, free );
	clockUsec = free - 1;
	EXPECT_TRUE( SV_FragmentsHoldNextMessage( &server, &pacer, 25000, clockUsec ) );
	clockUsec = free;
	EXPECT_FALSE( SV_FragmentsHoldNextMessage( &server, &pacer, 25000, clockUsec ) );
	EXPECT_EQ( sent.size(), 3u );

	Deliver();
	ASSERT_EQ( received.size(), 1u );
	EXPECT_EQ( received[0], m );
}

// a gamestate that goes out of the frame (SV_SendClientGameState from a
// client packet) right after the last fragment of a snapshot leaves its
// first fragment at once, and its second one waits for both
TEST_F( Fragments, AMessageSentWhileTheLineIsBusyQueuesBehind ) {
	const std::vector<unsigned char>	snapshot = MakeMessage( 1500, 15 );
	const std::vector<unsigned char>	gamestate = MakeMessage( 8000, 16 );

	Send( snapshot, 50000 );
	clockUsec = pacer.readyUsec;
	RunLoop( 50000 );
	ASSERT_EQ( sent.size(), 2u );
	const int64_t	busyUntil = pacer.readyUsec;

	ASSERT_GT( busyUntil, clockUsec );
	Send( gamestate, 50000 );
	EXPECT_EQ( sent.size(), 3u );
	EXPECT_EQ( SV_SendDueFragments( &server, &pacer, 50000, clockUsec ),
		busyUntil + SV_FragmentCostUsec( FRAGMENT_BYTES, 50000 ) - clockUsec );

	RunLoop( 50000 );
	Deliver();
	ASSERT_EQ( received.size(), 2u );
	EXPECT_EQ( received[0], snapshot );
	EXPECT_EQ( received[1], gamestate );
}

// a client that loses a fragment drops that message, as with 1.04 servers,
// and takes the next one
TEST_F( Fragments, ALostFragmentLosesOnlyItsMessage ) {
	const std::vector<unsigned char>	a = MakeMessage( 4000, 17 );
	const std::vector<unsigned char>	b = MakeMessage( 4000, 18 );

	Send( a, 90000 );
	RunLoop( 90000 );
	sent.erase( sent.begin() + 1 );
	clockUsec = pacer.readyUsec;
	Send( b, 90000 );
	RunLoop( 90000 );
	Deliver();

	ASSERT_EQ( received.size(), 1u );
	EXPECT_EQ( received[0], b );
}

} // namespace
