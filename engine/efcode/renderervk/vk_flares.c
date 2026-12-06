/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.

This file is part of Quake III Arena source code.

Quake III Arena source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Quake III Arena source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Quake III Arena source code; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/
// tr_flares.c

#include "tr_local.h"

/*
=============================================================================

LIGHT FLARES

A light flare is an effect that takes place inside the eye when bright light
sources are visible.  The size of the flare relative to the screen is nearly
constant, irrespective of distance, but the intensity should be proportional to the
projected area of the light source.

A surface that has been flagged as having a light flare will calculate the depth
buffer value that its midpoint should have when the surface is added.

After all opaque surfaces have been rendered, the depth buffer is read back for
each flare in view.  If the point has not been obscured by a closer surface, the
flare should be drawn.

Surfaces that have a repeated texture should never be flagged as flaring, because
there will only be a single flare added at the midpoint of the polygon.

To prevent abrupt popping, the intensity of the flare is interpolated up and
down as it changes visibility.  This involves scene to scene state, unlike almost
all other aspects of the renderer, and is complicated by the fact that a single
frame may have multiple scenes.

RB_RenderFlares() will be called once per view (twice in a mirrored scene, potentially
up to five or more times in a frame with 3D status bar icons).

=============================================================================
*/


// flare states maintain visibility over multiple frames for fading
// layers: view, mirror, menu
typedef struct flare_s {
	struct		flare_s	*next;		// for active chain

	int			addedFrame;
	uint32_t	testCount;

	portalView_t portalView;
	int			frameSceneNum;
	void		*surface;
	int			fogNum;

	int			fadeTime;

	qboolean	visible;			// state of last test
	float		drawIntensity;		// may be non 0 even if !visible due to fading

	int			windowX, windowY;
	float		eyeZ;
	float		drawZ;

	vec3_t		origin;
	vec3_t		color;
} flare_t;

static flare_t	r_flareStructs[ MAX_FLARES ];
static flare_t	*r_activeFlares, *r_inactiveFlares;


/*
==================
R_ClearFlares
==================
*/
void R_ClearFlares( void ) {
	int		i;

	if ( !vk.fragmentStores )
		return;

	Com_Memset( r_flareStructs, 0, sizeof( r_flareStructs ) );
	r_activeFlares = NULL;
	r_inactiveFlares = NULL;

	for ( i = 0 ; i < MAX_FLARES ; i++ ) {
		r_flareStructs[i].next = r_inactiveFlares;
		r_inactiveFlares = &r_flareStructs[i];
	}
}


static flare_t *R_SearchFlare( void *surface )
{
	flare_t *f;

	// see if a flare with a matching surface, scene, and view exists
	for ( f = r_activeFlares ; f ; f = f->next ) {
		if ( f->surface == surface && f->frameSceneNum == backEnd.viewParms.frameSceneNum && f->portalView == backEnd.viewParms.portalView ) {
			return f;
		}
	}

	return NULL;
}


/*
==================
RB_AddFlare

This is called at surface tesselation time
==================
*/
void RB_AddFlare( void *surface, int fogNum, vec3_t point, vec3_t color, vec3_t normal ) {
	int				i;
	flare_t			*f;
	vec3_t			local;
	float			d = 1;
	vec4_t			eye, clip, normalized, window;

	backEnd.pc.c_flareAdds++;

	if ( normal && (normal[0] || normal[1] || normal[2] ) )	{
		VectorSubtract( backEnd.viewParms.or.origin, point, local );
		VectorNormalizeFast( local );
		d = DotProduct( local, normal );
		// If the viewer is behind the flare don't add it.
		if ( d < 0 ) {
			return;
		}
	}

	// if the point is off the screen, don't bother adding it
	// calculate screen coordinates and depth
	R_TransformModelToClip( point, backEnd.or.modelMatrix, backEnd.viewParms.projectionMatrix, eye, clip );

	// check to see if the point is completely off screen
	for ( i = 0 ; i < 3 ; i++ ) {
		if ( clip[i] >= clip[3] || clip[i] <= -clip[3] ) {
			return;
		}
	}

	R_TransformClipToWindow( clip, &backEnd.viewParms, normalized, window );

	if ( window[0] < 0 || window[0] >= backEnd.viewParms.viewportWidth || window[1] < 0 || window[1] >= backEnd.viewParms.viewportHeight ) {
		return;	// shouldn't happen, since we check the clip[] above, except for FP rounding
	}

	f = R_SearchFlare( surface );

	// allocate a new one
	if ( !f ) {
		if ( !r_inactiveFlares ) {
			// the list is completely full
			return;
		}
		f = r_inactiveFlares;
		r_inactiveFlares = r_inactiveFlares->next;
		f->next = r_activeFlares;
		r_activeFlares = f;

		f->surface = surface;
		f->frameSceneNum = backEnd.viewParms.frameSceneNum;
		f->portalView = backEnd.viewParms.portalView;
		f->visible = qfalse;
		f->fadeTime = backEnd.refdef.time - 2000;
		f->testCount = 0;
	} else {
		++f->testCount;
	}

	f->addedFrame = backEnd.viewParms.frameCount;
	f->fogNum = fogNum;

	VectorCopy( point, f->origin );
	VectorCopy( color, f->color );

	// fade the intensity of the flare down as the
	// light surface turns away from the viewer
	VectorScale( f->color, d, f->color );

	// save info needed to test
	f->windowX = backEnd.viewParms.viewportX + window[0];
	f->windowY = backEnd.viewParms.viewportY + window[1];

	f->eyeZ = eye[2];

#ifdef USE_REVERSED_DEPTH
	f->drawZ = (clip[2]+0.20) / clip[3];
#else
	f->drawZ = (clip[2]-0.20) / clip[3];
#endif

}


/*
==================
RB_AddDlightFlares
==================
*/
void RB_AddDlightFlares( void ) {
	dlight_t		*l;
	int				i, j, k;
	fog_t			*fog = NULL;

	if ( !r_flares->integer ) {
		return;
	}
	if ( !r_dlightFlares || !r_dlightFlares->integer || ( r_ohClassic && r_ohClassic->integer ) ) {
		return;
	}

	l = backEnd.refdef.dlights;

	if ( tr.world )
		fog = tr.world->fogs;

	for ( i = 0 ; i < backEnd.refdef.num_dlights; i++, l++ ) {
		vec3_t delta, scaledColor;
		float dist, camFade, radScale;

		if ( l->radius < 20.0f ) {
			continue;
		}

		// Fade out very close dynamic lights (e.g. player's own muzzle flash) so they never obscure the crosshair
		VectorSubtract( l->origin, backEnd.viewParms.or.origin, delta );
		dist = VectorLength( delta );
		if ( dist < 32.0f ) {
			continue;
		}
		camFade = ( dist < 72.0f ) ? ( ( dist - 32.0f ) * ( 1.0f / 40.0f ) ) : 1.0f;

		radScale = l->radius * ( 1.0f / 260.0f );
		if ( radScale < 0.25f ) radScale = 0.25f;
		else if ( radScale > 1.0f ) radScale = 1.0f;

		scaledColor[0] = l->color[0] * ( 0.45f * radScale * camFade );
		scaledColor[1] = l->color[1] * ( 0.45f * radScale * camFade );
		scaledColor[2] = l->color[2] * ( 0.45f * radScale * camFade );
		if ( scaledColor[0] > 0.72f ) scaledColor[0] = 0.72f;
		if ( scaledColor[1] > 0.72f ) scaledColor[1] = 0.72f;
		if ( scaledColor[2] > 0.72f ) scaledColor[2] = 0.72f;
		if ( scaledColor[0] + scaledColor[1] + scaledColor[2] < 0.04f ) {
			continue;
		}

		if ( fog )
		{
			// find which fog volume the light is in
			for ( j = 1 ; j < tr.world->numfogs ; j++ ) {
				fog = &tr.world->fogs[j];
				for ( k = 0 ; k < 3 ; k++ ) {
					if ( l->origin[k] < fog->bounds[0][k] || l->origin[k] > fog->bounds[1][k] ) {
						break;
					}
				}
				if ( k == 3 ) {
					break;
				}
			}
			if ( j == tr.world->numfogs ) {
				j = 0;
			}
		}
		else
			j = 0;

		RB_AddFlare( (void *)l, j, l->origin, scaledColor, NULL );
	}
}

/*
===============================================================================

FLARE BACK END

===============================================================================
*/


static float *vk_ortho( float x1, float x2,
						float y2, float y1,
						float z1, float z2 ) {

	static float m[16] = { 0 };

	m[0] = 2.0f / (x2 - x1);
	m[5] = 2.0f / (y2 - y1);
	m[10] = 1.0f / (z1 - z2);
	m[12] = -(x2 + x1) / (x2 - x1);
	m[13] = -(y2 + y1) / (y2 - y1);
	m[14] = z1 / (z1 - z2);
	m[15] = 1.0f;

	return m;
}


