// test_sv_bot.cpp - the numbers a game module passes to the bots' side of the
// server: clients, entities, chat states, points of a debug polygon
//
// Links the real engine sources: src/server/sv_bot.cpp and the bot library
// (src/botlib). The memory they get has guard bytes on both sides, so that a
// write next to a block shows.

#include <gtest/gtest.h>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "server/server.h"
#include "game/botlib.h"
#include "mv_limits_stub.h"

// src/server/sv_bot_lifecycle.h and sv_bot_debug.h
extern int	bot_enable;
void		SV_BotInitBotLib( void );
int			BotImport_DebugPolygonCreate( int color, int numPoints, const vec3_t *points );

// ===========================================================================
// engine state and stubs
// ===========================================================================

serverStatic_t	svs;
server_t		sv;
vm_t			*gvm = NULL;
botlib_export_t	*botlib_export = NULL;

static cvar_t	maxclientsCvar;
cvar_t			*sv_maxclients = &maxclientsCvar;

namespace {

const int	kClients = 8;
const int	kDebugPolygons = 2;		// bot_maxdebugpolys; the library never uses the first one

// --- memory with guards -----------------------------------------------------

const int	kGuard = 8192;

std::map<byte *, int>	g_blocks;	// the size of each block, by the address its user has

byte *NewBlock( int size ) {
	byte	*block = (byte *)calloc( 1, kGuard + size + kGuard ) + kGuard;

	g_blocks[block] = size;
	return block;
}

void FreeBlock( byte *block ) {
	if ( !g_blocks.erase( block ) ) {
		throw std::runtime_error( "freed a block that is not one" );
	}
	free( block - kGuard );
}

void SetGuards( int value ) {
	for ( const auto &it : g_blocks ) {
		memset( it.first - kGuard, value, kGuard );
		memset( it.first + it.second, value, kGuard );
	}
}

bool GuardsHold( int value ) {
	for ( const auto &it : g_blocks ) {
		for ( int i = 0; i < kGuard; i++ ) {
			if ( it.first[i - kGuard] != value || it.first[it.second + i] != value ) {
				return false;
			}
		}
	}
	return true;
}

// Whether a call writes next to a block. Some only set bits, others only
// clear some: one value of the guards would miss the first or the second.
template <typename Call>
bool WritesOutside( Call call ) {
	bool	outside = false;

	for ( int value : { 0x00, 0xff } ) {
		SetGuards( value );
		call();
		outside = outside || !GuardsHold( value );
	}
	return outside;
}

std::vector<std::pair<int, std::string>>	g_commands;		// what the clients executed

} // namespace

void *Z_Malloc( int size, memtag_t, qboolean ) {
	return NewBlock( size );
}

void Z_Free( void *ptr ) {
	FreeBlock( (byte *)ptr );
}

int Z_MemSize( memtag_t ) {
	return 0;
}

#ifdef HUNK_DEBUG
void *Hunk_AllocDebug( int size, ha_pref, char *, char *, int ) {
	return NewBlock( size );
}
#else
void *Hunk_Alloc( int size, ha_pref ) {
	return NewBlock( size );
}
#endif

qboolean Hunk_CheckMark( void ) {
	return qfalse;
}

void QDECL Com_Printf( const char *, ... ) {
}

void QDECL Com_DPrintf( const char *, ... ) {
}

void QDECL Com_Error( errorParm_t, const char *fmt, ... ) {
	char	text[1024];
	va_list	ap;

	va_start( ap, fmt );
	vsnprintf( text, sizeof( text ), fmt, ap );
	va_end( ap );
	throw std::runtime_error( text );
}

cvar_t *Cvar_Get( const char *, const char *, int ) {
	static cvar_t	cvar;
	return &cvar;
}

int Cvar_VariableIntegerValue( const char *name ) {
	return strcmp( name, "bot_maxdebugpolys" ) ? 0 : kDebugPolygons;
}

void SV_ExecuteClientCommand( client_t *cl, const char *s, qboolean ) {
	g_commands.push_back( std::make_pair( (int)( cl - svs.clients ), std::string( s ) ) );
}

void SV_BenchBotSnapshotsReset( int ) {
}

// --- no files ---------------------------------------------------------------

int FS_FOpenFileByMode( const char *, fileHandle_t *f, fsMode_t, module_t ) {
	*f = 0;
	return -1;
}

int FS_FOpenFileByModeHash( const char *, fileHandle_t *f, fsMode_t, unsigned long *, module_t ) {
	*f = 0;
	return -1;
}

int FS_Read2( void *, int, fileHandle_t, module_t ) {
	throw std::runtime_error( "FS_Read2" );
}

int FS_Write( const void *, int, fileHandle_t, module_t ) {
	throw std::runtime_error( "FS_Write" );
}

