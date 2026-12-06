#include "ui_local.h"

//===================================================================
//
// OpenHazard Settings Menu (Pure Zero-FBO Direct-FX / HD / Widescreen / HRTF)
//
// Accessible from the 6th Setup top-bar slot (directly under DEFAULTS /
// STANDARD) across all Singleplayer Setup screens. Organized into two
// authentic LCARS left-column sub-tabs:
//   - Page 0: DIRECT-FX (MSAA, HD Textures, Normal Maps, Fake-Bloom,
//             Tonemapping+Dither, Vignette, Entity Light, Dynamic Lights, Anisotropy)
//   - Page 1: SYSTEM / AUDIO (Sync/Present, ASTC, LOD Bias, Widescreen FOV,
//             GPU Auto-Tune, OpenAL 3D HRTF)
//
//===================================================================

static struct
{
	qhandle_t	swooshTop;
	qhandle_t	swooshBottom;
} oh_cache;

static menuframework_s	s_oh_menu;
static menuaction_s		s_oh_apply_action;
static menubitmap_s		s_oh_tab_gfx;
static menubitmap_s		s_oh_tab_sys;

// Page 0: Pure Zero-FBO Direct-FX
static menulist_s		s_oh_msaa_list;
static menulist_s		s_oh_hdtex_list;
static menulist_s		s_oh_normal_list;
static menulist_s		s_oh_fbloom_list;
static menulist_s		s_oh_tonemap_list;
static menulist_s		s_oh_vignette_list;
static menulist_s		s_oh_entlight_list;
static menulist_s		s_oh_dlight_list;
static menulist_s		s_oh_aniso_list;

// Page 1: System / Audio
static menulist_s		s_oh_present_list;
static menulist_s		s_oh_astc_list;
static menulist_s		s_oh_lodbias_list;
static menulist_s		s_oh_fov_list;
static menulist_s		s_oh_autotune_list;
static menulist_s		s_oh_hrtf_list;
static menulist_s		s_oh_restored_list;

#define ID_OH_MSAA			201
#define ID_OH_HDTEX			202
#define ID_OH_NORMALMAP		203
#define ID_OH_FAKEBLOOM		204
#define ID_OH_TONEMAP		205
#define ID_OH_VIGNETTE		206
#define ID_OH_ENTLIGHT		207
#define ID_OH_DLIGHT		208
#define ID_OH_ANISO			209
#define ID_OH_PRESENT		210
#define ID_OH_ASTC			211
#define ID_OH_LODBIAS		212
#define ID_OH_FOV			213
#define ID_OH_AUTOTUNE		214
#define ID_OH_HRTF			215
#define ID_OH_APPLY			216
#define ID_OH_TAB_GFX		217
#define ID_OH_TAB_SYS		218
#define ID_OH_RESTORED		219

typedef struct
{
	int	msaa;
	int	hdtex;
	int	normalmap;
	int	fakebloom;
	int	tonemap;
	int	vignette;
	int	entlight;
	int	dlight;
	int	aniso;
	int	present;
	int	astc;
	int	lodbias;
	int	fov;
	int	autotune;
	int	hrtf;
	int	restored;
} ohValues_t;

static ohValues_t	s_oh_initial;
static ohValues_t	s_oh_current;
static int			s_oh_page = 0;

static const char *s_oh_msaa_en[]     = { "OFF", "2X", "4X", "8X", 0 };
static const char *s_oh_msaa_de[]     = { "AUS", "2X", "4X", "8X", 0 };

static const char *s_oh_hdtex_en[]    = { "OFF (2000)", "ON (2X HD)", 0 };
static const char *s_oh_hdtex_de[]    = { "AUS (2000)", "AN (2X HD)", 0 };

static const char *s_oh_normal_en[]   = { "OFF", "NORMAL", "STRONG", 0 };
static const char *s_oh_normal_de[]   = { "AUS", "NORMAL", "STARK", 0 };

static const char *s_oh_fbloom_en[]   = { "OFF", "NORMAL", "STRONG", 0 };
static const char *s_oh_fbloom_de[]   = { "AUS", "NORMAL", "STARK", 0 };

static const char *s_oh_tonemap_en[]  = { "OFF (CLASSIC)", "FILMIC + DITHER", 0 };
static const char *s_oh_tonemap_de[]  = { "AUS (KLASS.)", "FILMIC + DITHER", 0 };

static const char *s_oh_vig_en[]      = { "OFF", "SUBTLE (0.12)", "STRONG (0.25)", 0 };
static const char *s_oh_vig_de[]      = { "AUS", "FEIN (0.12)", "STARK (0.25)", 0 };

static const char *s_oh_ent_en[]      = { "CLASSIC", "ENHANCED", 0 };
static const char *s_oh_ent_de[]      = { "KLASSISCH", "ERWEITERT", 0 };

static const char *s_oh_dlight_en[]   = { "CLASSIC (0.5)", "ENHANCED (0.9)", "MAX (1.0)", 0 };
static const char *s_oh_dlight_de[]   = { "KLASS. (0.5)", "STARK (0.9)", "MAX (1.0)", 0 };

static const char *s_oh_aniso_en[]    = { "OFF", "4X", "8X", "16X", 0 };
static const char *s_oh_aniso_de[]    = { "AUS", "4X", "8X", "16X", 0 };

static const char *s_oh_present_en[]  = { "OFF (IMMEDIATE)", "VSYNC (FIFO)", "MAILBOX", 0 };
static const char *s_oh_present_de[]  = { "AUS (MAX FPS)", "VSYNC (FIFO)", "MAILBOX", 0 };

static const char *s_oh_astc_en[]     = { "OFF (RGBA8)", "ON (KTX1 ASTC)", 0 };
static const char *s_oh_astc_de[]     = { "AUS (RGBA8)", "AN (KTX1 ASTC)", 0 };

