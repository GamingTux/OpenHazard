// OpenHazard Restored Cut Content Module (g_restoreCutContent)
//
// Runtime-only restoration of cut singleplayer content without modifying retail .pk3/.bsp files:
//   - borg3     : Cut 3rd Lt. Foster "Mercy Kill" path (cinema_findfoster_killed + cinema_foster_killedfoster)
//                 with full cross-level campaign consistency (borg5, borg6, forgeboss, voy13).
//   - forgeboss : Cut Borg & assimilated Foster finale intervention (spawnborg / borgbattle / fosterborgdead)
//                 with both retail voice branches (EN & DE) and softlock failsafe.
//   - voy16     : Restored interactive Doctor dialogue (voy16/needhealth).
//   - cheats    : 'give bonusweapons' unlocking all 8 cut/NPC weapons with first-person viewmodels.

#include "g_restored.h"
#include "g_functions.h"
#include "objectives.h"

extern qboolean G_ParseSpawnVars( char **data );
extern void     G_SpawnGEntityFromSpawnVars( void );
extern void     CG_RegisterWeapon( int weaponNum );

// Per-level runtime state for restored sequences (reset on every map load)
static struct
{
	// forgeboss Borg intervention state machine
	qboolean fbTriggered;      // vohrsoth_battlescript has fired
	qboolean fbBorgSpawned;    // oh_run_spawnborg has been triggered
	qboolean fbLeaderCollapsed;// fosterborg / borg1 dramatic collapse triggered
	qboolean fbBattleFinished; // forgeboss/borgbattle has run (Phase 2 1v1 unlocked)
	int      fbSpawnTime;      // level.time to fire oh_run_spawnborg
	int      fbFailsafeTime;   // level.time failsafe to force borgbattle
} s_restored;

void OH_Restored_ResetLevelState( void )
{
	memset( &s_restored, 0, sizeof( s_restored ) );
}

static void OH_SetOrAddSpawnVar( char *spawnVars[][2], int *numSpawnVars, int maxSpawnVars,
                                 const char *key, const char *val )
{
	for ( int i = 0; i < *numSpawnVars; i++ )
	{
		if ( !Q_stricmp( spawnVars[i][0], key ) )
		{
			spawnVars[i][1] = G_NewString( val );
			return;
		}
	}
	if ( *numSpawnVars < maxSpawnVars )
	{
		spawnVars[*numSpawnVars][0] = G_NewString( key );
		spawnVars[*numSpawnVars][1] = G_NewString( val );
		(*numSpawnVars)++;
	}
}

static void OH_SpawnEntityBlock( const char *entityText )
{
	char *cursor = (char *)entityText;
	while ( G_ParseSpawnVars( &cursor ) )
	{
		G_SpawnGEntityFromSpawnVars();
	}
}

void OH_Restored_PatchSpawnVars( const char *classname, const char *targetname,
                                 const char *npc_targetname,
                                 char *spawnVars[][2], int *numSpawnVars, int maxSpawnVars )
{
	if ( !g_restoreCutContent || !g_restoreCutContent->integer || !classname || !classname[0] )
	{
		return;
	}

	// borg3: Make Foster on the assimilation table shootable for the cut 3rd path (mercy kill).
	// Retain bit 8 (NO_DMODEL), add bit 16 (NO_SMOKE) and bit 2048 (NO_EXPLOSION).
	if ( !Q_stricmp( level.mapname, "borg3" ) &&
	     !Q_stricmp( classname, "misc_model_breakable" ) &&
	     targetname && !Q_stricmp( targetname, "foster" ) )
	{
		OH_SetOrAddSpawnVar( spawnVars, numSpawnVars, maxSpawnVars, "health", "40" );
		OH_SetOrAddSpawnVar( spawnVars, numSpawnVars, maxSpawnVars, "spawnflags", "2072" ); // 8 | 16 | 2048
		return;
	}

	// voy16: Restore unused interactive Doctor medical callout (voy16/needhealth.ibi).
	if ( !Q_stricmp( level.mapname, "voy16" ) &&
	     !Q_stricmp( classname, "NPC_Doctor" ) &&
	     ( ( npc_targetname && !Q_stricmp( npc_targetname, "doc" ) ) ||
	       ( targetname && !Q_stricmp( targetname, "doc" ) ) ) )
	{
		OH_SetOrAddSpawnVar( spawnVars, numSpawnVars, maxSpawnVars, "usescript", "voy16/needhealth" );
		return;
	}
}