/*
==================
RB_TestFlare
==================
*/
static void RB_TestFlare( flare_t *f ) {
	qboolean		visible;
	float			fade;
	float			*m;
	uint32_t		offset;
	int				i;

	backEnd.pc.c_flareTests++;

/*
	We don't have equivalent of glReadPixels() in vulkan
	and explicit depth buffer reading may be very slow and require surface conversion.

	So we will use storage buffer and exploit early depth tests by
	rendering test dot in orthographic projection at projected flare coordinates
	window-x, window-y and world-z: if test dot is not covered by
	any world geometry - it will invoke fragment shader which will
	fill storage buffer at desired location, then we discard fragment.
	In next frame we read storage buffer: if there is a non-zero value
	then our flare WAS visible (as we're working with 1-frame delay),
	multisampled image will cause multiple fragment shader invocations.
*/

	// we neeed only single uint32_t but take care of alignment
	offset = (f - r_flareStructs) * vk.storage_alignment;

	if ( f->testCount ) {
		uint32_t *cnt = (uint32_t*)(vk.storage.buffer_ptr + offset);
		if ( *cnt )
			visible = qtrue;
		else
			visible = qfalse;

		f->testCount = 1;
	} else {
		visible = qfalse;
	}

	// reset test result in storage buffer
	// *((uint32_t*)(vk.storage.buffer_ptr + offset)) = 0x00;

	m = vk_ortho( backEnd.viewParms.viewportX, backEnd.viewParms.viewportX + backEnd.viewParms.viewportWidth,
		backEnd.viewParms.viewportY, backEnd.viewParms.viewportY + backEnd.viewParms.viewportHeight, 0, 1 );
	vk_update_mvp( m );

	tess.xyz[0][0] = f->windowX;
	tess.xyz[0][1] = f->windowY;
	tess.xyz[0][2] = -f->drawZ;
	tess.numVertexes = 1;

#ifdef USE_VBO
	tess.vboIndex = 0;
#endif
	// invalidate descriptors
	for ( i = 0; i < VK_DESC_COUNT; i++ ) {
		vk_reset_descriptor( i );
	}
	// render test dot
	vk_bind_pipeline( vk.dot_pipeline );
	vk_bind_geometry( TESS_XYZ );
	vk_draw_dot( offset );

	//Com_Memcpy( vk_world.modelview_transform, modelMatrix_original, sizeof( modelMatrix_original ) );
	//vk_update_mvp( NULL );

	if ( visible ) {
		if ( !f->visible ) {
			f->visible = qtrue;
			f->fadeTime = backEnd.refdef.time - 1;
		}
		fade = ( ( backEnd.refdef.time - f->fadeTime ) /1000.0f ) * r_flareFade->value;
	} else {
		if ( f->visible ) {
			f->visible = qfalse;
			f->fadeTime = backEnd.refdef.time - 1;
		}
		fade = 1.0f - ( ( backEnd.refdef.time - f->fadeTime ) / 1000.0f ) * r_flareFade->value;
	}

	if ( fade < 0 ) {
		fade = 0;
	} else if ( fade > 1 ) {
		fade = 1;
	}

	f->drawIntensity = fade;
}


/*
==================
RB_RenderFlare
==================
*/
static void RB_RenderFlare( flare_t *f ) {
	float			size;
	vec3_t			color;
	float distance, intensity, factor;
	byte fogFactors[3] = {255, 255, 255};
	color4ub_t		c;

	//if ( f->drawIntensity == 0.0 )
	//	return;

	backEnd.pc.c_flareRenders++;

	// We don't want too big values anyways when dividing by distance.
	if ( f->eyeZ > -1.0f )
		distance = 1.0f;
	else
		distance = -f->eyeZ;

	// calculate the flare size..
	size = backEnd.viewParms.viewportWidth * ( r_flareSize->value/640.0f + 8 / distance );

/*
 * This is an alternative to intensity scaling. It changes the size of the flare on screen instead
 * with growing distance. See in the description at the top why this is not the way to go.
	// size will change ~ 1/r.
	size = backEnd.viewParms.viewportWidth * (r_flareSize->value / (distance * -2.0f));
*/

/*
 * As flare sizes stay nearly constant with increasing distance we must decrease the intensity
 * to achieve a reasonable visual result. The intensity is ~ (size^2 / distance^2) which can be
 * got by considering the ratio of
 * (flaresurface on screen) : (Surface of sphere defined by flare origin and distance from flare)
 * An important requirement is:
 * intensity <= 1 for all distances.
 *
 * The formula used here to compute the intensity is as follows:
 * intensity = flareCoeff * size^2 / (distance + size*sqrt(flareCoeff))^2
 * As you can see, the intensity will have a max. of 1 when the distance is 0.
 * The coefficient flareCoeff will determine the falloff speed with increasing distance.
 */

	factor = distance + size * sqrt( r_flareCoeff->value );

	intensity = r_flareCoeff->value * size * size / ( factor * factor );

	VectorScale( f->color, f->drawIntensity * intensity, color );

	// Calculations for fogging
	if ( tr.world && f->fogNum > 0 && f->fogNum < tr.world->numfogs )
	{
		tess.numVertexes = 1;
		VectorCopy( f->origin, tess.xyz[0] );
		tess.fogNum = f->fogNum;

		RB_CalcModulateColorsByFog( fogFactors );

		// We don't need to render the flare if colors are 0 anyways.
		if ( !(fogFactors[0] || fogFactors[1] || fogFactors[2]) )
			return;
	}

	RB_BeginSurface( tr.flareShader, f->fogNum );

	c.rgba[0] = color[0] * fogFactors[0];
	c.rgba[1] = color[1] * fogFactors[1];
	c.rgba[2] = color[2] * fogFactors[2];
	c.rgba[3] = 255;

	RB_AddQuadStamp2( f->windowX - size, f->windowY - size, size * 2, size * 2, 0, 0, 1, 1, c );

	RB_EndSurface();
}


/*
==================
RB_RenderFlares

Because flares are simulating an occular effect, they should be drawn after
everything (all views) in the entire frame has been drawn.

Because of the way portals use the depth buffer to mark off areas, the
needed information would be lost after each view, so we are forced to draw
flares after each view.

The resulting artifact is that flares in mirrors or portals don't dim properly
when occluded by something in the main view, and portal flares that should
extend past the portal edge will be overwritten.
==================
*/
/*
==================
RB_RenderBloomHalos

Zero-FBO Fake-Bloom + dynamic light coronas rendered in ONE SINGLE batched world-space
hardware depth-tested draw call using the procedural 2-lobe Gaussian glow shader:
- Static BSP light fixtures (tr.world->bloomHalos): PVS-culled, normal-faded, distance-faded
  (auto-disabled when true FBO r_bloom 1 is active so it never double-blooms).
- Dynamic lights (backEnd.refdef.dlights): phasers, explosions, consoles, Borg energy.
Zero vk.dot_pipeline SSBO stalls, zero 1-frame lag, true Z-occlusion against walls/doors.
==================
*/
typedef struct {
	vec3_t	origin;
	vec3_t	color;
	float	size;
	float	intensity;
} beamCapHalo_t;

typedef struct {
	vec3_t	start;
	vec3_t	end;
	vec3_t	color;
	float	w0;
	float	w1;
	float	alpha;
} beamSheath_t;

#define MAX_BEAM_CAP_HALOS 16
#define MAX_BEAM_SHEATHS   12

static vec3_t rb_beamEdgeGlow = { 0.0f, 0.0f, 0.0f };
static void RB_AppendLightMotes( int *drawn );