static const char *s_oh_lod_en[]      = { "NEUTRAL (0.0)", "SHARP (-0.35)", "ULTRA (-0.70)", 0 };
static const char *s_oh_lod_de[]      = { "NEUTRAL (0.0)", "SCHARF (-0.35)", "ULTRA (-0.70)", 0 };

static const char *s_oh_fov_en[]      = { "4:3 (CLASSIC)", "HOR+ (16:9)", 0 };
static const char *s_oh_fov_de[]      = { "4:3 (KLASSISCH)", "HOR+ (16:9)", 0 };

static const char *s_oh_auto_en[]     = { "MANUAL", "AUTO (PI / SBC)", 0 };
static const char *s_oh_auto_de[]     = { "MANUELL", "AUTO (PI / SBC)", 0 };

static const char *s_oh_hrtf_en[]     = { "AUTO", "OFF (STEREO)", "ON (3D AUDIO)", 0 };
static const char *s_oh_hrtf_de[]     = { "AUTO", "AUS (STEREO)", "AN (3D-AUDIO)", 0 };

static const char *s_oh_restored_en[] = { "OFF (RETAIL)", "ON (RESTORED)", 0 };
static const char *s_oh_restored_de[] = { "AUS (ORIGINAL)", "AN (REAKTIVIERT)", 0 };

static void OpenHazard_RebuildMenu( qboolean reloadCvars );

static qboolean OpenHazard_IsGerman( void )
{
	char lang[32];
	ui.Cvar_VariableStringBuffer( "g_language", lang, sizeof( lang ) );
	return ( Q_stricmp( lang, "DEUTSCH" ) == 0 || Q_stricmp( lang, "GERMAN" ) == 0 ) ? qtrue : qfalse;
}

static char *OH_Str( qboolean de, const char *ger, const char *eng )
{
	return (char *)( de ? ger : eng );
}

