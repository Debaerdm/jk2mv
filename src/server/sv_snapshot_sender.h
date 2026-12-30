// sv_snapshot_sender.h -- Message sending and rate limiting
// Extracted from sv_snapshot.cpp as part of aggressive server refactoring

#ifndef SV_SNAPSHOT_SENDER_H
#define SV_SNAPSHOT_SENDER_H

/*
====================
SV_RateMsec

Return the number of msec a given size message is supposed
to take to clear, based on the current rate
====================
*/
#define	HEADER_RATE_BYTES	48		// include our header, IP header, and some overhead

static int SV_RateMsec( client_t *client, int messageSize ) {
	int		rate = SV_ClientRate( client );
	int		rateMsec;

	// individual messages will never be larger than fragment size
	if ( messageSize > 1500 ) {
		messageSize = 1500;
	}
	rateMsec = ( messageSize + HEADER_RATE_BYTES ) * 1000 / rate;

	return rateMsec;
}

/*
=======================
SV_SendMessageToClient

Called by SV_SendClientSnapshot and SV_SendClientGameState
=======================
*/
void SV_SendMessageToClient( msg_t *msg, client_t *client ) {
	int			rateMsec;

	// MW - my attempt to fix illegible server message errors caused by
	// packet fragmentation of initial snapshot.
	while(client->state&&client->netchan.unsentFragments)
	{
		// send additional message fragments if the last message
		// was too large to send at once
		Com_Printf ("[ISM]SV_SendClientGameState() [1] for %s, writing out old fragments\n", client->name);
		SV_Netchan_TransmitNextFragment(&client->netchan);
	}

	// record information about the message
	client->frames[client->netchan.outgoingSequence & PACKET_MASK].messageSize = msg->cursize;
	// With sv_pingFix enabled we use a time value that is not limited by sv_fps.
	client->frames[client->netchan.outgoingSequence & PACKET_MASK].messageSent = (sv_pingFix->integer ? Sys_Milliseconds() : svs.time);
	client->frames[client->netchan.outgoingSequence & PACKET_MASK].messageAcked = -1;

	// send the datagram
	SV_Netchan_Transmit( client, msg );

	// the other fragments of a large message follow at the client's rate
	if ( sv_fastFragments->integer ) {
		SV_FragmentsStarted( &client->netchan, &client->fragmentPacer, SV_ClientRate( client ), Sys_Microseconds() );
	}

	// set nextSnapshotTime based on rate and requested number of updates

	// local clients get snapshots every frame
	if ( client->netchan.remoteAddress.type == NA_LOOPBACK || Sys_IsLANAddress (client->netchan.remoteAddress) ) {
		client->nextSnapshotTime = svs.time - 1;
		return;
	}

	// normal rate / snapshotMsec calculation
	rateMsec = SV_RateMsec( client, msg->cursize );

	if ( rateMsec < client->snapshotMsec ) {
		// never send more packets than this, no matter what the rate is at
		rateMsec = client->snapshotMsec;
		client->rateDelayed = qfalse;
	} else {
		client->rateDelayed = qtrue;
	}

	client->nextSnapshotTime = svs.time + rateMsec;

	// don't pile up empty snapshots while connecting
	if ( client->state != CS_ACTIVE ) {
		// a gigantic connection message may have already put the nextSnapshotTime
		// more than a second away, so don't shorten it
		// do shorten if client is downloading
		if ( !*client->downloadName && client->nextSnapshotTime < svs.time + 1000 ) {
			client->nextSnapshotTime = svs.time + 1000;
		}
	}
}

/*
=============================================================================

sv_benchBotSnapshots: bot snapshots encoded as for human clients

Bots get no messages, the game reads their snapshots, so a load test with
bots leaves out the encoding (entity deltas and Huffman), the main cost of
each human client.  With sv_benchBotSnapshots 1, the snapshot built for a
bot is also written into the message a human client would get, counted in
serverstats and sv_statsLog, and dropped.  A bot is paced as
SV_SendMessageToClient paces a client with the bot's snaps (its userinfo
through sv_minSnaps, sv_maxSnaps and sv_enforceSnaps) and a rate that never
holds a snapshot back, and deltas from the last snapshot encoded for it,
as a client that acknowledges each snapshot before the next one.  That
state is kept here: nothing of the client changes.

=============================================================================
*/

typedef struct {
	qboolean			valid;			// base is the last snapshot encoded for the bot
	int					serverId;		// sv.serverId when it was encoded
	int					nextTime;		// svs.time when the next one is due
	clientSnapshot_t	base;			// its entities stay in the ring until they roll off
} svBenchBot_t;

static svBenchBot_t	svBenchBots[MAX_CLIENTS];