static void RB_RenderBloomHalos( const beamCapHalo_t *caps, int numCaps ) {
	const dlight_t *l;
	int i, drawn = 0;
	qboolean doStatic, doDynamic, doMotes;
	float fakeIntensity;

	if ( r_ohClassic && r_ohClassic->integer ) {
		return;
	}
	if ( !tr.bloomHaloShader ) {
		return;
	}
	if ( vk.renderPassIndex == RENDER_PASS_SCREENMAP || backEnd.isHyperspace ) {
		return;
	}

	fakeIntensity = r_fakeBloomIntensity ? Com_Clamp( 0.0f, 1.5f, r_fakeBloomIntensity->value ) : 0.55f;
	doStatic = ( r_fakeBloom && r_fakeBloom->integer && fakeIntensity > 0.01f && !vk.bloomActive &&
		tr.world && tr.world->bloomHalos && tr.world->numBloomHalos > 0 ) ? qtrue : qfalse;
	doDynamic = ( r_flares->integer && r_dlightFlares && r_dlightFlares->integer &&
		backEnd.refdef.num_dlights > 0 ) ? qtrue : qfalse;
	doMotes = ( r_lightMotes && r_lightMotes->integer &&
		tr.world && tr.world->bloomHalos && tr.world->numBloomHalos > 0 ) ? qtrue : qfalse;

	if ( !doStatic && !doDynamic && !doMotes && numCaps <= 0 ) {
		return;
	}

	// 1. Static map light fixture soft Gaussian bloom halos (PVS + frustum + normal culled)
	if ( doStatic ) {
		const byte *pvs = ( tr.world->vis && tr.viewCluster >= 0 )
			? ( tr.world->vis + tr.viewCluster * tr.world->clusterBytes ) : NULL;
		const worldBloomHalo_t *halos = tr.world->bloomHalos;
		int numHalos = tr.world->numBloomHalos;

		for ( i = 0; i < numHalos; i++ ) {
			const worldBloomHalo_t *h = &halos[i];
			vec3_t toCam, center, left, up;
			float dist, invDist, fwdDot, facing, distFade, scale, nudge, size;
			color4ub_t c;
			int r, g, b;

			if ( pvs && h->cluster >= 0 && !( pvs[ h->cluster >> 3 ] & ( 1 << ( h->cluster & 7 ) ) ) ) {
				continue;
			}

			VectorSubtract( backEnd.viewParms.or.origin, h->origin, toCam );
			dist = VectorLength( toCam );
			if ( dist < 18.0f || dist > 1350.0f ) {
				continue;
			}
			invDist = 1.0f / dist;

			// View-cone check (toCam points from light -> eye, so negative dot with forward means in front)
			fwdDot = -DotProduct( toCam, backEnd.viewParms.or.axis[0] ) * invDist;
			if ( fwdDot < 0.25f ) {
				continue;
			}

			// Smoothly fade lights facing away from the viewer (allow shallow hallway ceiling angles to glow!)
			if ( h->normal[0] || h->normal[1] || h->normal[2] ) {
				float ndot = DotProduct( h->normal, toCam ) * invDist;
				if ( ndot <= -0.25f ) {
					continue;
				}
				facing = Com_Clamp( 0.0f, 1.0f, ndot * 1.25f + 0.35f );
			} else {
				facing = 1.0f;
			}

			// Smooth near + far distance attenuation
			distFade = 1.0f;
			if ( dist < 56.0f ) {
				distFade = ( dist - 18.0f ) * ( 1.0f / 38.0f );
			} else if ( dist > 750.0f ) {
				distFade = ( 1350.0f - dist ) * ( 1.0f / 600.0f );
			}

			scale = 0.78f * fakeIntensity * h->intensity * facing * distFade;
			r = (int)( h->color[0] * scale * 255.0f );
			g = (int)( h->color[1] * scale * 255.0f );
			b = (int)( h->color[2] * scale * 255.0f );
			if ( r > 215 ) r = 215;
			if ( g > 215 ) g = 215;
			if ( b > 215 ) b = 215;
			if ( r + g + b < 10 ) {
				continue;
			}

			if ( !drawn ) {
				RB_BeginSurface( tr.bloomHaloShader, 0 );
				drawn = 1;
			}

			// Clamp angular billboard size so overhead lamps never overdraw the entire 1080p screen
			size = MIN( h->radius, dist * 0.32f );

			// Gentle pull toward camera wraps the soft glow over the bezel while keeping true hardware Z-occlusion
			nudge = MIN( size * 0.38f, dist * 0.22f );
			center[0] = h->origin[0] + toCam[0] * ( invDist * nudge );
			center[1] = h->origin[1] + toCam[1] * ( invDist * nudge );
			center[2] = h->origin[2] + toCam[2] * ( invDist * nudge );

			VectorScale( backEnd.viewParms.or.axis[1], size, left );
			VectorScale( backEnd.viewParms.or.axis[2], size, up );

			c.rgba[0] = (byte)r;
			c.rgba[1] = (byte)g;
			c.rgba[2] = (byte)b;
			c.rgba[3] = 255;

			RB_AddQuadStamp( center, left, up, c );
		}
	}

	// 2. Dynamic light soft Gaussian bloom halos (phasers, explosions, Borg energy, consoles)
	if ( doDynamic ) {
		l = backEnd.refdef.dlights;
		for ( i = 0; i < backEnd.refdef.num_dlights; i++, l++ ) {
			vec3_t toCam, center, left, up;
			float dist, invDist, camFade, radScale, size, scale, nudge;
			color4ub_t c;
			int r, g, b;

			if ( l->radius < 24.0f ) {
				continue;
			}

			VectorSubtract( backEnd.viewParms.or.origin, l->origin, toCam );
			dist = VectorLength( toCam );
			if ( dist < 36.0f ) {
				continue; // never blind the crosshair on player's own muzzle flash
			}
			if ( DotProduct( toCam, backEnd.viewParms.or.axis[0] ) >= 0.0f ) {
				continue;
			}

			camFade = ( dist < 84.0f ) ? ( ( dist - 36.0f ) * ( 1.0f / 48.0f ) ) : 1.0f;
			radScale = l->radius * ( 1.0f / 260.0f );
			if ( radScale < 0.28f ) radScale = 0.28f;
			else if ( radScale > 1.0f ) radScale = 1.0f;

			scale = 0.40f * radScale * camFade;
			r = (int)( l->color[0] * scale * 255.0f );
			g = (int)( l->color[1] * scale * 255.0f );
			b = (int)( l->color[2] * scale * 255.0f );
			if ( r > 185 ) r = 185;
			if ( g > 185 ) g = 185;
			if ( b > 185 ) b = 185;
			if ( r + g + b < 10 ) {
				continue;
			}

			if ( !drawn ) {
				RB_BeginSurface( tr.bloomHaloShader, 0 );
				drawn = 1;
			}

			invDist = 1.0f / dist;
			nudge = ( dist * 0.22f < 14.0f ) ? ( dist * 0.22f ) : 14.0f;
			center[0] = l->origin[0] + toCam[0] * ( invDist * nudge );
			center[1] = l->origin[1] + toCam[1] * ( invDist * nudge );
			center[2] = l->origin[2] + toCam[2] * ( invDist * nudge );

			size = l->radius * 0.16f;
			if ( size < 14.0f ) size = 14.0f;
			else if ( size > 42.0f ) size = 42.0f;

			VectorScale( backEnd.viewParms.or.axis[1], size, left );
			VectorScale( backEnd.viewParms.or.axis[2], size, up );

			c.rgba[0] = (byte)r;
			c.rgba[1] = (byte)g;
			c.rgba[2] = (byte)b;
			c.rgba[3] = 255;

			RB_AddQuadStamp( center, left, up, c );
		}
	}

	// 3. Beam muzzle & impact cap halos (merged into the same *bloomHalo batch draw!)
	for ( i = 0; i < numCaps; i++ ) {
		const beamCapHalo_t *h = &caps[i];
		vec3_t toCam, center, left, up;
		float dist, invDist, camFade, nudge;
		color4ub_t c;
		int r, g, b;

		VectorSubtract( backEnd.viewParms.or.origin, h->origin, toCam );
		dist = VectorLength( toCam );
		if ( dist < 8.0f || dist > 2400.0f ) {
			continue;
		}
		invDist = 1.0f / dist;
		if ( -DotProduct( toCam, backEnd.viewParms.or.axis[0] ) * invDist < 0.15f ) {
			continue;
		}

		camFade = ( dist < 26.0f ) ? ( ( dist - 8.0f ) * ( 1.0f / 18.0f ) ) : 1.0f;
		r = (int)( h->color[0] * h->intensity * camFade * 255.0f );
		g = (int)( h->color[1] * h->intensity * camFade * 255.0f );
		b = (int)( h->color[2] * h->intensity * camFade * 255.0f );
		if ( r > 210 ) r = 210;
		if ( g > 210 ) g = 210;
		if ( b > 210 ) b = 210;
		if ( r + g + b < 8 ) {
			continue;
		}

		if ( !drawn ) {
			RB_BeginSurface( tr.bloomHaloShader, 0 );
			drawn = 1;
		}

		nudge = ( dist * 0.25f < 10.0f ) ? ( dist * 0.25f ) : 10.0f;
		center[0] = h->origin[0] + toCam[0] * ( invDist * nudge );
		center[1] = h->origin[1] + toCam[1] * ( invDist * nudge );
		center[2] = h->origin[2] + toCam[2] * ( invDist * nudge );

		VectorScale( backEnd.viewParms.or.axis[1], h->size, left );
		VectorScale( backEnd.viewParms.or.axis[2], h->size, up );

		c.rgba[0] = (byte)r;
		c.rgba[1] = (byte)g;
		c.rgba[2] = (byte)b;
		c.rgba[3] = 255;

		RB_AddQuadStamp( center, left, up, c );
	}

	// 4. Floating dust & energy motes inside nearby light shafts (same *bloomHalo batch draw!)
	if ( doMotes ) {
		RB_AppendLightMotes( &drawn );
	}

	if ( drawn ) {
		RB_EndSurface();
	}
}


/*
==================
RB_RenderBeamGlow

Zero-FBO Gaussian glow sheath + muzzle/impact bloom halos around all emissive
energy beams (RT_LINE, RT_LINE2, RT_BEAM, RT_ELECTRICITY, RT_LIGHTNING) in
BOTH Singleplayer and Holomatch Multiplayer: Phasers, Phaser Alt-Fire, I-Mod,
Borg ocular/taser lasers, Dreadnought arcs, and energy barriers.
==================
*/
static void RB_AddBeamCapHalo( beamCapHalo_t *caps, int *numCaps, const vec3_t pos, const vec3_t col, float size, float intensity ) {
	int j;
	for ( j = 0; j < *numCaps; j++ ) {
		if ( DistanceSquared( caps[j].origin, pos ) < 16.0f * 16.0f ) {
			if ( size > caps[j].size ) caps[j].size = size;
			if ( intensity > caps[j].intensity ) {
				caps[j].intensity = intensity;
				VectorCopy( col, caps[j].color );
			}
			return;
		}
	}
	if ( *numCaps >= MAX_BEAM_CAP_HALOS ) {
		return;
	}
	VectorCopy( pos, caps[*numCaps].origin );
	VectorCopy( col, caps[*numCaps].color );
	caps[*numCaps].size = size;
	caps[*numCaps].intensity = intensity;
	( *numCaps )++;
}

static qboolean RB_AnalyzeBeamShader( qhandle_t hShader, qboolean forceEmissive, const image_t **outImg ) {
	const shader_t *sh = hShader ? R_GetShaderByHandle( hShader ) : NULL;
	if ( !sh || sh->defaultShader ) {
		*outImg = NULL;
		return forceEmissive;
	}
	*outImg = sh->beamGlowImg;
	if ( sh->beamGlowMode == 2 ) {
		return qfalse; // explicitly excluded (smoke/rope/cable/wire/shadow/mark/decal/scorch/spark)
	}
	return ( sh->beamGlowMode == 1 || forceEmissive ) ? qtrue : qfalse;
}