void UI_OpenHazard_InitLabels( void )
{
	const qboolean de = OpenHazard_IsGerman();

	menu_normal_text[MNT_OH_FOOTNOTE] = (char *)"OPENHAZARD SETUP";

	menu_button_text[MBT_OPENHAZARD][0] = (char *)"OPENHAZARD";
	menu_button_text[MBT_OPENHAZARD][1] = OH_Str( de,
		"OPENHAZARD VULKAN DIRECT-FX, HD-TEXTUREN, WIDESCREEN UND 3D-AUDIO",
		"OPENHAZARD VULKAN DIRECT-FX, HD TEXTURES, WIDESCREEN AND 3D AUDIO" );

	menu_button_text[MBT_OH_TAB_GFX][0] = OH_Str( de, "DIRECT-FX", "DIRECT-FX" );
	menu_button_text[MBT_OH_TAB_GFX][1] = OH_Str( de,
		"FBO-FREIE VULKAN-EFFEKTE: MSAA, HD, NORMAL-MAPS, FAKE-BLOOM, FILMIC, VIGNETTE",
		"ZERO-FBO VULKAN FX: MSAA, HD, NORMAL MAPS, FAKE-BLOOM, FILMIC, VIGNETTE" );

	menu_button_text[MBT_OH_TAB_SYS][0] = OH_Str( de, "SYSTEM / AUDIO", "SYSTEM / AUDIO" );
	menu_button_text[MBT_OH_TAB_SYS][1] = OH_Str( de,
		"SYNC / MAILBOX, ASTC-TEXTUREN, LOD-SCHAERFE, HOR+ FOV, AUTO-TUNE & HRTF",
		"SYNC / MAILBOX, ASTC TEXTURES, LOD BIAS, HOR+ FOV, AUTO-TUNE & HRTF" );

	menu_button_text[MBT_OH_MSAA][0] = (char *)"MSAA";
	menu_button_text[MBT_OH_MSAA][1] = OH_Str( de,
		"ON-CHIP KANTENGLAETTUNG + ALPHA-TO-COVERAGE OHNE FBO (4X OPTIMAL AUF PI 5)",
		"ON-CHIP ANTI-ALIASING + ALPHA-TO-COVERAGE WITHOUT FBO (4X OPTIMAL ON PI 5)" );

	menu_button_text[MBT_OH_HDTEX][0] = OH_Str( de, "HD-TEXTUREN", "HD TEXTURES" );
	menu_button_text[MBT_OH_HDTEX][1] = OH_Str( de,
		"2X HD-TEXTURPAKET (ASTC/KTX1) STATT ORIGINAL-TEXTUREN VON 2000",
		"2X HD TEXTURE PACKS (ASTC/KTX1) INSTEAD OF ORIGINAL YEAR-2000 TEXTURES" );

	menu_button_text[MBT_OH_NORMALMAP][0] = OH_Str( de, "NORMAL-MAPS", "NORMAL MAPS" );
	menu_button_text[MBT_OH_NORMALMAP][1] = OH_Str( de,
		"TANGENT-SPACE RELIEF, FUGEN-MICRO-AO & METALL-GLANZ (0 FBO, LIVE)",
		"TANGENT-SPACE RELIEF, CREVICE MICRO-AO & METALLIC BEVEL GLINT (0 FBO, LIVE)" );

	menu_button_text[MBT_OH_FAKEBLOOM][0] = OH_Str( de, "FAKE-BLOOM", "FAKE BLOOM" );
	menu_button_text[MBT_OH_FAKEBLOOM][1] = OH_Str( de,
		"ZERO-FBO GAUSS-GLOW UM LAMPEN & LEUCHTFLAECHEN (1 BATCH-DRAW, LIVE)",
		"ZERO-FBO GAUSSIAN GLOW HALOS AROUND LIGHT FIXTURES (SINGLE BATCH, LIVE)" );

	menu_button_text[MBT_OH_TONEMAP][0] = (char *)"TONEMAPPING";
	menu_button_text[MBT_OH_TONEMAP][1] = OH_Str( de,
		"IN-SHADER FILMIC S-KURVE + IGN ANTI-BANDING DITHER OHNE FBO (LIVE)",
		"IN-SHADER FILMIC S-CURVE + IGN ANTI-BANDING DITHER WITHOUT FBO (LIVE)" );

	menu_button_text[MBT_OH_VIGNETTE][0] = (char *)"VIGNETTE";
	menu_button_text[MBT_OH_VIGNETTE][1] = OH_Str( de,
		"DEZENTE KINO-RANDABDUNKLUNG DER 3D-SZENE OHNE HUD-EINFLUSS (0 FBO, LIVE)",
		"SUBTLE CINEMATIC 3D-SCENE EDGE VIGNETTE WITHOUT DARKENING HUD (0 FBO, LIVE)" );

	menu_button_text[MBT_OH_ENTLIGHT][0] = OH_Str( de, "ENTITY-LICHT", "ENTITY LIGHT" );
	menu_button_text[MBT_OH_ENTLIGHT][1] = OH_Str( de,
		"HALF-LAMBERT, RIM-LIGHT & GLANZ AUF BORG, CREW & WAFFEN (0 GPU-KOSTEN)",
		"HALF-LAMBERT WRAP, RIM HIGHLIGHT & SPECULAR ON CHARACTERS & WEAPONS (0 GPU COST)" );

	menu_button_text[MBT_OH_DLIGHT][0] = OH_Str( de, "DYNAM. LICHT", "DYNAMIC LIGHTS" );
	menu_button_text[MBT_OH_DLIGHT][1] = OH_Str( de,
		"PER-PIXEL-LICHTER & GLOW-CORONAS FUER PHASER, BORG & EXPLOSIONEN (LIVE)",
		"PER-PIXEL DYNAMIC LIGHTS & GLOW CORONAS FOR PHASERS, BORG & EXPLOSIONS (LIVE)" );

	menu_button_text[MBT_OH_ANISO][0] = OH_Str( de, "ANISOTROPIE", "ANISOTROPY" );
	menu_button_text[MBT_OH_ANISO][1] = OH_Str( de,
		"ANISOTROPE TEXTURFILTERUNG FUER SCHARFE BOEDEN & WAENDE (16X AUF PI 5)",
		"ANISOTROPIC TEXTURE FILTERING FOR CRISP FLOORS & CORRIDORS (16X ON PI 5)" );

	menu_button_text[MBT_OH_PRESENT][0] = (char *)"SYNC / PRESENT";
	menu_button_text[MBT_OH_PRESENT][1] = OH_Str( de,
		"MAILBOX = KEIN TEARING & MINIMALER LAG, AUS = UNBEGRENZTE FPS",
		"MAILBOX = TEAR-FREE LOW LATENCY, OFF = UNCAPPED FPS, VSYNC = 60 HZ" );

	menu_button_text[MBT_OH_ASTC][0] = OH_Str( de, "ASTC-TEXTUREN", "ASTC TEXTURES" );
	menu_button_text[MBT_OH_ASTC][1] = OH_Str( de,
		"HARDWARE-ASTC KTX1 HD-PACKS (~70% WENIGER VRAM AUF PI/ARM64/APPLE)",
		"HARDWARE-ASTC KTX1 HD PACKS (~70% LESS VRAM ON PI / ARM64 / APPLE)" );

	menu_button_text[MBT_OH_LODBIAS][0] = OH_Str( de, "TEXTUR-LOD", "TEXTURE LOD" );
	menu_button_text[MBT_OH_LODBIAS][1] = OH_Str( de,
		"HARDWARE-MIPMAP-SCHAERFE BEI ANISOTROPISCHER FILTERUNG (0 MS)",
		"HARDWARE SAMPLER MIPMAP SHARPNESS WITH ANISOTROPIC FILTERING (0 MS)" );

	menu_button_text[MBT_OH_FOV][0] = (char *)"WIDESCREEN FOV";
	menu_button_text[MBT_OH_FOV][1] = OH_Str( de,
		"HOR+ BEHAELT 4:3-BILDHOEHE BEI 16:9/21:9 (KEIN TUNNELBLICK)",
		"HOR+ PRESERVES RETAIL VERTICAL FOV ON 16:9 / 21:9 DISPLAYS" );

	menu_button_text[MBT_OH_AUTOTUNE][0] = (char *)"GPU AUTO-TUNE";
	menu_button_text[MBT_OH_AUTOTUNE][1] = OH_Str( de,
		"AUTOMATISCHE OPTIMIERUNG FUER RASPBERRY PI 4/5 & SBC-GPUS",
		"AUTOMATIC MSAA / AF TUNING FOR RASPBERRY PI 4/5 & SBC GPUS" );

	menu_button_text[MBT_OH_HRTF][0] = (char *)"OPENAL 3D HRTF";
	menu_button_text[MBT_OH_HRTF][1] = OH_Str( de,
		"BINAURALER 3D-RAUMKLANG FUER KOPFHOERER (AUTO / AUS / AN)",
		"OPENAL SOFT BINAURAL 3D HEADPHONE SPATIALIZATION (AUTO / OFF / ON)" );

	menu_button_text[MBT_OH_RESTORED][0] = OH_Str( de, "GESTR. INHALTE", "RESTORED CONTENT" );
	menu_button_text[MBT_OH_RESTORED][1] = OH_Str( de,
		"REAKTIVIERT GESTRICHENE STORY-, BOSS-, HOLODECK- & BIBLIOTHEKS-INHALTE",
		"RESTORES CUT SP STORY, BOSS FIGHT, HOLODECK & LIBRARY CONTENT" );
}