void OH_Restored_SpawnMapEntities( void )
{
	if ( !g_restoreCutContent || !g_restoreCutContent->integer )
	{
		return;
	}

	// borg3: Inject the missing target_scriptrunner "t276" that Foster's entity still targets.
	if ( !Q_stricmp( level.mapname, "borg3" ) )
	{
		static const char borg3FosterRunner[] =
			"{\n"
			"\"classname\" \"target_scriptrunner\"\n"
			"\"targetname\" \"t276\"\n"
			"\"usescript\" \"borg3/cinema_findfoster_killed\"\n"
			"\"origin\" \"692 -1250 360\"\n"
			"}\n";
		OH_SpawnEntityBlock( borg3FosterRunner );
		// Precache the mercy-kill dialogue lines so there is no mid-scene audio hitch.
		G_SoundIndex( "sound/voice/jurot/borg3/killedhim.mp3" );
		G_SoundIndex( "sound/voice/seven/borg3/nochoice.mp3" );
		G_SoundIndex( "sound/voice/seven/borg3/mustcontinue.mp3" );
		return;
	}

	// forgeboss: Inject the cut Borg & assimilated Foster finale intervention squad,
	// beam-in/out FX, counter, and script runners for spawnborg.IBI & borgbattle.IBI.
	if ( !Q_stricmp( level.mapname, "forgeboss" ) )
	{
		static const char forgebossBorgEnts[] =
			// Assimilated Lt. Foster (spawned if OBJ_FOSTERLIVES == FAILED)
			"{\n"
			"\"classname\" \"NPC_borg\"\n"
			"\"npc_type\" \"fosterborg\"\n"
			"\"npc_targetname\" \"fosterborg\"\n"
			"\"spawnscript\" \"common/invisible\"\n"
			"\"deathscript\" \"forgeboss/fosterborgdead\"\n"
			"\"spawnflags\" \"36\"\n"
			"\"angle\" \"10\"\n"
			"\"origin\" \"16 -128 32\"\n"
			"}\n"
			"{\n"
			"\"classname\" \"fx_crew_beam_in\"\n"
			"\"type\" \"2\"\n"
			"\"targetname\" \"fosterborgbeamin\"\n"
			"\"target\" \"fosterborg\"\n"
			"\"origin\" \"16 -128 24\"\n"
			"}\n"
			"{\n"
			"\"classname\" \"fx_crew_beam_in\"\n"
			"\"type\" \"2\"\n"
			"\"spawnflags\" \"1\"\n"
			"\"targetname\" \"fosterborgbeamout\"\n"
			"\"target\" \"fosterborg\"\n"
			"\"origin\" \"16 -128 24\"\n"
			"}\n"
			// Generic lead Borg drone (spawned if Foster was saved or killed)
			"{\n"
			"\"classname\" \"NPC_borg\"\n"
			"\"npc_targetname\" \"borg1\"\n"
			"\"spawnscript\" \"common/invisible\"\n"
			"\"deathscript\" \"forgeboss/fosterborgdead\"\n"
			"\"spawnflags\" \"36\"\n"
			"\"angle\" \"10\"\n"
			"\"origin\" \"16 -128 32\"\n"
			"}\n"
			"{\n"
			"\"classname\" \"fx_crew_beam_in\"\n"
			"\"type\" \"2\"\n"
			"\"targetname\" \"borg1beamin\"\n"
			"\"target\" \"borg1\"\n"
			"\"origin\" \"16 -128 24\"\n"
			"}\n"
			"{\n"
			"\"classname\" \"fx_crew_beam_in\"\n"
			"\"type\" \"2\"\n"
			"\"spawnflags\" \"1\"\n"
			"\"targetname\" \"borg1beamout\"\n"
			"\"target\" \"borg1\"\n"
			"\"origin\" \"16 -128 24\"\n"
			"}\n"
			// Escort Borg drones (borg2..borg5) fighting vohrsoth2
			"{\n"
			"\"classname\" \"NPC_borg\"\n"
			"\"npc_targetname\" \"borg2\"\n"
			"\"spawnscript\" \"common/invisible\"\n"
			"\"NPC_target\" \"borgcounter\"\n"
			"\"spawnflags\" \"36\"\n"
			"\"angle\" \"-15\"\n"
			"\"origin\" \"-24 24 32\"\n"
			"}\n"
			"{\n"
			"\"classname\" \"fx_crew_beam_in\"\n"
			"\"type\" \"2\"\n"
			"\"targetname\" \"borg2beamin\"\n"
			"\"target\" \"borg2\"\n"
			"\"origin\" \"-24 24 24\"\n"
			"}\n"
			"{\n"
			"\"classname\" \"fx_crew_beam_in\"\n"
			"\"type\" \"2\"\n"
			"\"spawnflags\" \"1\"\n"
			"\"targetname\" \"borg2beamout\"\n"
			"\"target\" \"borg2\"\n"
			"\"origin\" \"-24 24 24\"\n"
			"}\n"
			"{\n"
			"\"classname\" \"NPC_borg\"\n"
			"\"npc_targetname\" \"borg3\"\n"
			"\"spawnscript\" \"common/invisible\"\n"
			"\"NPC_target\" \"borgcounter\"\n"
			"\"spawnflags\" \"36\"\n"
			"\"angle\" \"-30\"\n"
			"\"origin\" \"120 48 32\"\n"
			"}\n"
			"{\n"
			"\"classname\" \"fx_crew_beam_in\"\n"
			"\"type\" \"2\"\n"
			"\"targetname\" \"borg3beamin\"\n"
			"\"target\" \"borg3\"\n"
			"\"origin\" \"120 48 24\"\n"
			"}\n"
			"{\n"
			"\"classname\" \"fx_crew_beam_in\"\n"
			"\"type\" \"2\"\n"
			"\"spawnflags\" \"1\"\n"
			"\"targetname\" \"borg3beamout\"\n"
			"\"target\" \"borg3\"\n"
			"\"origin\" \"120 48 24\"\n"
			"}\n"
			"{\n"
			"\"classname\" \"NPC_borg\"\n"
			"\"npc_targetname\" \"borg4\"\n"
			"\"spawnscript\" \"common/invisible\"\n"
			"\"NPC_target\" \"borgcounter\"\n"
			"\"spawnflags\" \"36\"\n"
			"\"angle\" \"25\"\n"
			"\"origin\" \"144 -128 32\"\n"
			"}\n"
			"{\n"
			"\"classname\" \"fx_crew_beam_in\"\n"
			"\"type\" \"2\"\n"
			"\"targetname\" \"borg4beamin\"\n"
			"\"target\" \"borg4\"\n"
			"\"origin\" \"144 -128 24\"\n"
			"}\n"
			"{\n"
			"\"classname\" \"fx_crew_beam_in\"\n"
			"\"type\" \"2\"\n"
			"\"spawnflags\" \"1\"\n"
			"\"targetname\" \"borg4beamout\"\n"
			"\"target\" \"borg4\"\n"
			"\"origin\" \"144 -128 24\"\n"
			"}\n"
			"{\n"
			"\"classname\" \"NPC_borg\"\n"
			"\"npc_targetname\" \"borg5\"\n"
			"\"spawnscript\" \"common/invisible\"\n"
			"\"NPC_target\" \"borgcounter\"\n"
			"\"spawnflags\" \"36\"\n"
			"\"angle\" \"15\"\n"
			"\"origin\" \"-48 -144 32\"\n"
			"}\n"
			"{\n"
			"\"classname\" \"fx_crew_beam_in\"\n"
			"\"type\" \"2\"\n"
			"\"targetname\" \"borg5beamin\"\n"
			"\"target\" \"borg5\"\n"
			"\"origin\" \"-48 -144 24\"\n"
			"}\n"
			"{\n"
			"\"classname\" \"fx_crew_beam_in\"\n"
			"\"type\" \"2\"\n"
			"\"spawnflags\" \"1\"\n"
			"\"targetname\" \"borg5beamout\"\n"
			"\"target\" \"borg5\"\n"
			"\"origin\" \"-48 -144 24\"\n"
			"}\n"
			// Counter & script runners
			"{\n"
			"\"classname\" \"target_counter\"\n"
			"\"targetname\" \"borgcounter\"\n"
			"\"count\" \"5\"\n"
			"\"target\" \"oh_run_borgbattle\"\n"
			"\"origin\" \"388 -600 12\"\n"
			"}\n"
			"{\n"
			"\"classname\" \"target_scriptrunner\"\n"
			"\"targetname\" \"oh_run_spawnborg\"\n"
			"\"usescript\" \"forgeboss/spawnborg\"\n"
			"\"origin\" \"388 -580 12\"\n"
			"}\n"
			"{\n"
			"\"classname\" \"target_scriptrunner\"\n"
			"\"targetname\" \"oh_run_borgbattle\"\n"
			"\"usescript\" \"forgeboss/borgbattle\"\n"
			"\"origin\" \"388 -560 12\"\n"
			"}\n";
		OH_SpawnEntityBlock( forgebossBorgEnts );

		// Precache all restored finale Borg/Foster voice lines (EN & DE auto-resolved by engine)
		G_SoundIndex( "sound/voice/munro/forgeboss/foster.mp3" );
		G_SoundIndex( "sound/voice/munro/forgeboss/foster2.mp3" );
		G_SoundIndex( "sound/voice/foster/forgeboss/anarchy.mp3" );
		G_SoundIndex( "sound/voice/foster/forgeboss/destroyseed.mp3" );
		G_SoundIndex( "sound/voice/foster/forgeboss/finishit.mp3" );
		G_SoundIndex( "sound/voice/borg/forgeboss/lifeform.mp3" );
		G_SoundIndex( "sound/voice/borg/forgeboss/futile.mp3" );
		G_SoundIndex( "sound/voice/tarlus/forgeboss/laugh.mp3" );
		return;
	}
}