static void RB_QueueBeamSheath( beamSheath_t *sheaths, int *numSheaths,
	const vec3_t start, const vec3_t end, float w0, float w1,
	const vec3_t rawCol, float alpha, const image_t *img )
{
	vec3_t col;
	float len, maxC, luma;
	int j;

	len = Distance( start, end );
	if ( len < 22.0f || len > 4096.0f ) {
		return; // skip tiny spark trails & degenerate slivers
	}

	VectorCopy( rawCol, col );
	if ( img && img->hasBloomColor ) {
		col[0] *= img->bloomColor[0];
		col[1] *= img->bloomColor[1];
		col[2] *= img->bloomColor[2];
	}

	maxC = MAX( col[0], MAX( col[1], col[2] ) );
	if ( maxC < 0.08f || alpha < 0.08f ) {
		return;
	}

	// Boost energy chroma so amber-orange Phasers, blue I-Mod & Borg lasers glow vibrantly
	luma = col[0] * 0.299f + col[1] * 0.587f + col[2] * 0.114f;
	col[0] = Com_Clamp( 0.0f, 1.0f, ( luma + ( col[0] - luma ) * 1.32f ) / maxC );
	col[1] = Com_Clamp( 0.0f, 1.0f, ( luma + ( col[1] - luma ) * 1.32f ) / maxC );
	col[2] = Com_Clamp( 0.0f, 1.0f, ( luma + ( col[2] - luma ) * 1.32f ) / maxC );

	// Deduplicate stacked multi-layer beams (e.g., Phaser Alt-Fire emits 3-5 overlapping lines)
	// so TBDR GPUs never suffer 4x MSAA fillrate explosion!
	for ( j = 0; j < *numSheaths; j++ ) {
		if ( DistanceSquared( sheaths[j].start, start ) < 18.0f * 18.0f &&
			DistanceSquared( sheaths[j].end, end ) < 24.0f * 24.0f ) {
			if ( w0 > sheaths[j].w0 ) sheaths[j].w0 = w0;
			if ( w1 > sheaths[j].w1 ) sheaths[j].w1 = w1;
			if ( alpha > sheaths[j].alpha ) {
				sheaths[j].alpha = alpha;
				VectorCopy( col, sheaths[j].color );
			}
			return;
		}
	}

	if ( *numSheaths >= MAX_BEAM_SHEATHS ) {
		return;
	}

	VectorCopy( start, sheaths[*numSheaths].start );
	VectorCopy( end, sheaths[*numSheaths].end );
	VectorCopy( col, sheaths[*numSheaths].color );
	sheaths[*numSheaths].w0 = w0;
	sheaths[*numSheaths].w1 = w1;
	sheaths[*numSheaths].alpha = alpha;
	( *numSheaths )++;
}

static void RB_RenderBeamGlow( beamCapHalo_t *caps, int *outNumCaps ) {
	beamSheath_t sheaths[ MAX_BEAM_SHEATHS ];
	int numSheaths = 0, numCaps = 0;
	int i, drawn = 0;

	*outNumCaps = 0;
	VectorClear( rb_beamEdgeGlow );

	if ( r_ohClassic && r_ohClassic->integer ) {
		return;
	}
	if ( !r_beamGlow || !r_beamGlow->integer || !tr.beamGlowShader ) {
		return;
	}
	if ( vk.renderPassIndex == RENDER_PASS_SCREENMAP || backEnd.isHyperspace ) {
		return;
	}
	if ( backEnd.refdef.rdflags & RDF_NOWORLDMODEL ) {
		return;
	}
	if ( backEnd.refdef.num_entities <= 0 && backEnd.refdef.numPolys <= 0 ) {
		return;
	}

	// 1. Holomatch MP & engine entity beams (RT_LINE, RT_LINE2, RT_BEAM, RT_ELECTRICITY, RT_LIGHTNING)
	for ( i = 0; i < backEnd.refdef.num_entities; i++ ) {
		const refEntity_t *e = &backEnd.refdef.entities[i].e;
		const image_t *img = NULL;
		qboolean forceEmissive = qfalse;
		float w0 = 2.0f, w1 = 2.0f, alpha;
		vec3_t rawCol;

		switch ( e->reType ) {
#ifdef ELITEFORCE
		case RT_LINE:
			w0 = w1 = e->data.line.width;
			break;
		case RT_LINE2:
			w0 = e->data.line.width;
			w1 = e->data.line.width2;
			break;
		case RT_ELECTRICITY:
			w0 = w1 = e->data.electricity.width;
			break;
#endif
		case RT_BEAM:
			w0 = w1 = 2.2f;
			forceEmissive = qtrue;
			break;
		case RT_LIGHTNING:
			w0 = w1 = 5.0f;
			forceEmissive = qtrue;
			break;
		default:
			continue;
		}

		if ( !RB_AnalyzeBeamShader( e->customShader, forceEmissive, &img ) ) {
			continue;
		}

		if ( e->reType == RT_BEAM && !e->customShader ) {
			rawCol[0] = 1.0f; rawCol[1] = 0.16f; rawCol[2] = 0.10f;
			alpha = 0.85f;
		} else if ( e->shaderRGBA[0] == 0 && e->shaderRGBA[1] == 0 && e->shaderRGBA[2] == 0 ) {
			rawCol[0] = 1.0f; rawCol[1] = 1.0f; rawCol[2] = 1.0f;
			alpha = ( e->shaderRGBA[3] > 0 ) ? ( e->shaderRGBA[3] * ( 1.0f / 255.0f ) ) : 1.0f;
		} else {
			rawCol[0] = e->shaderRGBA[0] * ( 1.0f / 255.0f );
			rawCol[1] = e->shaderRGBA[1] * ( 1.0f / 255.0f );
			rawCol[2] = e->shaderRGBA[2] * ( 1.0f / 255.0f );
			alpha = ( e->shaderRGBA[3] > 0 ) ? ( e->shaderRGBA[3] * ( 1.0f / 255.0f ) ) : 1.0f;
		}

		RB_QueueBeamSheath( sheaths, &numSheaths, e->origin, e->oldorigin, w0, w1, rawCol, alpha, img );
	}

	// 2. Singleplayer FXLine / FXLine2 beams submitted as elongated 4-vertex polys (Phasers, I-Mod, Compression, Borg beams)
	for ( i = 0; i < backEnd.refdef.numPolys; i++ ) {
		const srfPoly_t *poly = &backEnd.refdef.polys[i];
		const image_t *img = NULL;
		const polyVert_t *v;
		float d01, d12, d23, d30, w0, w1, alpha;
		vec3_t start, end, rawCol;

		if ( poly->numVerts != 4 || !poly->verts || !poly->hShader ) {
			continue;
		}
		if ( !RB_AnalyzeBeamShader( poly->hShader, qfalse, &img ) ) {
			continue;
		}

		v = poly->verts;
		d01 = Distance( v[0].xyz, v[1].xyz );
		d12 = Distance( v[1].xyz, v[2].xyz );
		d23 = Distance( v[2].xyz, v[3].xyz );
		d30 = Distance( v[3].xyz, v[0].xyz );

		if ( d12 > MAX( d01, d23 ) * 2.5f && d12 >= 22.0f ) {
			VectorAdd( v[0].xyz, v[1].xyz, start ); VectorScale( start, 0.5f, start );
			VectorAdd( v[2].xyz, v[3].xyz, end );   VectorScale( end, 0.5f, end );
			w0 = d01;
			w1 = d23;
		} else if ( d01 > MAX( d12, d30 ) * 2.5f && d01 >= 22.0f ) {
			VectorAdd( v[0].xyz, v[3].xyz, start ); VectorScale( start, 0.5f, start );
			VectorAdd( v[1].xyz, v[2].xyz, end );   VectorScale( end, 0.5f, end );
			w0 = d30;
			w1 = d12;
		} else {
			continue; // square sprite / spark / impact quad, not a beam
		}

		rawCol[0] = v[0].modulate[0] * ( 1.0f / 255.0f );
		rawCol[1] = v[0].modulate[1] * ( 1.0f / 255.0f );
		rawCol[2] = v[0].modulate[2] * ( 1.0f / 255.0f );
		alpha     = ( v[0].modulate[3] > 0 ) ? ( v[0].modulate[3] * ( 1.0f / 255.0f ) ) : 1.0f;

		RB_QueueBeamSheath( sheaths, &numSheaths, start, end, w0, w1, rawCol, alpha, img );
	}

	if ( numSheaths <= 0 ) {
		return;
	}

	for ( i = 0; i < numSheaths; i++ ) {
		const beamSheath_t *bs = &sheaths[i];
		vec3_t dir, mid, toCam, side;
		float distMid, distStart, distEnd, w0, w1, sw0, sw1, maxSw0, maxSw1, scale;
		int r, g, b, ndx;
		color4ub_t c;

		VectorSubtract( bs->end, bs->start, dir );
		VectorAdd( bs->start, bs->end, mid );
		VectorScale( mid, 0.5f, mid );
		VectorSubtract( backEnd.viewParms.or.origin, mid, toCam );
		distMid = VectorLength( toCam );
		if ( distMid > 2400.0f ) {
			continue;
		}

		CrossProduct( toCam, dir, side );
		if ( VectorNormalize( side ) < 0.001f ) {
			continue;
		}

		// Perspective-clamp sheath width by distance from camera so firing right in front of
		// the eye produces a sleek glowing beam instead of giant 1080p 4x MSAA fullscreen overdraw!
		distStart = Distance( backEnd.viewParms.or.origin, bs->start );
		distEnd   = Distance( backEnd.viewParms.or.origin, bs->end );
		w0 = ( bs->w0 < 0.5f ) ? 1.5f : bs->w0;
		w1 = ( bs->w1 < 0.5f ) ? w0   : bs->w1;
		sw0 = Com_Clamp( 4.0f, 22.0f, w0 * 2.8f + 2.5f );
		sw1 = Com_Clamp( 5.0f, 26.0f, w1 * 3.0f + 3.0f );
		maxSw0 = MAX( 2.8f, distStart * 0.14f );
		maxSw1 = MAX( 3.5f, distEnd   * 0.16f );
		if ( sw0 > maxSw0 ) sw0 = maxSw0;
		if ( sw1 > maxSw1 ) sw1 = maxSw1;

		// Feed player's own nearby weapon beam directly into the 1-quad peripheral screen-edge glow
		// (zero 3D dlight cost!)
		if ( distStart < 48.0f ) {
			float ew = ( 1.0f - distStart * ( 1.0f / 48.0f ) ) * 0.14f * bs->alpha;
			rb_beamEdgeGlow[0] += bs->color[0] * ew;
			rb_beamEdgeGlow[1] += bs->color[1] * ew;
			rb_beamEdgeGlow[2] += bs->color[2] * ew;
		}

		scale = 0.62f * Com_Clamp( 0.25f, 1.0f, bs->alpha );
		r = (int)( bs->color[0] * scale * 255.0f );
		g = (int)( bs->color[1] * scale * 255.0f );
		b = (int)( bs->color[2] * scale * 255.0f );
		if ( r > 185 ) r = 185;
		if ( g > 185 ) g = 185;
		if ( b > 185 ) b = 185;
		if ( r + g + b < 8 ) {
			continue;
		}

		if ( !drawn ) {
			RB_BeginSurface( tr.beamGlowShader, 0 );
			drawn = 1;
		}

		RB_CHECKOVERFLOW( 4, 6 );
#ifdef USE_VBO
		tess.surfType = SF_TRIANGLES;
#endif

		c.rgba[0] = (byte)r;
		c.rgba[1] = (byte)g;
		c.rgba[2] = (byte)b;
		c.rgba[3] = 255;

		ndx = tess.numVertexes;
		tess.xyz[ndx + 0][0] = bs->start[0] - side[0] * sw0;
		tess.xyz[ndx + 0][1] = bs->start[1] - side[1] * sw0;
		tess.xyz[ndx + 0][2] = bs->start[2] - side[2] * sw0;

		tess.xyz[ndx + 1][0] = bs->start[0] + side[0] * sw0;
		tess.xyz[ndx + 1][1] = bs->start[1] + side[1] * sw0;
		tess.xyz[ndx + 1][2] = bs->start[2] + side[2] * sw0;

		tess.xyz[ndx + 2][0] = bs->end[0] + side[0] * sw1;
		tess.xyz[ndx + 2][1] = bs->end[1] + side[1] * sw1;
		tess.xyz[ndx + 2][2] = bs->end[2] + side[2] * sw1;

		tess.xyz[ndx + 3][0] = bs->end[0] - side[0] * sw1;
		tess.xyz[ndx + 3][1] = bs->end[1] - side[1] * sw1;
		tess.xyz[ndx + 3][2] = bs->end[2] - side[2] * sw1;

		tess.texCoords[0][ndx + 0][0] = 0.0f; tess.texCoords[0][ndx + 0][1] = 0.0f;
		tess.texCoords[0][ndx + 1][0] = 1.0f; tess.texCoords[0][ndx + 1][1] = 0.0f;
		tess.texCoords[0][ndx + 2][0] = 1.0f; tess.texCoords[0][ndx + 2][1] = 1.0f;
		tess.texCoords[0][ndx + 3][0] = 0.0f; tess.texCoords[0][ndx + 3][1] = 1.0f;

		tess.vertexColors[ndx + 0] = c;
		tess.vertexColors[ndx + 1] = c;
		tess.vertexColors[ndx + 2] = c;
		tess.vertexColors[ndx + 3] = c;

		tess.indexes[tess.numIndexes + 0] = ndx + 0;
		tess.indexes[tess.numIndexes + 1] = ndx + 1;
		tess.indexes[tess.numIndexes + 2] = ndx + 2;
		tess.indexes[tess.numIndexes + 3] = ndx + 0;
		tess.indexes[tess.numIndexes + 4] = ndx + 2;
		tess.indexes[tess.numIndexes + 5] = ndx + 3;

		tess.numVertexes += 4;
		tess.numIndexes += 6;

		// Queue compact deduplicated muzzle & impact bloom halos (distance-clamped to avoid overdraw)
		RB_AddBeamCapHalo( caps, &numCaps, bs->start, bs->color, MIN( maxSw0 * 1.4f, Com_Clamp( 5.0f, 13.0f, w0 * 2.2f + 4.0f ) ), 0.54f * bs->alpha );
		RB_AddBeamCapHalo( caps, &numCaps, bs->end,   bs->color, MIN( maxSw1 * 1.6f, Com_Clamp( 10.0f, 24.0f, w1 * 3.2f + 8.0f ) ), 0.76f * bs->alpha );
	}

	if ( drawn ) {
		RB_EndSurface();
	}

	// Pass deduplicated muzzle/impact halos to the unified *bloomHalo batch draw
	*outNumCaps = numCaps;
}