int FS_Seek( fileHandle_t, int, int, module_t ) {
	throw std::runtime_error( "FS_Seek" );
}

void FS_FCloseFile( fileHandle_t, module_t ) {
	throw std::runtime_error( "FS_FCloseFile" );
}

// --- no map and no game module ----------------------------------------------

void SV_Trace( trace_t *, const vec3_t, const vec3_t, const vec3_t, const vec3_t, int, int, qboolean, int, int ) {
	throw std::runtime_error( "SV_Trace" );
}

void SV_ClipToEntity( trace_t *, const vec3_t, const vec3_t, const vec3_t, const vec3_t, int, int, qboolean ) {
	throw std::runtime_error( "SV_ClipToEntity" );
}

int SV_PointContents( const vec3_t, int ) {
	throw std::runtime_error( "SV_PointContents" );
}

qboolean SV_inPVS( const vec3_t, const vec3_t ) {
	throw std::runtime_error( "SV_inPVS" );
}

sharedEntity_t *SV_GentityNum( int ) {
	throw std::runtime_error( "SV_GentityNum" );
}

char *CM_EntityString( void ) {
	throw std::runtime_error( "CM_EntityString" );
}

int CM_NumInlineModels( void ) {
	throw std::runtime_error( "CM_NumInlineModels" );
}

clipHandle_t CM_InlineModel( int ) {
	throw std::runtime_error( "CM_InlineModel" );
}

void CM_ModelBounds( clipHandle_t, vec3_t, vec3_t ) {
	throw std::runtime_error( "CM_ModelBounds" );
}

intptr_t QDECL VM_Call( vm_t *, int, ... ) {
	throw std::runtime_error( "VM_Call" );
}

// ===========================================================================
// the tests
// ===========================================================================

namespace {

// the functions of the input interface that only take a client
const struct {
	const char	*name;
	void		(*ea_export_t::*function)( int client );
} kClientCalls[] = {
	{ "EA_Gesture", &ea_export_t::EA_Gesture },
	{ "EA_Talk", &ea_export_t::EA_Talk },
	{ "EA_Attack", &ea_export_t::EA_Attack },
	{ "EA_Alt_Attack", &ea_export_t::EA_Alt_Attack },
	{ "EA_ForcePower", &ea_export_t::EA_ForcePower },
	{ "EA_Use", &ea_export_t::EA_Use },
	{ "EA_Respawn", &ea_export_t::EA_Respawn },
	{ "EA_Crouch", &ea_export_t::EA_Crouch },
	{ "EA_MoveUp", &ea_export_t::EA_MoveUp },
	{ "EA_MoveDown", &ea_export_t::EA_MoveDown },
	{ "EA_MoveForward", &ea_export_t::EA_MoveForward },
	{ "EA_MoveBack", &ea_export_t::EA_MoveBack },
	{ "EA_MoveLeft", &ea_export_t::EA_MoveLeft },
	{ "EA_MoveRight", &ea_export_t::EA_MoveRight },
	{ "EA_Jump", &ea_export_t::EA_Jump },
	{ "EA_DelayedJump", &ea_export_t::EA_DelayedJump },
	{ "EA_ResetInput", &ea_export_t::EA_ResetInput },
};

class SvBot : public ::testing::Test {
protected:
	void SetUp() override {
		memset( &svs, 0, sizeof( svs ) );
		memset( &sv, 0, sizeof( sv ) );
		m_clients.resize( kClients );
		svs.clients = m_clients.data();
		maxclientsCvar.integer = kClients;
		g_commands.clear();
		bot_enable = 1;
		SV_BotInitBotLib();
		SetUpLibrary();
	}
	void TearDown() override {
		botlib_export->BotLibShutdown();
	}
	// as the game module does (BotInitLibrary)
	static void SetUpLibrary() {
		botlib_export->BotLibVarSet( "maxclients", va( "%i", kClients ) );
		botlib_export->BotLibVarSet( "maxentities", va( "%i", MAX_GENTITIES ) );
		ASSERT_EQ( BLERR_NOERROR, SV_BotLibSetup() );
	}
	static bot_input_t Input( int client ) {
		bot_input_t	input;

		memset( &input, 0x55, sizeof( input ) );
		botlib_export->ea.EA_GetInput( client, 0.05f, &input );
		return input;
	}

