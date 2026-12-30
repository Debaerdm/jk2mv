// sv_snapshot_writer.h -- Snapshot writing and serialization
// Extracted from sv_snapshot.cpp as part of aggressive server refactoring

#ifndef SV_SNAPSHOT_WRITER_H
#define SV_SNAPSHOT_WRITER_H

/*
==================
SV_WriteSnapshot

The svc_snapshot of the client's frame, delta compressed against oldframe,
the frame of the message sent lastframe messages earlier, or whole without
oldframe
==================
*/
static void SV_WriteSnapshot( client_t *client, clientSnapshot_t *frame, clientSnapshot_t *oldframe,
							int lastframe, msg_t *msg ) {
	int					i;
	int					snapFlags;

	MSG_WriteByte (msg, svc_snapshot);

	// send over the current server time so the client can drift
	// its view of time to try to match
	if( client->oldServerTime ) {
		// The server has not yet got an acknowledgement of the
		// new gamestate from this client, so continue to send it
		// a time as if the server has not restarted. Note from
		// the client's perspective this time is strictly speaking
		// incorrect, but since it'll be busy loading a map at
		// the time it doesn't really matter.
		MSG_WriteLong (msg, sv.time + client->oldServerTime);
	} else {
		MSG_WriteLong (msg, sv.time);
	}

	// what we are delta'ing from
	MSG_WriteByte (msg, lastframe);

	snapFlags = svs.snapFlagServerBit;
	if ( client->rateDelayed ) {
		snapFlags |= SNAPFLAG_RATE_DELAYED;
	}
	if ( client->state != CS_ACTIVE ) {
		snapFlags |= SNAPFLAG_NOT_ACTIVE;
	}

	MSG_WriteByte (msg, snapFlags);

	// send over the areabits
	MSG_WriteByte (msg, frame->areabytes);
	MSG_WriteData (msg, frame->areabits, frame->areabytes);

	// delta encode the playerstate
	if ( oldframe ) {
		MSG_WriteDeltaPlayerstate( msg, &oldframe->ps, &frame->ps );
	} else {
		MSG_WriteDeltaPlayerstate( msg, NULL, &frame->ps );
	}

	// delta encode the entities
	SV_EmitPacketEntities (oldframe, frame, msg);

	// padding for rate debugging
	if ( sv_padPackets->integer ) {
		for ( i = 0 ; i < sv_padPackets->integer ; i++ ) {
			MSG_WriteByte (msg, svc_nop);
		}
	}
}

/*
==================
SV_WriteSnapshotToClient

Returns how the snapshot was encoded (SVSTAT_SNAP_*), for serverstats
==================
*/
static int SV_WriteSnapshotToClient( client_t *client, msg_t *msg ) {
	clientSnapshot_t	*frame, *oldframe;
	int					lastframe;
	int					encoding;

	// this is the snapshot we are creating
	frame = &client->frames[ client->netchan.outgoingSequence & PACKET_MASK ];

	// try to use a previous frame as the source for delta compressing the snapshot
	if ( client->deltaMessage <= 0 || client->state != CS_ACTIVE ) {
		// client is asking for a retransmit
		oldframe = NULL;
		lastframe = 0;
		encoding = SVSTAT_SNAP_FULL;
	} else if ( client->netchan.outgoingSequence - client->deltaMessage
		>= (PACKET_BACKUP - 3) ) {
		// client hasn't gotten a good message through in a long time
		Com_DPrintf ("%s: Delta request from out of date packet.\n", client->name);
		oldframe = NULL;
		lastframe = 0;
		encoding = SVSTAT_SNAP_FALLBACK;
	} else {
		// we have a valid snapshot to delta from
		oldframe = &client->frames[ client->deltaMessage & PACKET_MASK ];
		lastframe = client->netchan.outgoingSequence - client->deltaMessage;
		encoding = SVSTAT_SNAP_DELTA;

		// the snapshot's entities may still have rolled off the buffer, though
		if ( SV_SnapshotEntitiesRolledOff( oldframe->first_entity, svs.nextSnapshotEntities, svs.numSnapshotEntities ) ) {
			Com_DPrintf ("%s: Delta request from out of date entities.\n", client->name);
			oldframe = NULL;
			lastframe = 0;
			encoding = SVSTAT_SNAP_FALLBACK;
		} else if ( SV_DeltaBaseBeyondClientRing( client->frames, PACKET_MASK, client->deltaMessage, client->netchan.outgoingSequence ) ) {
			// or off the client's, which would drop the delta
			Com_DPrintf ("%s: Delta request from beyond the client's entities.\n", client->name);
			oldframe = NULL;
			lastframe = 0;
			encoding = SVSTAT_SNAP_FALLBACK;
		}
	}

	SV_WriteSnapshot( client, frame, oldframe, lastframe, msg );

	return encoding;
}

/*
==================
SV_UpdateServerCommandsToClient

(re)send all server commands the client hasn't acknowledged yet
==================
*/
void SV_UpdateServerCommandsToClient( client_t *client, msg_t *msg ) {
	SV_UpdateServerCommandsToClient( client, msg, qfalse );
}

qboolean SV_UpdateServerCommandsToClient( client_t *client, msg_t *msg, qboolean allowPartial ) {
	int		i;

	// write any unacknowledged serverCommands
	for ( i = client->reliableAcknowledge + 1 ; i <= client->reliableSequence ; i++ ) {
		// msg overflow checks for 4 byte internally; we want to write svc_servercommand (1 byte), the index (4 byte) and the string
		if ( sv_dynamicSnapshots->integer && allowPartial && msg->maxsize - msg->cursize - 4 < 1 + 4 + (int)strlen(client->reliableCommands[i & (MAX_RELIABLE_COMMANDS-1)]) ) {
			client->reliableSent = i - 1;
			return qfalse;
		}

		MSG_WriteByte( msg, svc_serverCommand );
		MSG_WriteLong( msg, i );
		MSG_WriteString( msg, client->reliableCommands[ i & (MAX_RELIABLE_COMMANDS-1) ] );
	}
	client->reliableSent = client->reliableSequence;
	return qtrue;
}

#endif // SV_SNAPSHOT_WRITER_H