/*
==================
RB_AppendLightMotes

Appends subtle floating atmospheric dust & energy motes directly into the active
*bloomHalo batch surface (zero extra draw call or MVP update).
==================
*/
static void RB_AppendLightMotes( int *drawn ) {
	const byte *pvs;
	const worldBloomHalo_t *halos;
	int numHalos, i, m, emitted = 0;
	float t;

	if ( !r_lightMotes || !r_lightMotes->integer ) {
		return;
	}
	if ( !tr.world || !tr.world->bloomHalos || tr.world->numBloomHalos <= 0 ) {
		return;
	}

	pvs = ( tr.world->vis && tr.viewCluster >= 0 )
		? ( tr.world->vis + tr.viewCluster * tr.world->clusterBytes ) : NULL;
	halos = tr.world->bloomHalos;
	numHalos = tr.world->numBloomHalos;
	t = backEnd.refdef.floatTime;

	for ( i = 0; i < numHalos && emitted < 96; i++ ) {
		const worldBloomHalo_t *h = &halos[i];
		vec3_t mid, toCam, tang1, tang2;
		float dist, distFade;

		if ( h->shaftLength < 36.0f ) {
			continue;
		}
		if ( pvs && h->cluster >= 0 && !( pvs[ h->cluster >> 3 ] & ( 1 << ( h->cluster & 7 ) ) ) ) {
			continue;
		}

		VectorMA( h->origin, h->shaftLength * 0.5f, h->normal, mid );
		VectorSubtract( backEnd.viewParms.or.origin, mid, toCam );
		dist = VectorLength( toCam );
		if ( dist < 24.0f || dist > 520.0f ) {
			continue;
		}
		if ( -DotProduct( toCam, backEnd.viewParms.or.axis[0] ) / dist < 0.20f ) {
			continue;
		}

		distFade = ( dist > 300.0f ) ? ( ( 520.0f - dist ) * ( 1.0f / 220.0f ) ) : 1.0f;
		PerpendicularVector( tang1, h->normal );
		CrossProduct( h->normal, tang1, tang2 );

		for ( m = 0; m < 6 && emitted < 96; m++ ) {
			unsigned int seed = (unsigned int)( i * 73856093u ^ m * 19349663u ^ 0x5bd1e995u );
			float h0 = ( ( seed & 0xFFu ) * ( 1.0f / 255.0f ) );
			float h1 = ( ( ( seed >> 8 ) & 0xFFu ) * ( 1.0f / 255.0f ) );
			float h2 = ( ( ( seed >> 16 ) & 0xFFu ) * ( 1.0f / 255.0f ) );
			float h3 = ( ( ( seed >> 24 ) & 0xFFu ) * ( 1.0f / 255.0f ) );
			float speed = 0.055f + h0 * 0.055f;
			float frac = fmodf( h1 + t * speed, 1.0f );
			float phase = h2 * 6.2831853f;
			float angle = phase + t * ( 0.25f + h3 * 0.20f );
			float coneRad = h->radius * ( 0.35f + 0.65f * frac ) * ( 0.25f + 0.75f * h3 );
			float lifeFade = sinf( frac * (float)M_PI );
			float twinkle = 0.50f + 0.50f * sinf( t * 2.2f + phase * 1.9f );
			float alpha = 0.34f * h->intensity * distFade * lifeFade * twinkle;
			float mSize = 1.5f + h0 * 1.4f;
			vec3_t pos, left, up;
			color4ub_t c;
			int r, g, b;

			r = (int)( h->color[0] * alpha * 255.0f );
			g = (int)( h->color[1] * alpha * 255.0f );
			b = (int)( h->color[2] * alpha * 255.0f );
			if ( r > 96 ) r = 96;
			if ( g > 96 ) g = 96;
			if ( b > 96 ) b = 96;
			if ( r + g + b < 4 ) {
				continue;
			}

			if ( !*drawn ) {
				RB_BeginSurface( tr.bloomHaloShader, 0 );
				*drawn = 1;
			}

			VectorMA( h->origin, frac * h->shaftLength, h->normal, pos );
			VectorMA( pos, cosf( angle ) * coneRad, tang1, pos );
			VectorMA( pos, sinf( angle ) * coneRad, tang2, pos );

			VectorScale( backEnd.viewParms.or.axis[1], mSize, left );
			VectorScale( backEnd.viewParms.or.axis[2], mSize, up );

			c.rgba[0] = (byte)r;
			c.rgba[1] = (byte)g;
			c.rgba[2] = (byte)b;
			c.rgba[3] = 255;

			RB_AddQuadStamp( pos, left, up, c );
			emitted++;
		}
	}
}