/*
=======================
SV_BenchBotSnapshotsReset

A bot takes the slot: its first snapshot is a full one, right away
=======================
*/
void SV_BenchBotSnapshotsReset( int clientNum ) {
	if ( clientNum >= 0 && clientNum < MAX_CLIENTS ) {
		svBenchBots[clientNum].valid = qfalse;
		svBenchBots[clientNum].nextTime = 0;
	}
}

/*
=======================
SV_BenchBotSnapshot

Writes the message a human client would get with the snapshot just built
for this bot into msg (the reliable commands aside: bots read them as they
come), when one is due, and counts it in serverstats. Returns how it was
encoded (SVSTAT_SNAP_*), or -1 when none was due or it didn't fit.
=======================
*/
int SV_BenchBotSnapshot( client_t *client, msg_t *msg ) {
	svBenchBot_t		*bench = &svBenchBots[client - svs.clients];
	clientSnapshot_t	*frame = &client->frames[client->netchan.outgoingSequence & PACKET_MASK];
	clientSnapshot_t	*oldframe;
	int					encoding, start;

	if ( bench->serverId != sv.serverId ) {
		// a new map or a map_restart: clients start again with a full snapshot
		bench->valid = qfalse;
		bench->serverId = sv.serverId;
		bench->nextTime = svs.time;
	}
	if ( svs.time < bench->nextTime ) {
		return -1;
	}
	bench->nextTime = svs.time + 1000 / SV_ClientSnaps( client );

	if ( !bench->valid ) {
		oldframe = NULL;
		encoding = SVSTAT_SNAP_FULL;
	} else if ( SV_SnapshotEntitiesRolledOff( bench->base.first_entity, svs.nextSnapshotEntities, svs.numSnapshotEntities ) ) {
		oldframe = NULL;
		encoding = SVSTAT_SNAP_FALLBACK;
	} else {
		oldframe = &bench->base;
		encoding = SVSTAT_SNAP_DELTA;
	}

	MSG_WriteLong( msg, client->lastClientCommand );
	start = msg->cursize;
	SV_WriteSnapshot( client, frame, oldframe, oldframe ? 1 : 0, msg );
	if ( msg->overflowed ) {
		// dropped, as SV_SendClientSnapshot drops it: the next one deltas
		// from the same base
		return -1;
	}

	SVStats_AddSnapshot( &svStats.pending, encoding, msg->cursize - start, frame->num_entities );
	bench->base = *frame;
	bench->valid = qtrue;
	return encoding;
}

/*
=======================
SV_SendClientSnapshotTimed

timeBuild puts the building in the snapbuild stage of serverstats. Only
SV_SendClientMessages asks for it: the other callers run inside a packet
(SV_VerifyPaks_f), whose time includes the building, or at shutdown. It
also encodes the bots' snapshots for sv_benchBotSnapshots, whose time goes
in the snapsend stage as the encoding of the other clients does.
=======================
*/
static void SV_SendClientSnapshotTimed( client_t *client, qboolean timeBuild ) {
	byte		msg_buf[MAX_MSGLEN];
	msg_t		msg;
	msg_t		msgBak;
	int			encoding, entities, snapshotBytes;

	// build the snapshot
	if ( timeBuild ) {
		const int64_t buildStart = Sys_Microseconds();

		SV_BuildClientSnapshot( client );
		SV_StatsLap( SVSTAT_SNAPBUILD, buildStart );
	} else {
		SV_BuildClientSnapshot( client );
	}

	// server-side demos get it too, bots included
	SV_DemoClientSnapshot( client );

	// bots need to have their snapshots build, but
	// the query them directly without needing to be sent
	if ( client->gentity && client->gentity->r.svFlags & SVF_BOT ) {
		if ( timeBuild && sv_benchBotSnapshots->integer ) {
			MSG_Init( &msg, msg_buf, sizeof( msg_buf ) );
			msg.allowoverflow = qtrue;
			SV_BenchBotSnapshot( client, &msg );
		}
		return;
	}

	MSG_Init (&msg, msg_buf, sizeof(msg_buf));
	msg.allowoverflow = qtrue;

	// NOTE, MRE: all server->client messages now acknowledge
	// let the client know which reliable clientCommands we have received
	MSG_WriteLong( &msg, client->lastClientCommand );

	// (re)send any reliable server commands
	if ( !SV_UpdateServerCommandsToClient(client, &msg, qtrue) ) {
		// If we can't fit all commands in a single message send what we got and
		// don't even try to send entities
		SV_SendMessageToClient( &msg, client );
		return;
	}

	// Backup the msg state in case the snapshot would overflow it
	memcpy( &msgBak, &msg, sizeof(msgBak) );

	// send over all the relevant entityState_t
	// and the playerState_t
	encoding = SV_WriteSnapshotToClient( client, &msg );
	entities = client->frames[client->netchan.outgoingSequence & PACKET_MASK].num_entities;
	// serverstats counts the snapshot alone, without the reliable commands
	// before it and the download data after it
	snapshotBytes = msg.cursize - msgBak.cursize;

	if ( sv_dynamicSnapshots->integer && msg.overflowed && !msgBak.overflowed ) {
		// The entity states were too much and the message overflowed. So send
		// the old state of the message from before we tried to append the
		// entity states. As the net code doesn't send the msg_buf content after
		// the current size of the message we don't have to clear anything and
		// we can just use the old msg values (which point to the updated buffer).
		SV_SendMessageToClient( &msgBak, client );
		return;
	}

	// Backup the msg state in case the download would overflow it
	memcpy( &msgBak, &msg, sizeof(msgBak) );

	// Add any download data if the client is downloading
	SV_WriteDownloadToClient( client, &msg );

	if ( sv_dynamicSnapshots->integer && msg.overflowed && !msgBak.overflowed ) {
		// Downloads usually don't happen in situations that are likely to have
		// message overflows, but let's make sure and apply the same logic we
		// used for the entity states.
		SVStats_AddSnapshot( &svStats.pending, encoding, snapshotBytes, entities );
		SV_SendMessageToClient( &msgBak, client );
		return;
	}

	// check for overflow
	if ( msg.overflowed ) {
		Com_Printf ("WARNING: msg overflowed for %s\n", client->name);
		MSG_Clear (&msg);
	} else {
		SVStats_AddSnapshot( &svStats.pending, encoding, snapshotBytes, entities );
	}

	SV_SendMessageToClient( &msg, client );
}