static void OpenHazard_ReadCvars( ohValues_t *v )
{
	int   msaa     = (int)ui.Cvar_VariableValue( "r_ext_multisample" );
	int   hdtex    = (int)ui.Cvar_VariableValue( "r_hdTextures" );
	int   nm       = (int)ui.Cvar_VariableValue( "r_normalMapping" );
	float nmStr    = ui.Cvar_VariableValue( "r_normalStrength" );
	int   fb       = (int)ui.Cvar_VariableValue( "r_fakeBloom" );
	float fbInt    = ui.Cvar_VariableValue( "r_fakeBloomIntensity" );
	int   tonemap  = (int)ui.Cvar_VariableValue( "r_tonemap" );
	float vig      = ui.Cvar_VariableValue( "r_vignette" );
	int   entLight = (int)ui.Cvar_VariableValue( "r_entityLighting" );
	float dl       = ui.Cvar_VariableValue( "r_dlightScale" );
	int   afOn     = (int)ui.Cvar_VariableValue( "r_ext_texture_filter_anisotropic" );
	int   afMax    = (int)ui.Cvar_VariableValue( "r_ext_max_anisotropy" );
	int   swap     = (int)ui.Cvar_VariableValue( "r_swapInterval" );
	int   astc     = (int)ui.Cvar_VariableValue( "r_ext_compressed_textures" );
	float lod      = ui.Cvar_VariableValue( "r_mipLodBias" );
	int   fov      = (int)ui.Cvar_VariableValue( "cg_fovAspectAdjust" );
	int   autotune = (int)ui.Cvar_VariableValue( "r_gpuAutoTune" );
	int   hrtf     = (int)ui.Cvar_VariableValue( "s_alHrtf" );
	int   restored = (int)ui.Cvar_VariableValue( "g_restoreCutContent" );

	if ( msaa >= 8 )          v->msaa = 3;
	else if ( msaa >= 4 )     v->msaa = 2;
	else if ( msaa >= 2 )     v->msaa = 1;
	else                      v->msaa = 0;

	v->hdtex = hdtex ? 1 : 0;

	if ( !nm || nmStr < 0.05f ) v->normalmap = 0;
	else if ( nmStr >= 1.25f )  v->normalmap = 2;
	else                        v->normalmap = 1;

	if ( !fb || fbInt < 0.05f ) v->fakebloom = 0;
	else if ( fbInt >= 0.85f )  v->fakebloom = 2;
	else                        v->fakebloom = 1;

	v->tonemap = tonemap ? 1 : 0;

	if ( vig < 0.04f )        v->vignette = 0;
	else if ( vig >= 0.20f )  v->vignette = 2;
	else                      v->vignette = 1;

	v->entlight = entLight ? 1 : 0;

	if ( dl >= 0.95f )        v->dlight = 2;
	else if ( dl >= 0.70f )   v->dlight = 1;
	else                      v->dlight = 0;

	if ( !afOn || afMax < 2 ) v->aniso = 0;
	else if ( afMax >= 12 )   v->aniso = 3;
	else if ( afMax >= 6 )    v->aniso = 2;
	else                      v->aniso = 1;

	if ( swap >= 2 )          v->present = 2;
	else if ( swap == 1 )     v->present = 1;
	else                      v->present = 0;

	v->astc = astc ? 1 : 0;

	if ( lod <= -0.55f )      v->lodbias = 2;
	else if ( lod <= -0.15f ) v->lodbias = 1;
	else                      v->lodbias = 0;

	v->fov = fov ? 1 : 0;
	v->autotune = autotune ? 1 : 0;

	if ( hrtf > 0 )           v->hrtf = 2;
	else if ( hrtf == 0 )     v->hrtf = 1;
	else                      v->hrtf = 0;

	v->restored = restored ? 1 : 0;
}

static void OpenHazard_SyncControlsFromCurrent( void )
{
	s_oh_msaa_list.curvalue     = s_oh_current.msaa;
	s_oh_hdtex_list.curvalue    = s_oh_current.hdtex;
	s_oh_normal_list.curvalue   = s_oh_current.normalmap;
	s_oh_fbloom_list.curvalue   = s_oh_current.fakebloom;
	s_oh_tonemap_list.curvalue  = s_oh_current.tonemap;
	s_oh_vignette_list.curvalue = s_oh_current.vignette;
	s_oh_entlight_list.curvalue = s_oh_current.entlight;
	s_oh_dlight_list.curvalue   = s_oh_current.dlight;
	s_oh_aniso_list.curvalue    = s_oh_current.aniso;
	s_oh_present_list.curvalue  = s_oh_current.present;
	s_oh_astc_list.curvalue     = s_oh_current.astc;
	s_oh_lodbias_list.curvalue  = s_oh_current.lodbias;
	s_oh_fov_list.curvalue      = s_oh_current.fov;
	s_oh_autotune_list.curvalue = s_oh_current.autotune;
	s_oh_hrtf_list.curvalue     = s_oh_current.hrtf;
	s_oh_restored_list.curvalue = s_oh_current.restored;
}

static void OpenHazard_UpdateApplyState( void )
{
	qboolean changed = ( memcmp( &s_oh_current, &s_oh_initial, sizeof( s_oh_current ) ) != 0 ) ? qtrue : qfalse;

	if ( changed )
	{
		s_oh_apply_action.generic.flags &= ~QMF_GRAYED;
		s_oh_apply_action.generic.flags |= QMF_BLINK;
	}
	else
	{
		s_oh_apply_action.generic.flags |= QMF_GRAYED;
		s_oh_apply_action.generic.flags &= ~QMF_BLINK;
	}
}

static void OpenHazard_TabCallback( void *ptr, int notification )
{
	int id;
	if ( notification != QM_ACTIVATED )
		return;

	id = ((menucommon_s *)ptr)->id;
	if ( id == ID_OH_TAB_GFX && s_oh_page != 0 )
	{
		s_oh_page = 0;
		OpenHazard_RebuildMenu( qfalse );
	}
	else if ( id == ID_OH_TAB_SYS && s_oh_page != 1 )
	{
		s_oh_page = 1;
		OpenHazard_RebuildMenu( qfalse );
	}
}