/*
==================
RB_RenderLightShafts

Zero-FBO volumetric fake light-shaft cones under ceiling & wall lamps in ONE
batched hardware depth-tested additive draw call. Uses precomputed BSP-clipped
shaftLength from R_BuildWorldBloomHalos (zero runtime raycasts).
==================
*/
static void RB_RenderLightShafts( void ) {
	int i, drawn = 0;
	float shaftIntensity;
	const byte *pvs;
	const worldBloomHalo_t *halos;
	int numHalos;

	if ( r_ohClassic && r_ohClassic->integer ) {
		return;
	}
	if ( !r_lightShafts || !r_lightShafts->integer || !tr.lightShaftShader ) {
		return;
	}
	if ( vk.renderPassIndex == RENDER_PASS_SCREENMAP || backEnd.isHyperspace ) {
		return;
	}
	if ( !tr.world || !tr.world->bloomHalos || tr.world->numBloomHalos <= 0 ) {
		return;
	}

	shaftIntensity = r_lightShaftsIntensity ? Com_Clamp( 0.0f, 1.5f, r_lightShaftsIntensity->value ) : 0.50f;
	if ( shaftIntensity < 0.01f ) {
		return;
	}

	pvs = ( tr.world->vis && tr.viewCluster >= 0 )
		? ( tr.world->vis + tr.viewCluster * tr.world->clusterBytes ) : NULL;
	halos = tr.world->bloomHalos;
	numHalos = tr.world->numBloomHalos;

	for ( i = 0; i < numHalos && drawn < 12; i++ ) {
		const worldBloomHalo_t *h = &halos[i];
		vec3_t mid, toCam, side, p0, p1;
		float dist, invDist, fwdDot, axisDot, angleFade, distFade, scale, w0, w1;
		int r, g, b, ndx;
		color4ub_t c;

		if ( h->shaftLength < 34.0f ) {
			continue;
		}
		if ( pvs && h->cluster >= 0 && !( pvs[ h->cluster >> 3 ] & ( 1 << ( h->cluster & 7 ) ) ) ) {
			continue;
		}

		VectorMA( h->origin, h->shaftLength * 0.5f, h->normal, mid );
		VectorSubtract( backEnd.viewParms.or.origin, mid, toCam );
		dist = VectorLength( toCam );
		if ( dist < 44.0f || dist > 780.0f ) {
			continue;
		}
		invDist = 1.0f / dist;

		fwdDot = -DotProduct( toCam, backEnd.viewParms.or.axis[0] ) * invDist;
		if ( fwdDot < 0.15f ) {
			continue;
		}

		CrossProduct( h->normal, toCam, side );
		if ( VectorNormalize( side ) < 0.001f ) {
			continue;
		}

		axisDot = fabsf( DotProduct( h->normal, toCam ) * invDist );
		angleFade = sqrtf( MAX( 0.0f, 1.0f - axisDot * axisDot ) );
		if ( angleFade < 0.16f ) {
			continue;
		}

		distFade = 1.0f;
		if ( dist < 96.0f ) {
			distFade = ( dist - 44.0f ) * ( 1.0f / 52.0f );
		} else if ( dist > 480.0f ) {
			distFade = ( 780.0f - dist ) * ( 1.0f / 300.0f );
		}

		scale = 0.24f * shaftIntensity * h->intensity * angleFade * distFade;
		r = (int)( h->color[0] * scale * 255.0f );
		g = (int)( h->color[1] * scale * 255.0f );
		b = (int)( h->color[2] * scale * 255.0f );
		if ( r > 76 ) r = 76;
		if ( g > 76 ) g = 76;
		if ( b > 76 ) b = 76;
		if ( r + g + b < 4 ) {
			continue;
		}

		if ( !drawn ) {
			RB_BeginSurface( tr.lightShaftShader, 0 );
		}
		drawn++;

		RB_CHECKOVERFLOW( 4, 6 );
#ifdef USE_VBO
		tess.surfType = SF_TRIANGLES;
#endif

		VectorCopy( h->origin, p0 );
		VectorMA( h->origin, h->shaftLength, h->normal, p1 );
		w0 = h->radius * 0.36f;
		w1 = h->radius * 0.78f;

		c.rgba[0] = (byte)r;
		c.rgba[1] = (byte)g;
		c.rgba[2] = (byte)b;
		c.rgba[3] = 255;

		ndx = tess.numVertexes;
		tess.xyz[ndx + 0][0] = p0[0] - side[0] * w0;
		tess.xyz[ndx + 0][1] = p0[1] - side[1] * w0;
		tess.xyz[ndx + 0][2] = p0[2] - side[2] * w0;

		tess.xyz[ndx + 1][0] = p0[0] + side[0] * w0;
		tess.xyz[ndx + 1][1] = p0[1] + side[1] * w0;
		tess.xyz[ndx + 1][2] = p0[2] + side[2] * w0;

		tess.xyz[ndx + 2][0] = p1[0] + side[0] * w1;
		tess.xyz[ndx + 2][1] = p1[1] + side[1] * w1;
		tess.xyz[ndx + 2][2] = p1[2] + side[2] * w1;

		tess.xyz[ndx + 3][0] = p1[0] - side[0] * w1;
		tess.xyz[ndx + 3][1] = p1[1] - side[1] * w1;
		tess.xyz[ndx + 3][2] = p1[2] - side[2] * w1;

		tess.texCoords[0][ndx + 0][0] = 0.0f; tess.texCoords[0][ndx + 0][1] = 0.0f;
		tess.texCoords[0][ndx + 1][0] = 1.0f; tess.texCoords[0][ndx + 1][1] = 0.0f;
		tess.texCoords[0][ndx + 2][0] = 1.0f; tess.texCoords[0][ndx + 2][1] = 1.0f;
		tess.texCoords[0][ndx + 3][0] = 0.0f; tess.texCoords[0][ndx + 3][1] = 1.0f;

		tess.vertexColors[ndx + 0] = c;
		tess.vertexColors[ndx + 1] = c;
		tess.vertexColors[ndx + 2] = c;
		tess.vertexColors[ndx + 3] = c;

		tess.indexes[tess.numIndexes + 0] = ndx + 0;
		tess.indexes[tess.numIndexes + 1] = ndx + 1;
		tess.indexes[tess.numIndexes + 2] = ndx + 2;
		tess.indexes[tess.numIndexes + 3] = ndx + 0;
		tess.indexes[tess.numIndexes + 4] = ndx + 2;
		tess.indexes[tess.numIndexes + 5] = ndx + 3;

		tess.numVertexes += 4;
		tess.numIndexes += 6;
	}

	if ( drawn ) {
		RB_EndSurface();
	}
}


/*
==================
RB_RenderContactShadows

Zero-FBO soft radial contact shadows grounded onto BSP floors beneath characters,
Borg, and grounded props in ONE single batched Z-tested draw call. Deduplicates
multi-part MD3 character entities (legs/torso/head/weapon) into a single clean shadow.
==================
*/
typedef struct {
	vec3_t	pos;
	float	radius;
	float	alpha;
} contactShadow_t;

#define MAX_CONTACT_SHADOWS 64