/*
=======================
SV_SendClientSnapshot

Also called by SV_FinalMessage, and by SV_VerifyPaks_f for an unpure client
=======================
*/
void SV_SendClientSnapshot( client_t *client ) {
	SV_SendClientSnapshotTimed( client, qfalse );
}

/*
=======================
SV_SendClientMessages
=======================
*/
void SV_SendClientMessages( void ) {
	int			i;
	client_t	*c;

	// send a message to each connected client
	for (i=0, c = svs.clients ; i < sv_maxclients->integer ; i++, c++) {
		if (!c->state) {
			continue;		// not connected
		}

		// the rest of a large message leaves at the client's rate, here and
		// between frames (SV_SendQueuedFragments). The next message waits for
		// its last fragment and the time the rate gives it.
		if ( sv_fastFragments->integer &&
			SV_FragmentsHoldNextMessage( &c->netchan, &c->fragmentPacer, SV_ClientRate( c ), Sys_Microseconds() ) ) {
			continue;
		}

		if ( svs.time < c->nextSnapshotTime ) {
			continue;		// not time yet
		}

		// send additional message fragments if the last message
		// was too large to send at once (sv_fastFragments 0)
		if ( c->netchan.unsentFragments ) {
			c->nextSnapshotTime = svs.time +
				SV_RateMsec( c, c->netchan.unsentLength - c->netchan.unsentFragmentStart );
			SV_Netchan_TransmitNextFragment( &c->netchan );
			continue;
		}

		if ( sv.vmPlayerSnapshots && !VM_Call(gvm, GAME_MVAPI_PLAYERSNAPSHOT, i) ) {
			continue;
		}

		// generate and send a new message
		SV_SendClientSnapshotTimed( c, qtrue );
	}

	if ( sv.vmPlayerSnapshots ) {
		VM_Call( gvm, GAME_MVAPI_PLAYERSNAPSHOT, -1 );
	}
}

/*
=======================
SV_SendQueuedFragments

Sends the fragments of large messages that the clients' rates allow now.
Com_Frame calls it while it waits for the next frame and sleeps no longer
than the milliseconds it returns, until the next fragment is due; -1 when
none waits.
=======================
*/
int SV_SendQueuedFragments( void ) {
	int			i;
	client_t	*c;
	int64_t		next = -1;

	if ( !com_sv_running || !com_sv_running->integer || !svs.clients ||
		!sv_fastFragments || !sv_fastFragments->integer ) {
		return -1;
	}

	for ( i = 0, c = svs.clients ; i < sv_maxclients->integer ; i++, c++ ) {
		int64_t		wait;

		if ( !c->state || !c->netchan.unsentFragments ) {
			continue;
		}

		wait = SV_SendDueFragments( &c->netchan, &c->fragmentPacer, SV_ClientRate( c ), Sys_Microseconds() );
		if ( wait >= 0 && ( next < 0 || wait < next ) ) {
			next = wait;
		}
	}

	return next < 0 ? -1 : SV_FragmentWaitMsec( next );
}

#endif // SV_SNAPSHOT_SENDER_H
