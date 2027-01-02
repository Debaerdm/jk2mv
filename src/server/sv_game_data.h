// sv_game_data.h -- Game data location and setup
// Extracted from sv_game.cpp as part of aggressive server refactoring

#ifndef SV_GAME_DATA_H
#define SV_GAME_DATA_H

/*
===============
SV_LocateGameData

This and MVAPI_LocateGameData both set sv.num_entities, the count of the
module's two arrays and of sv.svEntities. The syscall has checked that its own
array is in the module's memory, the other one is checked here for the new
count.
===============
*/
void SV_LocateGameData( sharedEntity_t *gEnts, int numGEntities, int sizeofGEntity_t,
					   void *clients, int sizeofGameClient ) {
	if ( numGEntities < 0 || numGEntities > MV_MaxGEntities() ||
		( gEnts && sizeofGEntity_t < (int)sizeof(sharedEntity_t) ) ) {
		Com_Error( ERR_DROP, "SV_LocateGameData: incorrect game entity data" );
	}

	if (VM_GetGameversion(gvm) == VERSION_1_02) {
		if ( clients && sizeofGameClient < (int)sizeof(playerState15_t) ) {
			Com_Error( ERR_DROP, "SV_LocateGameData: incorrect player state data" );
		}
	} else {
		if ( clients && sizeofGameClient < (int)sizeof(playerState_t) ) {
			Com_Error( ERR_DROP, "SV_LocateGameData: incorrect player state data" );
		}
	}

	sv.gentities = gEnts;
	sv.gentitySize = sizeofGEntity_t;
	sv.num_entities = numGEntities;

	sv.gameClients = clients;
	sv.gameClientSize = sizeofGameClient;

	VM_LocateGameDataCheck( sv.gentitiesMV, sv.gentitySizeMV, sv.num_entities );
}

/*
===============
MVAPI_LocateGameData
===============
*/
qboolean MVAPI_LocateGameData(mvsharedEntity_t *mvEnts, int numGEntities, int sizeofmvsharedEntity_t) {
	if ( numGEntities < 0 || numGEntities > MV_MaxGEntities() ||
		( mvEnts && ( numGEntities == 0 || sizeofmvsharedEntity_t <= 0 ) ) ) {
		Com_Error( ERR_DROP, "MVAPI_LocateGameData: incorrect shared game entity data" );
	}

	sv.gentitiesMV = mvEnts;
	sv.gentitySizeMV = sizeofmvsharedEntity_t;
	sv.num_entities = numGEntities;

	VM_LocateGameDataCheck( sv.gentities, sv.gentitySize, sv.num_entities );

	return qfalse;
}

/*
====================
SV_MVAPI_ResetServerTime

Reset server time on map change
====================
*/
static qboolean SV_MVAPI_ResetServerTime(qboolean enable) {
	sv.resetServerTime = enable ? 1 : 2;
	return qfalse;
}

#endif // SV_GAME_DATA_H