static void OH_DisableTargetsByName( const char *name )
{
	gentity_t *ent = NULL;
	while ( ( ent = G_Find( ent, FOFS( targetname ), (char *)name ) ) != NULL )
	{
		ent->svFlags |= SVF_INACTIVE;
		ent->e_UseFunc = useF_NULL;
		ent->e_TouchFunc = touchF_NULL;
	}
}

qboolean OH_Restored_HandleBreakableDie( gentity_t *self, gentity_t *attacker )
{
	if ( !g_restoreCutContent || !g_restoreCutContent->integer )
	{
		return qfalse;
	}

	if ( Q_stricmp( level.mapname, "borg3" ) != 0 ||
	     !self->targetname || Q_stricmp( self->targetname, "foster" ) != 0 )
	{
		return qfalse;
	}

	// Clean non-explosive mercy-kill death: leave Foster motionless on the table,
	// stop moans/screams, lock out the rescue trigger, record OBJECTIVE_STAT_KILLED,
	// and fire target "t276" -> borg3/cinema_findfoster_killed.ibi.
	self->s.frame = self->startFrame = self->endFrame = 0;
	self->svFlags &= ~SVF_ANIMATING;
	self->health = 0;
	self->takedamage = qfalse;
	self->e_PainFunc = painF_NULL;
	self->e_DieFunc  = dieF_NULL;
	self->s.solid = 0;
	self->contents = 0;
	self->clipmask = 0;
	gi.linkentity( self );

	G_Sound( self, G_SoundIndex( "sound/voice/foster/borg3/scream4.mp3" ) );

	// Prevent rescuing/beaming out Foster after mercy-killing him
	OH_DisableTargetsByName( "savefoster" );
	OH_DisableTargetsByName( "act_savefoster" );
	OH_DisableTargetsByName( "fosteryes" );
	OH_DisableTargetsByName( "fostermoan" );
	OH_DisableTargetsByName( "fosterscreams" );

	if ( level.clients && level.clients[0].pers.connected == CON_CONNECTED )
	{
		level.clients[0].sess.mission_objectives[OBJ_FOSTERLIVES].status = OBJECTIVE_STAT_KILLED;
	}

	if ( self->target )
	{
		G_UseTargets( self, attacker ? attacker : &g_entities[0] );
	}

	return qtrue;
}

