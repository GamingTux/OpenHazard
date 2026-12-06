#ifndef __G_RESTORED_H__
#define __G_RESTORED_H__

#include "g_local.h"

void     OH_Restored_ResetLevelState( void );
void     OH_Restored_PatchSpawnVars( const char *classname, const char *targetname,
                                     const char *npc_targetname,
                                     char *spawnVars[][2], int *numSpawnVars, int maxSpawnVars );
void     OH_Restored_SpawnMapEntities( void );
qboolean OH_Restored_HandleBreakableDie( gentity_t *self, gentity_t *attacker );
void     OH_Restored_OnScriptRun( const char *scriptName );
void     OH_Restored_RunFrame( void );
int      OH_Restored_GetFosterObjectiveStatus( int rawStatus );
void     OH_Restored_GiveBonusWeapons( gentity_t *ent );

#endif // __G_RESTORED_H__