void RB_RenderContactShadows( void ) {
	contactShadow_t shadows[ MAX_CONTACT_SHADOWS ];
	int numShadows = 0;
	int i, j;

	if ( r_ohClassic && r_ohClassic->integer ) {
		return;
	}
	if ( !r_contactShadows || !r_contactShadows->integer || !tr.contactShadowShader ) {
		return;
	}
	if ( r_shadows && r_shadows->integer >= 2 ) {
		return; // stencil/projection shadows already active
	}
	if ( !tr.world || !tr.world->nodes || backEnd.refdef.num_entities <= 0 ) {
		return;
	}
	if ( backEnd.isHyperspace || vk.renderPassIndex == RENDER_PASS_SCREENMAP ) {
		return;
	}
	if ( backEnd.refdef.rdflags & RDF_NOWORLDMODEL ) {
		return;
	}

	for ( i = 0; i < backEnd.refdef.num_entities; i++ ) {
		const trRefEntity_t *ent = &backEnd.refdef.entities[i];
		const model_t *mod;
		vec3_t mins, maxs, toEnt;
		float dist2, dist, rx, ry, rad, floorZ, feetZ, height, shRad, heightFade, distFade, shAlpha;
		qboolean foundFloor = qfalse;

		if ( ent->e.reType != RT_MODEL || !ent->e.hModel ) {
			continue;
		}
		if ( ent->e.renderfx & ( RF_FIRST_PERSON | RF_DEPTHHACK | RF_NOSHADOW ) ) {
			continue;
		}
		if ( ( ent->e.renderfx & RF_THIRD_PERSON ) && ( backEnd.viewParms.portalView == PV_NONE ) ) {
			continue;
		}

		mod = R_GetModelByHandle( ent->e.hModel );
		if ( !mod || mod->type == MOD_BRUSH || mod->type == MOD_BAD ) {
			continue;
		}

		dist2 = DistanceSquared( backEnd.viewParms.or.origin, ent->e.origin );
		if ( dist2 > 920.0f * 920.0f ) {
			continue;
		}

		VectorSubtract( ent->e.origin, backEnd.viewParms.or.origin, toEnt );
		if ( DotProduct( toEnt, backEnd.viewParms.or.axis[0] ) < -48.0f ) {
			continue;
		}

		R_ModelBounds( ent->e.hModel, mins, maxs );
		rx = ( maxs[0] - mins[0] ) * 0.5f;
		ry = ( maxs[1] - mins[1] ) * 0.5f;
		rad = MAX( rx, ry );
		if ( rad < 7.0f || rad > 56.0f ) {
			continue;
		}

		if ( ( ent->e.renderfx & RF_SHADOW_PLANE ) &&
			ent->e.shadowPlane < ent->e.origin[2] + 8.0f &&
			( ent->e.origin[2] - ent->e.shadowPlane ) < 72.0f ) {
			floorZ = ent->e.shadowPlane;
			foundFloor = qtrue;
		} else {
			vec3_t probe;
			float dz;
			probe[0] = ent->e.origin[0];
			probe[1] = ent->e.origin[1];
			probe[2] = ent->e.origin[2] + 4.0f;
			if ( R_WorldPointCluster( probe ) < 0 ) {
				continue; // inside solid geometry
			}
			for ( dz = 4.0f; dz <= 76.0f; dz += 4.0f ) {
				probe[2] = ent->e.origin[2] + 4.0f - dz;
				if ( R_WorldPointCluster( probe ) < 0 ) {
					float lo = probe[2];
					float hi = probe[2] + 4.0f;
					float midZ;
					int b;
					for ( b = 0; b < 2; b++ ) {
						midZ = 0.5f * ( lo + hi );
						probe[2] = midZ;
						if ( R_WorldPointCluster( probe ) < 0 ) {
							lo = midZ;
						} else {
							hi = midZ;
						}
					}
					floorZ = hi;
					foundFloor = qtrue;
					break;
				}
			}
		}

		if ( !foundFloor ) {
			continue;
		}

		feetZ = ent->e.origin[2] + mins[2];
		height = feetZ - floorZ;
		if ( height < 0.0f ) height = 0.0f;
		if ( height > 44.0f ) {
			continue; // ceiling/wall prop or high airborne object
		}

		dist = sqrtf( dist2 );
		heightFade = 1.0f - height * ( 1.0f / 46.0f );
		distFade = ( dist > 620.0f ) ? ( ( 920.0f - dist ) * ( 1.0f / 300.0f ) ) : 1.0f;
		shRad = Com_Clamp( 15.0f, 34.0f, rad * 1.15f + 5.0f ) * ( 1.0f + height * 0.008f );
		shAlpha = 0.54f * heightFade * distFade;
		if ( shAlpha < 0.04f ) {
			continue;
		}

		// Merge multi-part MD3 entities (legs/torso/head/weapon) sharing the same floor footprint
		for ( j = 0; j < numShadows; j++ ) {
			float dx = shadows[j].pos[0] - ent->e.origin[0];
			float dy = shadows[j].pos[1] - ent->e.origin[1];
			float dz = fabsf( shadows[j].pos[2] - floorZ );
			if ( ( dx * dx + dy * dy ) < 18.0f * 18.0f && dz < 14.0f ) {
				if ( shRad > shadows[j].radius ) shadows[j].radius = shRad;
				if ( shAlpha > shadows[j].alpha ) shadows[j].alpha = shAlpha;
				break;
			}
		}
		if ( j < numShadows ) {
			continue;
		}
		if ( numShadows >= MAX_CONTACT_SHADOWS ) {
			break;
		}

		shadows[numShadows].pos[0] = ent->e.origin[0];
		shadows[numShadows].pos[1] = ent->e.origin[1];
		shadows[numShadows].pos[2] = floorZ;
		shadows[numShadows].radius = shRad;
		shadows[numShadows].alpha = shAlpha;
		numShadows++;
	}

	if ( numShadows <= 0 ) {
		return;
	}

	backEnd.currentEntity = &tr.worldEntity;
	backEnd.or = backEnd.viewParms.world;
	tess.depthRange = DEPTH_RANGE_NORMAL;

	Com_Memcpy( vk_world.modelview_transform, backEnd.viewParms.world.modelMatrix, sizeof( vk_world.modelview_transform ) );
	vk_update_mvp( NULL );

	RB_BeginSurface( tr.contactShadowShader, 0 );
	for ( i = 0; i < numShadows; i++ ) {
		vec3_t center, left, up;
		color4ub_t c;
		int a = (int)( shadows[i].alpha * 255.0f + 0.5f );
		if ( a > 160 ) a = 160;
		center[0] = shadows[i].pos[0];
		center[1] = shadows[i].pos[1];
		center[2] = shadows[i].pos[2] + 1.25f;
		left[0] = shadows[i].radius; left[1] = 0.0f; left[2] = 0.0f;
		up[0]   = 0.0f; up[1] = shadows[i].radius; up[2] = 0.0f;
		c.rgba[0] = 0;
		c.rgba[1] = 0;
		c.rgba[2] = 0;
		c.rgba[3] = (byte)a;
		RB_AddQuadStamp( center, left, up, c );
	}
	RB_EndSurface();
}


/*
==================
RB_RenderAtmosphere

Zero-FBO depth-sliced atmospheric air haze rendered as 6 hardware Z-tested
fullscreen perspective planes (Early-Z rejects near geometry automatically).
Automatically tints to the current room's ambient lighting for natural depth
separation in long Voyager corridors and cavernous Borg chambers.
==================
*/
void RB_RenderAtmosphere( void ) {
	static const float sliceDist[2]  = { 620.0f, 1250.0f };
	static const float sliceAlpha[2] = { 0.036f, 0.044f  };
	static vec3_t smoothCol = { 0.14f, 0.17f, 0.21f };
	static qboolean colInited = qfalse;
	vec3_t amb, dir, ldir, targetCol, camPos;
	float intensity, tanX, tanY, maxZ;
	int i, drawn = 0;

	if ( r_ohClassic && r_ohClassic->integer ) {
		return;
	}
	if ( !r_atmosphere || !r_atmosphere->integer || !tr.atmosphereShader ) {
		return;
	}
	if ( backEnd.isHyperspace || backEnd.viewParms.portalView != PV_NONE || vk.renderPassIndex == RENDER_PASS_SCREENMAP ) {
		return;
	}
	if ( backEnd.refdef.rdflags & RDF_NOWORLDMODEL ) {
		return;
	}

	intensity = r_atmosphereIntensity ? Com_Clamp( 0.0f, 1.5f, r_atmosphereIntensity->value ) : 0.50f;
	if ( intensity < 0.01f ) {
		return;
	}

	VectorCopy( backEnd.viewParms.or.origin, camPos );
	if ( tr.world && tr.world->lightGridData ) {
		R_LightForPoint( camPos, amb, dir, ldir );
		targetCol[0] = Com_Clamp( 0.05f, 0.40f, ( amb[0] * 0.70f + dir[0] * 0.30f ) * ( 0.60f / 255.0f ) );
		targetCol[1] = Com_Clamp( 0.05f, 0.40f, ( amb[1] * 0.70f + dir[1] * 0.30f ) * ( 0.60f / 255.0f ) );
		targetCol[2] = Com_Clamp( 0.05f, 0.40f, ( amb[2] * 0.70f + dir[2] * 0.30f ) * ( 0.60f / 255.0f ) );
		targetCol[0] = targetCol[0] * 0.70f + 0.13f * 0.30f;
		targetCol[1] = targetCol[1] * 0.70f + 0.16f * 0.30f;
		targetCol[2] = targetCol[2] * 0.70f + 0.20f * 0.30f;
	} else {
		targetCol[0] = 0.13f;
		targetCol[1] = 0.16f;
		targetCol[2] = 0.20f;
	}

	if ( !colInited ) {
		VectorCopy( targetCol, smoothCol );
		colInited = qtrue;
	} else {
		smoothCol[0] += ( targetCol[0] - smoothCol[0] ) * 0.06f;
		smoothCol[1] += ( targetCol[1] - smoothCol[1] ) * 0.06f;
		smoothCol[2] += ( targetCol[2] - smoothCol[2] ) * 0.06f;
	}

	tanX = tanf( DEG2RAD( backEnd.viewParms.fovX * 0.5f ) ) * 1.06f;
	tanY = tanf( DEG2RAD( backEnd.viewParms.fovY * 0.5f ) ) * 1.06f;
	maxZ = backEnd.viewParms.zFar * 0.94f;

	backEnd.currentEntity = &tr.worldEntity;
	backEnd.or = backEnd.viewParms.world;
	tess.depthRange = DEPTH_RANGE_NORMAL;

	Com_Memcpy( vk_world.modelview_transform, backEnd.viewParms.world.modelMatrix, sizeof( vk_world.modelview_transform ) );
	vk_update_mvp( NULL );

	for ( i = 0; i < 2; i++ ) {
		vec3_t center, left, up;
		color4ub_t c;
		float d = sliceDist[i];
		int a;

		if ( d >= maxZ ) {
			break;
		}
		a = (int)( sliceAlpha[i] * intensity * 255.0f + 0.5f );
		if ( a < 1 ) {
			continue;
		}
		if ( a > 18 ) {
			a = 18;
		}

		if ( !drawn ) {
			RB_BeginSurface( tr.atmosphereShader, 0 );
			drawn = 1;
		}

		VectorMA( camPos, d, backEnd.viewParms.or.axis[0], center );
		VectorScale( backEnd.viewParms.or.axis[1], d * tanX, left );
		VectorScale( backEnd.viewParms.or.axis[2], d * tanY, up );

		c.rgba[0] = (byte)( smoothCol[0] * 255.0f );
		c.rgba[1] = (byte)( smoothCol[1] * 255.0f );
		c.rgba[2] = (byte)( smoothCol[2] * 255.0f );
		c.rgba[3] = (byte)a;

		RB_AddQuadStamp( center, left, up, c );
	}

	if ( drawn ) {
		RB_EndSurface();
	}
}