	std::vector<client_t>	m_clients;
};

TEST_F( SvBot, AnInputGoesToItsClientOnly ) {
	botlib_export->ea.EA_Attack( 3 );
	botlib_export->ea.EA_SelectWeapon( 3, 5 );

	EXPECT_EQ( ACTION_ATTACK, Input( 3 ).actionflags );
	EXPECT_EQ( 5, Input( 3 ).weapon );
	EXPECT_EQ( 0, Input( 2 ).actionflags );
	EXPECT_EQ( 0, Input( 2 ).weapon );
}

TEST_F( SvBot, InputsForNumbersThatAreNotClientsWriteNowhere ) {
	const ea_export_t	&ea = botlib_export->ea;
	const vec3_t		vec = { 1.0f, 2.0f, 3.0f };
	bot_input_t			input;

	for ( int client : { -1, kClients, kClients + 1 } ) {
		for ( const auto &call : kClientCalls ) {
			EXPECT_FALSE( WritesOutside( [&] { ( ea.*call.function )( client ); } ) ) << call.name << " for client " << client;
		}
		EXPECT_FALSE( WritesOutside( [&] { ea.EA_Action( client, ACTION_TALK ); } ) ) << "EA_Action for client " << client;
		EXPECT_FALSE( WritesOutside( [&] { ea.EA_SelectWeapon( client, 5 ); } ) ) << "EA_SelectWeapon for client " << client;
		EXPECT_FALSE( WritesOutside( [&] { ea.EA_Move( client, vec, 100.0f ); } ) ) << "EA_Move for client " << client;
		EXPECT_FALSE( WritesOutside( [&] { ea.EA_View( client, vec ); } ) ) << "EA_View for client " << client;
		EXPECT_FALSE( WritesOutside( [&] { ea.EA_GetInput( client, 0.05f, &input ); } ) ) << "EA_GetInput for client " << client;
	}
}

TEST_F( SvBot, TheInputOfANumberThatIsNotAClientIsEmpty ) {
	SetGuards( 0xff );
	botlib_export->ea.EA_Attack( kClients );
	botlib_export->ea.EA_SelectWeapon( kClients, 5 );

	const bot_input_t	input = Input( kClients );

	EXPECT_EQ( 0, input.actionflags );
	EXPECT_EQ( 0, input.weapon );
	EXPECT_EQ( 0.0f, input.speed );
}

TEST_F( SvBot, InputsWithoutTheLibraryAreIgnored ) {
	botlib_export->BotLibShutdown();

	for ( const auto &call : kClientCalls ) {
		EXPECT_NO_THROW( ( botlib_export->ea.*call.function )( 0 ) ) << call.name;
	}
	EXPECT_EQ( 0, Input( 0 ).actionflags );
}

TEST_F( SvBot, CommandsOnlyGoToClients ) {
	botlib_export->ea.EA_Command( 2, "team red" );
	botlib_export->ea.EA_Command( -1, "team red" );
	botlib_export->ea.EA_Command( kClients, "team red" );
	botlib_export->ea.EA_Say( kClients, "hello" );
	botlib_export->ea.EA_SayTeam( kClients, "hello" );

	ASSERT_EQ( 1u, g_commands.size() );
	EXPECT_EQ( 2, g_commands[0].first );
	EXPECT_EQ( "team red", g_commands[0].second );
}

// the library has maxentities entities: no map is loaded here, so a number
// that is one gets that far and no farther
TEST_F( SvBot, EntityNumbersEndBeforeMaxentities ) {
	bot_entitystate_t	state;

	memset( &state, 0, sizeof( state ) );
	EXPECT_EQ( BLERR_NOAASFILE, botlib_export->BotLibUpdateEntity( MAX_GENTITIES - 1, &state ) );
	EXPECT_EQ( BLERR_INVALIDENTITYNUMBER, botlib_export->BotLibUpdateEntity( MAX_GENTITIES, &state ) );
	EXPECT_EQ( BLERR_INVALIDENTITYNUMBER, botlib_export->BotLibUpdateEntity( -1, &state ) );
}

// the handles go from 1 to MAX_CLIENTS
TEST_F( SvBot, AShutdownFreesEveryChatState ) {
	for ( int i = 1; i <= MAX_CLIENTS; i++ ) {
		ASSERT_EQ( i, botlib_export->ai.BotAllocChatState() );
	}
	ASSERT_EQ( 0, botlib_export->ai.BotAllocChatState() );

	botlib_export->BotLibShutdown();
	SetUpLibrary();

	for ( int i = 1; i <= MAX_CLIENTS; i++ ) {
		EXPECT_EQ( i, botlib_export->ai.BotAllocChatState() );
	}
}

TEST_F( SvBot, ADebugPolygonWithTooManyPointsIsRefused ) {
	const std::vector<float>	floats( 3 * 200, 1.0f );
	const vec3_t				*points = (const vec3_t *)floats.data();

	EXPECT_FALSE( WritesOutside( [&] { EXPECT_EQ( 0, BotImport_DebugPolygonCreate( 1, 129, points ) ); } ) );
	EXPECT_EQ( 0, BotImport_DebugPolygonCreate( 1, -1, points ) );
	EXPECT_EQ( 1, BotImport_DebugPolygonCreate( 1, 128, points ) );
}

} // namespace