static void OpenHazard_ControlCallback( void *ptr, int notification )
{
	int id;
	if ( notification != QM_ACTIVATED )
		return;

	id = ((menucommon_s *)ptr)->id;

	switch ( id )
	{
		case ID_OH_MSAA:      s_oh_current.msaa      = s_oh_msaa_list.curvalue;     break;
		case ID_OH_HDTEX:     s_oh_current.hdtex     = s_oh_hdtex_list.curvalue;    break;
		case ID_OH_NORMALMAP: s_oh_current.normalmap = s_oh_normal_list.curvalue;   break;
		case ID_OH_FAKEBLOOM: s_oh_current.fakebloom = s_oh_fbloom_list.curvalue;   break;
		case ID_OH_TONEMAP:   s_oh_current.tonemap   = s_oh_tonemap_list.curvalue;  break;
		case ID_OH_VIGNETTE:  s_oh_current.vignette  = s_oh_vignette_list.curvalue; break;
		case ID_OH_ENTLIGHT:  s_oh_current.entlight  = s_oh_entlight_list.curvalue; break;
		case ID_OH_DLIGHT:    s_oh_current.dlight    = s_oh_dlight_list.curvalue;   break;
		case ID_OH_ANISO:     s_oh_current.aniso     = s_oh_aniso_list.curvalue;    break;
		case ID_OH_PRESENT:   s_oh_current.present   = s_oh_present_list.curvalue;  break;
		case ID_OH_ASTC:      s_oh_current.astc      = s_oh_astc_list.curvalue;     break;
		case ID_OH_LODBIAS:   s_oh_current.lodbias   = s_oh_lodbias_list.curvalue;  break;
		case ID_OH_FOV:       s_oh_current.fov       = s_oh_fov_list.curvalue;      break;
		case ID_OH_AUTOTUNE:  s_oh_current.autotune  = s_oh_autotune_list.curvalue; break;
		case ID_OH_HRTF:      s_oh_current.hrtf      = s_oh_hrtf_list.curvalue;     break;
		case ID_OH_RESTORED:  s_oh_current.restored  = s_oh_restored_list.curvalue; break;
	}

	OpenHazard_SyncControlsFromCurrent();
	OpenHazard_UpdateApplyState();
}

static void OpenHazard_ApplyChanges( void *unused, int notification )
{
	static const int   msaaVals[]    = { 0, 2, 4, 8 };
	static const float normalVals[]  = { 0.0f, 1.0f, 1.4f };
	static const float fbloomVals[]  = { 0.0f, 0.60f, 1.00f };
	static const float vigVals[]     = { 0.0f, 0.12f, 0.25f };
	static const float dlightVals[]  = { 0.5f, 0.9f, 1.0f };
	static const int   anisoVals[]   = { 1, 4, 8, 16 };
	static const float lodVals[]     = { 0.0f, -0.35f, -0.70f };
	static const int   hrtfVals[]    = { -1, 0, 1 };

	qboolean needVidRestart = qfalse;
	qboolean needSndRestart = qfalse;
	int      prevFbo;
	int      prevDirectPost;

	if ( notification != QM_ACTIVATED )
		return;

	prevFbo        = (int)ui.Cvar_VariableValue( "r_fbo" );
	prevDirectPost = (int)ui.Cvar_VariableValue( "r_directPost" );

	// Latched hardware/texture cvars require vid_restart; pure Direct-FX toggles apply live!
	if ( prevFbo != 0 || prevDirectPost != 0 ||
	     s_oh_current.msaa     != s_oh_initial.msaa ||
	     s_oh_current.hdtex    != s_oh_initial.hdtex ||
	     s_oh_current.aniso    != s_oh_initial.aniso ||
	     s_oh_current.present  != s_oh_initial.present ||
	     s_oh_current.astc     != s_oh_initial.astc ||
	     s_oh_current.lodbias  != s_oh_initial.lodbias ||
	     s_oh_current.autotune != s_oh_initial.autotune )
	{
		needVidRestart = qtrue;
	}

	if ( s_oh_current.hrtf != s_oh_initial.hrtf )
	{
		needSndRestart = qtrue;
	}

	// Always keep Direct-FX strictly FBO-free and zero-subpass
	ui.Cvar_SetValue( "r_fbo", 0 );
	ui.Cvar_SetValue( "r_directPost", 0 );
	ui.Cvar_SetValue( "r_bloom", 0 );

	ui.Cvar_SetValue( "r_ext_multisample", (float)msaaVals[ s_oh_current.msaa ] );
	ui.Cvar_SetValue( "r_ext_alpha_to_coverage", ( s_oh_current.msaa > 0 ) ? 1.0f : 0.0f );
	ui.Cvar_SetValue( "r_hdTextures", (float)s_oh_current.hdtex );

	if ( s_oh_current.normalmap == 0 )
	{
		ui.Cvar_SetValue( "r_normalMapping", 0 );
	}
	else
	{
		ui.Cvar_SetValue( "r_normalMapping", 1 );
		ui.Cvar_SetValue( "r_normalStrength", normalVals[ s_oh_current.normalmap ] );
	}

	if ( s_oh_current.fakebloom == 0 )
	{
		ui.Cvar_SetValue( "r_fakeBloom", 0 );
	}
	else
	{
		ui.Cvar_SetValue( "r_fakeBloom", 1 );
		ui.Cvar_SetValue( "r_fakeBloomIntensity", fbloomVals[ s_oh_current.fakebloom ] );
	}

	ui.Cvar_SetValue( "r_tonemap", (float)s_oh_current.tonemap );
	ui.Cvar_SetValue( "r_dither", (float)s_oh_current.tonemap );
	ui.Cvar_SetValue( "r_vignette", vigVals[ s_oh_current.vignette ] );
	ui.Cvar_SetValue( "r_entityLighting", (float)s_oh_current.entlight );

	ui.Cvar_SetValue( "r_dlightScale", dlightVals[ s_oh_current.dlight ] );
	ui.Cvar_SetValue( "r_dlightMode", ( s_oh_current.dlight > 0 ) ? 2.0f : 0.0f );
	ui.Cvar_SetValue( "r_dlightFlares", ( s_oh_current.dlight > 0 ) ? 1.0f : 0.0f );
	if ( s_oh_current.dlight > 0 )
	{
		ui.Cvar_SetValue( "r_flares", 1 );
	}

	ui.Cvar_SetValue( "r_ext_texture_filter_anisotropic", ( s_oh_current.aniso > 0 ) ? 1.0f : 0.0f );
	ui.Cvar_SetValue( "r_ext_max_anisotropy", (float)anisoVals[ s_oh_current.aniso ] );

	ui.Cvar_SetValue( "r_swapInterval", (float)s_oh_current.present );
	ui.Cvar_SetValue( "r_ext_compressed_textures", (float)s_oh_current.astc );
	ui.Cvar_SetValue( "r_mipLodBias", lodVals[ s_oh_current.lodbias ] );
	ui.Cvar_SetValue( "cg_fovAspectAdjust", (float)s_oh_current.fov );
	ui.Cvar_SetValue( "r_gpuAutoTune", (float)s_oh_current.autotune );
	ui.Cvar_SetValue( "s_alHrtf", (float)hrtfVals[ s_oh_current.hrtf ] );
	ui.Cvar_SetValue( "g_restoreCutContent", (float)s_oh_current.restored );

	s_oh_initial = s_oh_current;
	OpenHazard_UpdateApplyState();

	if ( needSndRestart )
	{
		ui.Cmd_ExecuteText( EXEC_APPEND, "snd_restart 1\n" );
	}
	if ( needVidRestart )
	{
		ui.Cmd_ExecuteText( EXEC_APPEND, "vid_restart\n" );
	}
}