static gentity_t *OH_FindByAnyTargetName( const char *name )
{
	gentity_t *ent = G_Find( NULL, FOFS( targetname ), (char *)name );
	if ( !ent )
		ent = G_Find( NULL, FOFS( script_targetname ), (char *)name );
	if ( !ent )
		ent = G_Find( NULL, FOFS( NPC_targetname ), (char *)name );
	return ent;
}

static void OH_TriggerRunner( const char *runnerName )
{
	gentity_t *runner = G_Find( NULL, FOFS( targetname ), (char *)runnerName );
	if ( runner && runner->e_UseFunc != useF_NULL )
	{
		GEntity_UseFunc( runner, &g_entities[0], &g_entities[0] );
	}
}

void OH_Restored_OnScriptRun( const char *scriptName )
{
	if ( !g_restoreCutContent || !g_restoreCutContent->integer || !scriptName )
	{
		return;
	}

	if ( !Q_stricmp( level.mapname, "forgeboss" ) )
	{
		// When midbattle1 hands off into Phase 2 (forgeboss/vohrsoth_battlescript),
		// arm the cut Borg/Foster intervention 1.5s later so the cutscene fade finishes first.
		if ( !s_restored.fbTriggered &&
		     ( !Q_stricmp( scriptName, "forgeboss/vohrsoth_battlescript" ) ||
		       !Q_stricmp( scriptName, Q3_SCRIPT_DIR "/forgeboss/vohrsoth_battlescript" ) ) )
		{
			s_restored.fbTriggered = qtrue;
			s_restored.fbSpawnTime = level.time + 1500;
		}
		else if ( !Q_stricmp( scriptName, "forgeboss/borgbattle" ) ||
		          !Q_stricmp( scriptName, Q3_SCRIPT_DIR "/forgeboss/borgbattle" ) )
		{
			s_restored.fbBattleFinished = qtrue;
		}
	}
}

