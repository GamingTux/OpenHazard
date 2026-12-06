//Vohrsoth weapon effects

#include "cg_local.h"
#include "FX_Public.h"

/*
-------------------------
FX_ChestBeam
-------------------------
*/

void FX_ChestBeam( vec3_t origin, float height )
{
	vec3_t	normal = { 0, 0, 1 };

	FX_AddCylinder( origin, normal, height, 0, 48, 0, 24, 0, 0.85f, 0.0f, 120, cgs.media.vohrConeShader );
}

/*
-------------------------
FX_ChestBeamSpawner
-------------------------
*/

void FX_ChestBeamSpawner( vec3_t origin, float height )
{
	vec3_t	up = { 0, 0, 1 };
	vec3_t	sRGB = { 1.0f, 0.85f, 0.25f };
	vec3_t	eRGB = { 1.0f, 0.30f, 0.05f };

	// Glowing chest charge cone + warm plasma core telegraph
	FX_ChestBeam( origin, height );
	FX_AddQuad( origin, up, NULL, NULL, 28.0f + height * 0.4f, 18.0f,
		0.85f, 0.0f, sRGB, eRGB, 0.0f, 90.0f, 0.0f, 140, cgs.media.prifleImpactShader );
}

/*
-------------------------
FX_Vohrsoth_ChestBeamRay
-------------------------
*/

void FX_Vohrsoth_ChestBeamRay( vec3_t start, vec3_t end )
{
	vec3_t	dir, mid;
	vec3_t	sRGB = { 1.0f, 0.90f, 0.35f };
	vec3_t	eRGB = { 1.0f, 0.25f, 0.05f };
	vec3_t	coreRGB = { 1.0f, 1.0f, 0.85f };
	float	len;

	VectorSubtract( end, start, dir );
	len = VectorNormalize( dir );
	if ( len < 4.0f )
		return;

	VectorMA( start, len * 0.5f, dir, mid );

	// Outer Vohrsoth cone aura + bright inner plasma beam + chest/impact flares
	FX_AddCylinder( start, dir, len, 0.0f, 14.0f, 4.0f, 34.0f, 8.0f,
		0.75f, 0.0f, sRGB, eRGB, 140, cgs.media.vohrConeShader, 0.15f );
	FX_AddCylinder( start, dir, len, 0.0f, 7.0f, 2.0f, 12.0f, 3.0f,
		0.95f, 0.0f, coreRGB, sRGB, 120, cgs.media.plasmaShader, 0.10f );
	FX_AddQuad( start, dir, NULL, NULL, 36.0f, 10.0f,
		0.90f, 0.0f, coreRGB, sRGB, 0.0f, 60.0f, 0.0f, 130, cgs.media.prifleImpactShader );
	FX_AddQuad( end, dir, NULL, NULL, 44.0f, 14.0f,
		0.95f, 0.0f, sRGB, eRGB, 0.0f, 120.0f, 0.0f, 140, cgs.media.prifleImpactShader );
}

/*
-------------------------
FX_GroundTendril
-------------------------
*/

void FX_GroundTendril( vec3_t position, vec3_t normal, vec3_t dir, vec3_t user )
{
	vec3_t	v, sp, sRGB, eRGB, start, end;
	float	detail, len, salpha, ealpha;
	
	vec4_t	startRGBA	= { 255, 255, 0, 0.25 };
	vec4_t	endRGBA		= { 255, 128, 0, 0 };

	VectorCopy( position, start );
	VectorMA( start, 64, normal, end );

	detail = FX_DetailLevel( start, 16, 1200 );
	if ( detail == 0 )
		return;

	salpha = Vector4to3( startRGBA, sRGB );
	ealpha = Vector4to3( endRGBA, eRGB );

	// Orient the plasma
	VectorSubtract( end, start, v );
	len = VectorNormalize( v );
	VectorMA( start, 0.5f, v, sp );

	// Stash a quad at the base to make the effect look a bit more solid
	FX_AddQuad( sp, v, NULL, NULL, len * 0.36f, 0.0f, salpha, salpha, sRGB, sRGB, 0.0f, 45.0f, 0.0f, 200, cgs.media.prifleImpactShader );
	
	// Add a subtle, random flutter to the cone direction
	v[0] += crandom() * 0.04;
	v[1] += crandom() * 0.04;
	v[2] += crandom() * 0.04;
	
	// Wanted the effect to be scalable based on the length of the jet. 
	FX_AddCylinder( start, v, len * 0.05, len * 2.0f, len * 0.25f, len * 0.5f, len * 0.40f, len * 0.9f, 
					salpha, ealpha, sRGB, eRGB, 200, cgs.media.plasmaShader, 0.3f );
	FX_AddCylinder( start, v, len * 0.05, len * 4.0f, len * 0.25f, len * 0.5f, len * 0.28f, len * 0.9f, 
					salpha, ealpha, sRGB, eRGB, 200, cgs.media.plasmaShader, 0.2f );
}

/*
-------------------------
FX_GroundTendrilSpawner
-------------------------
*/

void FX_GroundTendrilSpawner( vec3_t start, vec3_t end )
{
	vec3_t	normal;

	VectorSubtract( end, start, normal );
	VectorNormalize( normal );

	FX_AddSpawner( start, normal, NULL, NULL, 50, 0.0f, 3500, (void *) FX_GroundTendril, NULL, 1000 );

	VectorScale( normal, -1, normal );
	FX_AddSpawner( end, normal, NULL, NULL, 50, 0.0f, 3500, (void *) FX_GroundTendril, NULL, 1000 );
}

/*
-------------------------
FX_Vohrsoth_CreateGroundWarning
-------------------------
*/

void FX_Vohrsoth_CreateGroundWarning( vec3_t origin )
{
	vec3_t	normal = { 0, 0, 1 };

	FX_AddSpawner( origin, normal, NULL, NULL, 50, 0.0f, 1000, (void *) FX_GroundTendril, NULL, 1000 );
}