static void OpenHazard_MenuDraw( void )
{
	UI_MenuFrame( &s_oh_menu );

	UI_DrawProportionalString( 74,  66, "47-01",  UI_RIGHT | UI_TINYFONT, colorTable[CT_BLACK] );
	UI_DrawProportionalString( 74,  84, "74656",  UI_RIGHT | UI_TINYFONT, colorTable[CT_BLACK] );
	UI_DrawProportionalString( 74, 188, "101-VK", UI_RIGHT | UI_TINYFONT, colorTable[CT_BLACK] );
	UI_DrawProportionalString( 74, 395, "47988",  UI_RIGHT | UI_TINYFONT, colorTable[CT_BLACK] );

	UI_Setup_MenuButtons();

	// Decorative LCARS column below the 2 left-side sub-tabs
	ui.R_SetColor( colorTable[CT_DKPURPLE2] );
	UI_DrawHandlePic( 30, 256, 47, 133, uis.whiteShader );
	UI_DrawProportionalString( 74, 260, "250624", UI_RIGHT | UI_TINYFONT, colorTable[CT_BLACK] );

	// LCARS bracket around OpenHazard settings (matches Video menu frame)
	ui.R_SetColor( colorTable[CT_LTPURPLE1] );
	UI_DrawHandlePic( 158, 163,  16,  16, uis.graphicBracket1CornerLU );
	UI_DrawHandlePic( 158, 179,   8, 233, uis.whiteShader );
	UI_DrawHandlePic( 158, 412,  16, -16, uis.graphicBracket1CornerLU );

	UI_DrawHandlePic( 174, 163, 320,   8, uis.whiteShader );
	UI_DrawHandlePic( 494, 163, 128, 128, oh_cache.swooshTop );

	UI_DrawHandlePic( 501, 188, 110,  54, uis.whiteShader );
	UI_DrawHandlePic( 501, 348, 110,  55, uis.whiteShader );

	UI_DrawHandlePic( 494, 406, 128, 128, oh_cache.swooshBottom );
	UI_DrawHandlePic( 174, 420, 320,   8, uis.whiteShader );

	UI_DrawProportionalString( 606, 193, s_oh_page == 0 ? "DIRECT-FX" : "SYS / AUDIO", UI_RIGHT | UI_TINYFONT, colorTable[CT_BLACK] );
	UI_DrawProportionalString( 606, 390, s_oh_page == 0 ? "ZERO-FBO" : "ASTC / HRTF", UI_RIGHT | UI_TINYFONT, colorTable[CT_BLACK] );

	Menu_Draw( &s_oh_menu );
}

static sfxHandle_t OpenHazard_MenuKey( int key )
{
	return Menu_DefaultKey( &s_oh_menu, key );
}

static void OpenHazard_InitSpin( menulist_s *ctrl, int x, int y, int width, int id, int textEnum, const char **items )
{
	ctrl->generic.type     = MTYPE_SPINCONTROL;
	ctrl->generic.flags    = QMF_HIGHLIGHT_IF_FOCUS;
	ctrl->generic.x        = x;
	ctrl->generic.y        = y;
	ctrl->generic.id       = id;
	ctrl->generic.callback = OpenHazard_ControlCallback;
	ctrl->textEnum         = textEnum;
	ctrl->textcolor        = CT_BLACK;
	ctrl->textcolor2       = CT_WHITE;
	ctrl->color            = CT_DKPURPLE1;
	ctrl->color2           = CT_LTPURPLE1;
	ctrl->textX            = 5;
	ctrl->textY            = 2;
	ctrl->width            = width;
	ctrl->listnames        = NULL;
	ctrl->itemnames        = items;
}