void OH_Restored_RunFrame( void )
{
	if ( !g_restoreCutContent || !g_restoreCutContent->integer )
	{
		return;
	}

	if ( Q_stricmp( level.mapname, "forgeboss" ) != 0 )
	{
		return;
	}

	if ( !s_restored.fbTriggered || s_restored.fbBattleFinished )
	{
		return;
	}

	// Step 1: Fire forgeboss/spawnborg once the Phase-2 transition settles
	if ( !s_restored.fbBorgSpawned && level.time >= s_restored.fbSpawnTime )
	{
		s_restored.fbBorgSpawned  = qtrue;
		s_restored.fbFailsafeTime = level.time + 45000; // 45s guaranteed softlock failsafe
		OH_TriggerRunner( "oh_run_spawnborg" );
		return;
	}

	if ( !s_restored.fbBorgSpawned )
	{
		return;
	}

	// Keep vohrsoth2 alive until borgbattle.IBI hands back the 1v1 finale + bossdeath script
	gentity_t *boss = OH_FindByAnyTargetName( "vohrsoth2" );
	if ( boss && boss->inuse && boss->health > 0 && boss->health < 100 )
	{
		boss->health = 100;
	}

	// Step 2: Because spawnborg.IBI sets SET_UNDYING true on fosterborg / borg1 so they
	// survive at 1 HP to speak in borgbattle.IBI, watch for HP <= 2 to trigger their collapse.
	if ( !s_restored.fbLeaderCollapsed )
	{
		const char *leaderNames[2] = { "fosterborg", "borg1" };
		for ( int i = 0; i < 2; i++ )
		{
			gentity_t *ldr = OH_FindByAnyTargetName( leaderNames[i] );
			if ( ldr && ldr->inuse && !( ldr->s.eFlags & EF_NODRAW ) && ldr->health <= 2 )
			{
				s_restored.fbLeaderCollapsed = qtrue;
				ICARUS_RunScript( ldr, "forgeboss/fosterborgdead" );
				break;
			}
		}
	}

	// Step 3: Check if all 4 escort Borg drones have fallen OR failsafe timer elapsed
	static const char *escortNames[4] = { "borg2", "borg3", "borg4", "borg5" };
	int escortsAlive = 0;
	for ( int i = 0; i < 4; i++ )
	{
		gentity_t *d = OH_FindByAnyTargetName( escortNames[i] );
		if ( d && d->inuse && !( d->s.eFlags & EF_NODRAW ) && d->health > 0 )
		{
			escortsAlive++;
		}
	}

	// Wait at least 8s after spawnborg so the initial dialogue finishes before checking escort wipe
	const qboolean dialogueDone = ( level.time >= s_restored.fbSpawnTime + 8000 ) ? qtrue : qfalse;
	if ( ( dialogueDone && escortsAlive == 0 && s_restored.fbLeaderCollapsed ) ||
	     level.time >= s_restored.fbFailsafeTime )
	{
		s_restored.fbBattleFinished = qtrue;
		OH_TriggerRunner( "oh_run_borgbattle" );
	}
}