void RB_RenderFlares( void ) {
	flare_t		*f;
	flare_t		**prev;
	qboolean	draw;
	float		*m;
	beamCapHalo_t beamCaps[ MAX_BEAM_CAP_HALOS ];
	int			numBeamCaps = 0;

	// Single shared world-space perspective MVP setup for all zero-FBO Direct-FX batched passes
	if ( !( r_ohClassic && r_ohClassic->integer ) &&
		vk.renderPassIndex != RENDER_PASS_SCREENMAP && !backEnd.isHyperspace ) {
		backEnd.currentEntity = &tr.worldEntity;
		backEnd.or = backEnd.viewParms.world;
		tess.depthRange = DEPTH_RANGE_NORMAL;
		Com_Memcpy( vk_world.modelview_transform, backEnd.viewParms.world.modelMatrix, sizeof( vk_world.modelview_transform ) );
		vk_update_mvp( NULL );

		RB_RenderBeamGlow( beamCaps, &numBeamCaps );
		RB_RenderLightShafts();
		RB_RenderBloomHalos( beamCaps, numBeamCaps );
	} else {
		VectorClear( rb_beamEdgeGlow );
	}

	if ( !r_flares->integer ) {
		return;
	}

	// Flare visibility is tested by drawing a point through vk.dot_pipeline,
	// which writes a storage-buffer flag through a fragment shader (there is no
	// depth readback in Vulkan; see RB_TestFlare). Both the pipeline and the
	// storage-buffer layout only exist when the device advertises
	// fragmentStoresAndAtomics -- R_ClearFlares() already uses exactly this test,
	// and vk.dot_pipeline is only created under it (vk.c, "flare visibility test
	// dot"). Without this guard RB_TestFlare() would bind the default pipeline
	// and then bind vk.storage.descriptor against vk.pipeline_layout_storage,
	// a descriptor set that is not compatible with that pipeline's layout: an
	// invalid-usage path on a device where flares can never be visible anyway.
	if ( !vk.fragmentStores ) {
		return;
	}

	if ( vk.renderPassIndex == RENDER_PASS_SCREENMAP ) {
		return;
	}

	if ( backEnd.isHyperspace ) {
		return;
	}

	// Reset currentEntity to world so that any previously referenced entities
	// don't have influence on the rendering of these flares (i.e. RF_ renderer flags).
	backEnd.currentEntity = &tr.worldEntity;
	backEnd.or = backEnd.viewParms.world;

	// Dynamic light halos are now rendered in a single depth-tested batch by RB_RenderDlightCoronas() above.

	// perform z buffer readback on each flare in this view
	draw = qfalse;
	prev = &r_activeFlares;
	while ( ( f = *prev ) != NULL ) {
		// throw out any flares that weren't added last frame
		if ( backEnd.viewParms.frameCount - f->addedFrame > 0 && f->portalView == backEnd.viewParms.portalView ) {
			*prev = f->next;
			f->next = r_inactiveFlares;
			r_inactiveFlares = f;
			continue;
		}

		// don't draw any here that aren't from this scene / portal
		f->drawIntensity = 0;
		if ( f->frameSceneNum == backEnd.viewParms.frameSceneNum && f->portalView == backEnd.viewParms.portalView ) {
			RB_TestFlare( f );
			if ( f->testCount == 0 ) {
				// recently added, wait 1 frame for test result
			} else if ( f->drawIntensity ) {
				draw = qtrue;
			} else {
				// this flare has completely faded out, so remove it from the chain
				*prev = f->next;
				f->next = r_inactiveFlares;
				r_inactiveFlares = f;
				continue;
			}
		}

		prev = &f->next;
	}

	if ( !draw ) {
		return;		// none visible
	}

#ifdef USE_REVERSED_DEPTH
	m = vk_ortho( backEnd.viewParms.viewportX, backEnd.viewParms.viewportX + backEnd.viewParms.viewportWidth,
		backEnd.viewParms.viewportY, backEnd.viewParms.viewportY + backEnd.viewParms.viewportHeight, 1.0, 0.0 );
#else
	m = vk_ortho( backEnd.viewParms.viewportX, backEnd.viewParms.viewportX + backEnd.viewParms.viewportWidth,
		backEnd.viewParms.viewportY, backEnd.viewParms.viewportY + backEnd.viewParms.viewportHeight, 0.0, 1.0 );
#endif

	vk_update_mvp( m );

	for ( f = r_activeFlares ; f ; f = f->next ) {
		if ( f->frameSceneNum == backEnd.viewParms.frameSceneNum && f->portalView == backEnd.viewParms.portalView && f->drawIntensity ) {
			RB_RenderFlare( f );
		}
	}

	//Com_Memcpy( vk_world.modelview_transform, modelMatrix_original, sizeof( modelMatrix_original ) );
	//vk_update_mvp( NULL );
}


/*
==================
RB_RenderDirectVignette

Zero-FBO, zero-subpass cinematic edge vignette + dynamic-light peripheral glow
drawn as single fullscreen quads at the end of 3D world rendering (strictly
before 2D HUD draws). Uses the exact smoothstep(0.45, 1.55, r^2) curve as
direct_post.frag.
==================
*/
void RB_RenderDirectVignette( void ) {
	static vec3_t smoothGlow = { 0.0f, 0.0f, 0.0f };
	float		strength = 0.0f;
	float		*m;
	color4ub_t	c;
	int			vigAlpha = 0;
	qboolean	doVig = qfalse;
	qboolean	doGlow = qfalse;
	vec3_t		targetGlow = { 0.0f, 0.0f, 0.0f };

	if ( r_ohClassic && r_ohClassic->integer ) {
		VectorClear( smoothGlow );
		return;
	}
	if ( backEnd.isHyperspace || backEnd.viewParms.portalView != PV_NONE || vk.renderPassIndex == RENDER_PASS_SCREENMAP ) {
		return;
	}
	if ( backEnd.refdef.rdflags & RDF_NOWORLDMODEL ) {
		return;
	}

	if ( !vk.fboActive && !vk.directPostActive && r_vignette && tr.vignetteShader ) {
		strength = Com_Clamp( 0.0f, 0.5f, r_vignette->value );
		if ( strength >= 0.005f ) {
			vigAlpha = (int)( strength * 255.0f + 0.5f );
			if ( vigAlpha > 255 ) vigAlpha = 255;
			if ( vigAlpha > 0 ) {
				doVig = qtrue;
			}
		}
	}

	if ( r_dlightGlow && r_dlightGlow->integer && tr.edgeGlowShader ) {
		int i;
		for ( i = 0; i < backEnd.refdef.num_dlights; i++ ) {
			const dlight_t *l = &backEnd.refdef.dlights[i];
			float range = l->radius * 1.45f + 110.0f;
			float dist = Distance( backEnd.viewParms.or.origin, l->origin );
			if ( dist < range && range > 1.0f ) {
				float fall = 1.0f - ( dist / range );
				float w = fall * fall * 0.24f;
				targetGlow[0] += l->color[0] * w;
				targetGlow[1] += l->color[1] * w;
				targetGlow[2] += l->color[2] * w;
			}
		}
		// Include zero-dlight-cost player weapon beam glow (e.g., firing Phaser)
		targetGlow[0] += rb_beamEdgeGlow[0];
		targetGlow[1] += rb_beamEdgeGlow[1];
		targetGlow[2] += rb_beamEdgeGlow[2];
		targetGlow[0] = Com_Clamp( 0.0f, 0.26f, targetGlow[0] );
		targetGlow[1] = Com_Clamp( 0.0f, 0.26f, targetGlow[1] );
		targetGlow[2] = Com_Clamp( 0.0f, 0.26f, targetGlow[2] );

		for ( i = 0; i < 3; i++ ) {
			float rate = ( targetGlow[i] > smoothGlow[i] ) ? 0.45f : 0.18f;
			smoothGlow[i] += ( targetGlow[i] - smoothGlow[i] ) * rate;
		}
		if ( smoothGlow[0] + smoothGlow[1] + smoothGlow[2] > 0.012f ) {
			doGlow = qtrue;
		}
	} else {
		VectorClear( smoothGlow );
	}

	if ( !doVig && !doGlow ) {
		return;
	}

	backEnd.currentEntity = &tr.worldEntity;
	backEnd.or = backEnd.viewParms.world;
	tess.depthRange = DEPTH_RANGE_NORMAL;

#ifdef USE_REVERSED_DEPTH
	m = vk_ortho( backEnd.viewParms.viewportX, backEnd.viewParms.viewportX + backEnd.viewParms.viewportWidth,
		backEnd.viewParms.viewportY, backEnd.viewParms.viewportY + backEnd.viewParms.viewportHeight, 1.0, 0.0 );
#else
	m = vk_ortho( backEnd.viewParms.viewportX, backEnd.viewParms.viewportX + backEnd.viewParms.viewportWidth,
		backEnd.viewParms.viewportY, backEnd.viewParms.viewportY + backEnd.viewParms.viewportHeight, 0.0, 1.0 );
#endif
	vk_update_mvp( m );

	if ( doVig ) {
		c.rgba[0] = 0;
		c.rgba[1] = 0;
		c.rgba[2] = 0;
		c.rgba[3] = (byte)vigAlpha;

		RB_BeginSurface( tr.vignetteShader, 0 );
		RB_AddQuadStamp2( backEnd.viewParms.viewportX, backEnd.viewParms.viewportY,
			backEnd.viewParms.viewportWidth, backEnd.viewParms.viewportHeight,
			0.0f, 0.0f, 1.0f, 1.0f, c );
		RB_EndSurface();
	}

	if ( doGlow ) {
		c.rgba[0] = (byte)( Com_Clamp( 0.0f, 1.0f, smoothGlow[0] ) * 255.0f );
		c.rgba[1] = (byte)( Com_Clamp( 0.0f, 1.0f, smoothGlow[1] ) * 255.0f );
		c.rgba[2] = (byte)( Com_Clamp( 0.0f, 1.0f, smoothGlow[2] ) * 255.0f );
		c.rgba[3] = 255;

		RB_BeginSurface( tr.edgeGlowShader, 0 );
		RB_AddQuadStamp2( backEnd.viewParms.viewportX, backEnd.viewParms.viewportY,
			backEnd.viewParms.viewportWidth, backEnd.viewParms.viewportHeight,
			0.0f, 0.0f, 1.0f, 1.0f, c );
		RB_EndSurface();
	}
}