void UI_OpenHazardMenu_Cache( void )
{
	oh_cache.swooshTop    = ui.R_RegisterShaderNoMip( "menu/common/swoosh_top.tga" );
	oh_cache.swooshBottom = ui.R_RegisterShaderNoMip( "menu/common/swoosh_bottom.tga" );
	UI_OpenHazard_InitLabels();
}

static void OpenHazard_RebuildMenu( qboolean reloadCvars )
{
	const qboolean de = OpenHazard_IsGerman();
	int x = 170;
	int y;
	int inc;
	int width = 148;

	UI_OpenHazardMenu_Cache();

	memset( &s_oh_menu, 0, sizeof( s_oh_menu ) );

	s_oh_menu.nitems               = 0;
	s_oh_menu.wrapAround           = qtrue;
	s_oh_menu.draw                 = OpenHazard_MenuDraw;
	s_oh_menu.key                  = OpenHazard_MenuKey;
	s_oh_menu.fullscreen           = qtrue;
	s_oh_menu.descX                = MENU_DESC_X;
	s_oh_menu.descY                = MENU_DESC_Y;
	s_oh_menu.titleX               = MENU_TITLE_X;
	s_oh_menu.titleY               = MENU_TITLE_Y;
	s_oh_menu.titleI               = MNT_CONTROLSMENU_TITLE;
	s_oh_menu.footNoteEnum         = MNT_OH_FOOTNOTE;

	// Left-column LCARS sub-tabs (matches Controls SetupMenu_SideButtons geometry)
	s_oh_tab_gfx.generic.type     = MTYPE_BITMAP;
	s_oh_tab_gfx.generic.flags    = ( s_oh_page == 0 ) ? QMF_GRAYED : QMF_HIGHLIGHT_IF_FOCUS;
	s_oh_tab_gfx.generic.x        = 30;
	s_oh_tab_gfx.generic.y        = 204;
	s_oh_tab_gfx.generic.name     = "menu/common/square.tga";
	s_oh_tab_gfx.generic.id       = ID_OH_TAB_GFX;
	s_oh_tab_gfx.generic.callback = OpenHazard_TabCallback;
	s_oh_tab_gfx.width            = MENU_BUTTON_MED_WIDTH - 10;
	s_oh_tab_gfx.height           = MENU_BUTTON_MED_HEIGHT;
	s_oh_tab_gfx.color            = CT_DKPURPLE1;
	s_oh_tab_gfx.color2           = CT_LTPURPLE1;
	s_oh_tab_gfx.textX            = 5;
	s_oh_tab_gfx.textY            = 1;
	s_oh_tab_gfx.textEnum         = MBT_OH_TAB_GFX;
	s_oh_tab_gfx.textcolor        = ( s_oh_page == 0 ) ? CT_LTGOLD1 : CT_BLACK;
	s_oh_tab_gfx.textcolor2       = ( s_oh_page == 0 ) ? CT_LTGOLD1 : CT_WHITE;

	s_oh_tab_sys.generic.type     = MTYPE_BITMAP;
	s_oh_tab_sys.generic.flags    = ( s_oh_page == 1 ) ? QMF_GRAYED : QMF_HIGHLIGHT_IF_FOCUS;
	s_oh_tab_sys.generic.x        = 30;
	s_oh_tab_sys.generic.y        = 204 + 6 + MENU_BUTTON_MED_HEIGHT;
	s_oh_tab_sys.generic.name     = "menu/common/square.tga";
	s_oh_tab_sys.generic.id       = ID_OH_TAB_SYS;
	s_oh_tab_sys.generic.callback = OpenHazard_TabCallback;
	s_oh_tab_sys.width            = MENU_BUTTON_MED_WIDTH - 10;
	s_oh_tab_sys.height           = MENU_BUTTON_MED_HEIGHT;
	s_oh_tab_sys.color            = CT_DKPURPLE1;
	s_oh_tab_sys.color2           = CT_LTPURPLE1;
	s_oh_tab_sys.textX            = 5;
	s_oh_tab_sys.textY            = 1;
	s_oh_tab_sys.textEnum         = MBT_OH_TAB_SYS;
	s_oh_tab_sys.textcolor        = ( s_oh_page == 1 ) ? CT_LTGOLD1 : CT_BLACK;
	s_oh_tab_sys.textcolor2       = ( s_oh_page == 1 ) ? CT_LTGOLD1 : CT_WHITE;

	s_oh_apply_action.generic.type     = MTYPE_ACTION;
	s_oh_apply_action.generic.flags    = QMF_HIGHLIGHT_IF_FOCUS | QMF_GRAYED;
	s_oh_apply_action.generic.x        = 501;
	s_oh_apply_action.generic.y        = 245;
	s_oh_apply_action.generic.id       = ID_OH_APPLY;
	s_oh_apply_action.generic.callback = OpenHazard_ApplyChanges;
	s_oh_apply_action.textEnum         = MBT_VIDEOAPPLYCHANGES;
	s_oh_apply_action.textcolor        = CT_BLACK;
	s_oh_apply_action.textcolor2       = CT_WHITE;
	s_oh_apply_action.textcolor3       = CT_LTGREY;
	s_oh_apply_action.color            = CT_DKPURPLE1;
	s_oh_apply_action.color2           = CT_LTPURPLE1;
	s_oh_apply_action.color3           = CT_DKGREY;
	s_oh_apply_action.textX            = 5;
	s_oh_apply_action.textY            = 80;
	s_oh_apply_action.width            = 110;
	s_oh_apply_action.height           = 100;

	SetupMenu_TopButtons( &s_oh_menu, MENU_OPENHAZARD, &s_oh_apply_action );
	Menu_AddItem( &s_oh_menu, (void *)&s_oh_tab_gfx );
	Menu_AddItem( &s_oh_menu, (void *)&s_oh_tab_sys );

	if ( s_oh_page == 0 )
	{
		y = 176;
		inc = 25;
		OpenHazard_InitSpin( &s_oh_msaa_list,     x, y, width, ID_OH_MSAA,      MBT_OH_MSAA,      de ? s_oh_msaa_de    : s_oh_msaa_en );    y += inc;
		OpenHazard_InitSpin( &s_oh_hdtex_list,    x, y, width, ID_OH_HDTEX,     MBT_OH_HDTEX,     de ? s_oh_hdtex_de   : s_oh_hdtex_en );   y += inc;
		OpenHazard_InitSpin( &s_oh_normal_list,   x, y, width, ID_OH_NORMALMAP, MBT_OH_NORMALMAP, de ? s_oh_normal_de  : s_oh_normal_en );  y += inc;
		OpenHazard_InitSpin( &s_oh_fbloom_list,   x, y, width, ID_OH_FAKEBLOOM, MBT_OH_FAKEBLOOM, de ? s_oh_fbloom_de  : s_oh_fbloom_en );  y += inc;
		OpenHazard_InitSpin( &s_oh_tonemap_list,  x, y, width, ID_OH_TONEMAP,   MBT_OH_TONEMAP,   de ? s_oh_tonemap_de : s_oh_tonemap_en ); y += inc;
		OpenHazard_InitSpin( &s_oh_vignette_list, x, y, width, ID_OH_VIGNETTE,  MBT_OH_VIGNETTE,  de ? s_oh_vig_de     : s_oh_vig_en );     y += inc;
		OpenHazard_InitSpin( &s_oh_entlight_list, x, y, width, ID_OH_ENTLIGHT,  MBT_OH_ENTLIGHT,  de ? s_oh_ent_de     : s_oh_ent_en );     y += inc;
		OpenHazard_InitSpin( &s_oh_dlight_list,   x, y, width, ID_OH_DLIGHT,    MBT_OH_DLIGHT,    de ? s_oh_dlight_de  : s_oh_dlight_en );  y += inc;
		OpenHazard_InitSpin( &s_oh_aniso_list,    x, y, width, ID_OH_ANISO,     MBT_OH_ANISO,     de ? s_oh_aniso_de   : s_oh_aniso_en );

		Menu_AddItem( &s_oh_menu, (void *)&s_oh_msaa_list );
		Menu_AddItem( &s_oh_menu, (void *)&s_oh_hdtex_list );
		Menu_AddItem( &s_oh_menu, (void *)&s_oh_normal_list );
		Menu_AddItem( &s_oh_menu, (void *)&s_oh_fbloom_list );
		Menu_AddItem( &s_oh_menu, (void *)&s_oh_tonemap_list );
		Menu_AddItem( &s_oh_menu, (void *)&s_oh_vignette_list );
		Menu_AddItem( &s_oh_menu, (void *)&s_oh_entlight_list );
		Menu_AddItem( &s_oh_menu, (void *)&s_oh_dlight_list );
		Menu_AddItem( &s_oh_menu, (void *)&s_oh_aniso_list );
	}
	else
	{
		y = 178;
		inc = 28;
		OpenHazard_InitSpin( &s_oh_present_list,  x, y, width, ID_OH_PRESENT,  MBT_OH_PRESENT,  de ? s_oh_present_de  : s_oh_present_en );  y += inc;
		OpenHazard_InitSpin( &s_oh_astc_list,     x, y, width, ID_OH_ASTC,     MBT_OH_ASTC,     de ? s_oh_astc_de     : s_oh_astc_en );     y += inc;
		OpenHazard_InitSpin( &s_oh_lodbias_list,  x, y, width, ID_OH_LODBIAS,  MBT_OH_LODBIAS,  de ? s_oh_lod_de      : s_oh_lod_en );      y += inc;
		OpenHazard_InitSpin( &s_oh_fov_list,      x, y, width, ID_OH_FOV,      MBT_OH_FOV,      de ? s_oh_fov_de      : s_oh_fov_en );      y += inc;
		OpenHazard_InitSpin( &s_oh_autotune_list, x, y, width, ID_OH_AUTOTUNE, MBT_OH_AUTOTUNE, de ? s_oh_auto_de     : s_oh_auto_en );     y += inc;
		OpenHazard_InitSpin( &s_oh_hrtf_list,     x, y, width, ID_OH_HRTF,     MBT_OH_HRTF,     de ? s_oh_hrtf_de     : s_oh_hrtf_en );     y += inc;
		OpenHazard_InitSpin( &s_oh_restored_list, x, y, width, ID_OH_RESTORED, MBT_OH_RESTORED, de ? s_oh_restored_de : s_oh_restored_en );

		Menu_AddItem( &s_oh_menu, (void *)&s_oh_present_list );
		Menu_AddItem( &s_oh_menu, (void *)&s_oh_astc_list );
		Menu_AddItem( &s_oh_menu, (void *)&s_oh_lodbias_list );
		Menu_AddItem( &s_oh_menu, (void *)&s_oh_fov_list );
		Menu_AddItem( &s_oh_menu, (void *)&s_oh_autotune_list );
		Menu_AddItem( &s_oh_menu, (void *)&s_oh_hrtf_list );
		Menu_AddItem( &s_oh_menu, (void *)&s_oh_restored_list );
	}

	Menu_AddItem( &s_oh_menu, (void *)&s_oh_apply_action );

	if ( reloadCvars )
	{
		OpenHazard_ReadCvars( &s_oh_initial );
		s_oh_current = s_oh_initial;
	}
	OpenHazard_SyncControlsFromCurrent();
	OpenHazard_UpdateApplyState();
}

void UI_OpenHazardMenu( void )
{
	s_oh_page = 0;
	OpenHazard_RebuildMenu( qtrue );
	UI_PushMenu( &s_oh_menu );
}