int OH_Restored_GetFosterObjectiveStatus( int rawStatus )
{
	if ( rawStatus != OBJECTIVE_STAT_KILLED )
	{
		return rawStatus;
	}

	// Cross-level consistency across all 7 SET_OBJECTIVEFOSTER checks in pak0.pk3:
	//   - borg5, borg6, forgeboss: return SUCCEEDED (1) so mercy-killed Foster never
	//     resurrects as assimilated Borg-Foster (uses standard Borg branch instead).
	//   - voy13 & all other maps: return FAILED (2) so Foster stays dead/lost on Voyager.
	if ( !Q_stricmp( level.mapname, "borg5" ) ||
	     !Q_stricmp( level.mapname, "borg6" ) ||
	     !Q_stricmp( level.mapname, "forgeboss" ) )
	{
		return OBJECTIVE_STAT_SUCCEEDED;
	}

	return OBJECTIVE_STAT_FAILED;
}

void OH_Restored_GiveBonusWeapons( gentity_t *ent )
{
	if ( !ent || !ent->client )
	{
		return;
	}

	// All 8 cut/NPC weapons that ship with complete first-person (*_hand.md3) viewmodels
	static const int bonusWeapons[] = {
		WP_PROTON_GUN,
		WP_TRICORDER,
		WP_VOYAGER_HYPO,
		WP_KLINGON_BLADE,
		WP_IMPERIAL_BLADE,
		WP_BORG_WEAPON,
		WP_BORG_DRILL,
		WP_BORG_ASSIMILATOR
	};

	const int count = (int)( sizeof( bonusWeapons ) / sizeof( bonusWeapons[0] ) );
	for ( int i = 0; i < count; i++ )
	{
		int wp = bonusWeapons[i];
		ent->client->ps.stats[STAT_WEAPONS] |= ( 1 << wp );
		gitem_t *it = FindItemForWeapon( (weapon_t)wp );
		if ( it )
		{
			RegisterItem( it );
		}
		CG_RegisterWeapon( wp );
	}

	for ( int a = 0; a < AMMO_MAX; a++ )
	{
		ent->client->ps.ammo[a] = ammoData[a].max;
	}

	gi.SendServerCommand( ent - g_entities,
		"print \"^3[OpenHazard] ^2Unlocked 8 bonus/cut first-person weapons: "
		"Proton Gun, Tricorder, Hypo, Klingon Blade, Imperial Blade, "
		"Borg Weapon, Borg Drill, Borg Assimilator (cycle with mouse wheel).\n\"" );
}
