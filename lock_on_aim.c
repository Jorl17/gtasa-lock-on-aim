/* AppRecipes.LockOnAim.asi: while the player is locked on to a pedestrian with a controller in GTA San Andreas
 * 1.0 US, the right stick slowly moves the aim anywhere around the target, as with the assisted aiming of GTA V.
 * The lock-on stays: L1 and R1 still switch targets, and the target marker with the target's health stays. The
 * free-aim crosshair is drawn at the point the shots go to, and the shots count as free-aim shots.
 *
 * Each frame of CPlayerPed::ProcessControl, while the player is locked on to a pedestrian, the game chooses a point on
 * the target: a bone and an offset along it, kept in CPlayerData (m_nTargetBone at +0x70 and m_vecTargetBoneOffset
 * at +0x74). It is the chest, or the head when the target is close. Three places turn that bone and offset into a
 * world position with CPed::GetTransformedBonePosition: the target marker (0x60EEC3 in CPlayerPed::ProcessControl),
 * the arm that points the gun (0x61EDEF in CTaskSimpleUseGun) and the shot (0x73FE47 in CWeapon::FireInstantHit).
 *
 * We replace those three calls. At the marker we add an offset to the game's point, and the right stick moves that
 * offset sideways and up and down: slowly while the aim is over the target's body, faster the further and the longer
 * the stick is pushed. The gun arm and the shot use the same point. Because the offset is relative to the target,
 * the aim moves along with a target that moves. The offset starts at zero for every new target.
 *
 * A bullet hits whatever body part is at that point. The game kills a pedestrian at once with a headshot from the
 * player only when the player was free-aiming or the lock-on chose the head (CPedDamageResponseCalculator::
 * ComputeWillForceDeath), so for damage the player does while locked on we set the free-aiming flag while that
 * function runs.
 * We leave the flag alone everywhere else, because the game's targeting and controls read it.
 *
 * After the game draws its crosshairs (CHud::DrawCrossHairs, called at 0x58FBBF), we draw the free-aim crosshair of
 * the game, the four corners of the SITE_M16 sprite with a dot in the middle, at the aim point. */

#include <windows.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define GET_TRANSFORMED_BONE_POSITION 0x5E01C0 /* CPed::GetTransformedBonePosition(CVector *, int bone, bool), thiscall */
#define MARKER_CALL 0x60EEC3                  /* in CPlayerPed::ProcessControl, once per frame while locked on */
#define GUN_ARM_CALL 0x61EDEF                 /* in CTaskSimpleUseGun, the point the player's arm aims at */
#define SHOT_CALL 0x73FE47                    /* in CWeapon::FireInstantHit, the point a player's shot goes to */
#define COMPUTE_WILL_FORCE_DEATH 0x4AD610     /* CPedDamageResponseCalculator::ComputeWillForceDeath(ped, response) */
#define FORCE_DEATH_CALL 0x4B324B             /* its call in CPedDamageResponseCalculator::ComputeWillKillPed */
#define DRAW_CROSSHAIRS 0x58E020              /* CHud::DrawCrossHairs() */
#define CROSSHAIRS_CALL 0x58FBBF              /* its call in CHud::Draw */
#define CALC_SCREEN_COORS 0x70CE30            /* CSprite::CalcScreenCoors(const RwV3d &, RwV3d *, float *, float *, bool, bool) */
#define SPRITE2D_DRAW 0x728350                /* CSprite2d::Draw(const CRect &, const CRGBA &), thiscall */
#define DRAW_RECT 0x727B60                    /* CSprite2d::DrawRect(const CRect &, const CRGBA &) */
#define WEAPON_RADIUS_ON_SCREEN 0x609CD0      /* CPlayerPed::GetWeaponRadiusOnScreen(), thiscall */
#define HUD_SPRITE_SITE_M16 (0xBAB1FC + 1 * 4) /* CHud::Sprites[SPRITE_SITE_M16] */
#define SCREEN_HEIGHT_PIXELS 0xC17048         /* RsGlobal.maximumHeight */
#define PLAYER_PED 0xB7CD98                   /* CWorld::Players[0].m_pPed */
#define PAD0_RIGHT_STICK_X 0xB7345C           /* CPad::Pads[0].NewState.RightStickX, -128 (left) to 127 (right) */
#define PAD0_RIGHT_STICK_Y 0xB7345E           /* CPad::Pads[0].NewState.RightStickY, -128 (up) to 127 (down) */
#define TIME_STEP 0xB7CB5C                    /* CTimer::ms_fTimeStep, 1.0 = 1/50 s */
#define GAME_TIME_MS 0xB7CB84                 /* CTimer::m_snTimeInMilliseconds */
#define PED_PLAYER_DATA 0x480                 /* CPed::m_pPlayerData */
#define PED_WEAPONS 0x5A0                     /* CPed::m_aWeapons, CWeapon of 0x1C bytes, m_Type first */
#define PED_ACTIVE_WEAPON_SLOT 0x718          /* CPed::m_nActiveWeaponSlot */
#define PLAYER_FLAGS 0x34                     /* CPlayerData flags */
#define FREE_AIMING_BIT 0x08                  /* CPlayerData::m_bFreeAiming */
#define LOST_LOCK_MS 300                      /* a longer gap between marker frames means the lock ended */
#define CROSSHAIR_LOST_MS 100                 /* we draw the crosshair only right after a marker frame */

typedef void(__thiscall *GetTransformedBonePosition)(void *ped, float *offset_in_position_out, int bone, int update);
typedef int(__thiscall *ComputeWillForceDeath)(void *calculator, void *ped, void *response);
typedef void(__cdecl *DrawCrossHairs)(void);
typedef int(__cdecl *CalcScreenCoors)(const float *world, float *screen, float *w, float *h, int far, int near);
typedef void(__thiscall *Sprite2dDraw)(void *sprite, const float *rect, const uint8_t *rgba);
typedef void(__cdecl *DrawRect)(const float *rect, const uint8_t *rgba);
typedef float(__thiscall *WeaponRadiusOnScreen)(void *player);

static const GetTransformedBonePosition g_bone_position = (GetTransformedBonePosition)GET_TRANSFORMED_BONE_POSITION;
static const ComputeWillForceDeath g_will_force_death = (ComputeWillForceDeath)COMPUTE_WILL_FORCE_DEATH;
static const DrawCrossHairs g_draw_crosshairs = (DrawCrossHairs)DRAW_CROSSHAIRS;
static const CalcScreenCoors g_screen_coors = (CalcScreenCoors)CALC_SCREEN_COORS;
static const Sprite2dDraw g_sprite_draw = (Sprite2dDraw)SPRITE2D_DRAW;
static const DrawRect g_draw_rect = (DrawRect)DRAW_RECT;
static const WeaponRadiusOnScreen g_weapon_radius = (WeaponRadiusOnScreen)WEAPON_RADIUS_ON_SCREEN;

static struct {
    float max_speed;      /* metres per second with the stick fully pushed for a while */
    float exponent;       /* response curve: speed grows with the stick deflection to this power */
    float ramp_seconds;   /* time of continuous pushing until the full speed */
    float start_share;    /* share of the speed at the start of a push */
    float on_body_share;  /* share of the speed while the aim is over the target's body */
    float max_offset;     /* metres from the game's point */
    int deadzone;         /* stick values from -deadzone to deadzone do nothing */
    int invert;           /* 1: pushing the stick down raises the aim, as with inverted looking */
    int crosshair;        /* 1: draw the free-aim crosshair at the aim point */
} g_settings;

static struct {
    void *target;     /* the pedestrian the player is locked on to */
    uint32_t last_ms; /* the last marker frame for that target */
    float held;       /* seconds the stick has been pushed without a pause */
    float side;       /* metres to the right of the game's point, seen from the player */
    float up;         /* metres above the game's point */
    float point[3];   /* the aim point of the last marker frame */
} g_aim;

static char g_log[MAX_PATH];

static void log_line(const char *format, ...) {
    FILE *f = fopen(g_log, "a");
    if (!f) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    va_list args;
    va_start(args, format);
    vfprintf(f, format, args);
    va_end(args);
    fputc('\n', f);
    fclose(f);
}

static uint32_t now_ms(void) { return *(uint32_t *)GAME_TIME_MS; }

static int locked_on(uint32_t within_ms) { return g_aim.target && now_ms() - g_aim.last_ms <= within_ms; }

static const float *entity_position(const uint8_t *entity) {
    const uint8_t *matrix = *(const uint8_t **)(entity + 0x14); /* CPlaceable::m_matrix, or the simple transform */
    return (const float *)(matrix ? matrix + 0x30 : entity + 0x4);
}

/* Stick deflection beyond the deadzone, from -1 to 1. */
static float stick_axis(int value) {
    if (value > g_settings.deadzone) return (value - g_settings.deadzone) / (128.0f - g_settings.deadzone);
    if (value < -g_settings.deadzone) return (value + g_settings.deadzone) / (128.0f - g_settings.deadzone);
    return 0.0f;
}

static float curve(float axis) {
    float magnitude = powf(fabsf(axis), g_settings.exponent);
    return axis < 0.0f ? -magnitude : magnitude;
}

/* Whether `point` is over the body of the pedestrian `target`: near its vertical axis, between its feet and the top
 * of its head. The position of a pedestrian is about one metre above its feet. */
static int over_body(const uint8_t *target, const float *point) {
    const float *at = entity_position(target);
    float dx = point[0] - at[0], dy = point[1] - at[1], dz = point[2] - at[2];
    return dx * dx + dy * dy < 0.45f * 0.45f && dz > -1.1f && dz < 0.95f;
}

/* Move the offset with the right stick, once per frame while locked on to `target`. */
static void update_offset(void *target) {
    if (target != g_aim.target || now_ms() - g_aim.last_ms > LOST_LOCK_MS) {
        g_aim.target = target;
        g_aim.side = g_aim.up = g_aim.held = 0.0f;
    }
    g_aim.last_ms = now_ms();

    float x = stick_axis(*(int16_t *)PAD0_RIGHT_STICK_X);
    float y = stick_axis(*(int16_t *)PAD0_RIGHT_STICK_Y);
    float seconds = *(float *)TIME_STEP / 50.0f;
    if (x == 0.0f && y == 0.0f) {
        g_aim.held = 0.0f;
        return;
    }
    g_aim.held += seconds;
    float ramp = g_settings.start_share +
                 (1.0f - g_settings.start_share) * fminf(1.0f, g_aim.held / g_settings.ramp_seconds);
    float share = over_body(target, g_aim.point) ? g_settings.on_body_share : 1.0f;
    float step = g_settings.max_speed * ramp * share * seconds;
    g_aim.side += curve(x) * step;
    g_aim.up += curve(g_settings.invert ? y : -y) * step;
    float length = sqrtf(g_aim.side * g_aim.side + g_aim.up * g_aim.up);
    if (length > g_settings.max_offset) {
        g_aim.side *= g_settings.max_offset / length;
        g_aim.up *= g_settings.max_offset / length;
    }
}

/* Add the offset to `position`, the game's point on the target, seen from the player. */
static void add_offset(float *position) {
    uint8_t *player = *(uint8_t **)PLAYER_PED;
    if (!player) return;
    const float *from = entity_position(player);
    float dx = position[0] - from[0], dy = position[1] - from[1];
    float length = sqrtf(dx * dx + dy * dy);
    if (length < 0.01f) return;
    position[0] += dy / length * g_aim.side; /* to the right of the direction from the player to the target */
    position[1] += -dx / length * g_aim.side;
    position[2] += g_aim.up;
}

static void __fastcall marker_hook(void *target, void *unused, float *position, int bone, int update) {
    (void)unused;
    update_offset(target);
    g_bone_position(target, position, bone, update);
    add_offset(position);
    memcpy(g_aim.point, position, sizeof g_aim.point);
}

static void __fastcall aim_point_hook(void *target, void *unused, float *position, int bone, int update) {
    (void)unused;
    g_bone_position(target, position, bone, update);
    if (target == g_aim.target && locked_on(LOST_LOCK_MS)) memcpy(position, g_aim.point, sizeof g_aim.point);
}

static int __fastcall force_death_hook(void *calculator, void *unused, void *ped, void *response) {
    (void)unused;
    uint8_t *player = *(uint8_t **)PLAYER_PED;
    uint8_t *player_data = player ? *(uint8_t **)(player + PED_PLAYER_DATA) : NULL;
    void *damager = *(void **)calculator; /* CPedDamageResponseCalculator::m_pDamager */
    if (!player_data || damager != player || !locked_on(LOST_LOCK_MS))
        return g_will_force_death(calculator, ped, response);
    uint8_t flags = player_data[PLAYER_FLAGS];
    player_data[PLAYER_FLAGS] = flags | FREE_AIMING_BIT;
    int result = g_will_force_death(calculator, ped, response);
    player_data[PLAYER_FLAGS] = (player_data[PLAYER_FLAGS] & ~FREE_AIMING_BIT) | (flags & FREE_AIMING_BIT);
    return result;
}

/* The weapons for which the game draws its free-aim crosshair: pistol to country rifle, flamethrower, minigun. */
static int has_free_aim_crosshair(const uint8_t *player) {
    int slot = *(const int8_t *)(player + PED_ACTIVE_WEAPON_SLOT);
    int type = *(const int32_t *)(player + PED_WEAPONS + slot * 0x1C);
    return (type >= 22 && type <= 33) || type == 37 || type == 38;
}

/* Draw the game's free-aim crosshair around `x`, `y` on the screen, as CHud::DrawCrossHairs does: four corners of the
 * SITE_M16 sprite, mirrored by giving a corner a left edge right of its right edge. We scale it by the screen height
 * on both axes, so it keeps its shape on a wide screen. */
static void draw_crosshair(uint8_t *player, float x, float y) {
    float scale = *(int32_t *)SCREEN_HEIGHT_PIXELS / 448.0f;
    float size = 64.0f * g_weapon_radius(player) / 2.0f * scale;
    const uint8_t white[4] = {255, 255, 255, 255};
    void *sprite = (void *)HUD_SPRITE_SITE_M16;
    /* CRect: left, top, right, bottom, with "bottom" the smaller y as the game fills it. */
    const float corners[4][4] = {
        {x - size, y, x, y - size},
        {x + size, y, x, y - size},
        {x - size, y, x, y + size},
        {x + size, y, x, y + size},
    };
    for (int i = 0; i < 4; i++) g_sprite_draw(sprite, corners[i], white);
    float dot = fmaxf(1.0f, scale * 0.5f);
    const float centre[4] = {x - dot, y + dot, x + dot, y - dot};
    g_draw_rect(centre, white);
}

static void __cdecl crosshairs_hook(void) {
    g_draw_crosshairs();
    uint8_t *player = *(uint8_t **)PLAYER_PED;
    if (!g_settings.crosshair || !player || !locked_on(CROSSHAIR_LOST_MS) || !has_free_aim_crosshair(player)) return;
    float screen[3], w, h;
    if (!g_screen_coors(g_aim.point, screen, &w, &h, 1, 1)) return;
    draw_crosshair(player, screen[0], screen[1]);
}

/* Whether the call at `site_address` goes to `function`. */
static int calls(uintptr_t site_address, uintptr_t function) {
    const unsigned char *site = (const unsigned char *)site_address;
    return site[0] == 0xE8 && (uintptr_t)(site + 5) + *(const int32_t *)(site + 1) == function;
}

static int redirect_call(uintptr_t site_address, void *hook) {
    unsigned char *site = (unsigned char *)site_address;
    int32_t rel = (int32_t)((uintptr_t)hook - (uintptr_t)(site + 5));
    DWORD old;
    if (!VirtualProtect(site + 1, 4, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memcpy(site + 1, &rel, 4);
    VirtualProtect(site + 1, 4, old, &old);
    FlushInstructionCache(GetCurrentProcess(), site, 5);
    return 1;
}

static float ini_float(const char *ini, const char *key, const char *fallback, float minimum) {
    char value[32];
    GetPrivateProfileStringA("LockOnAim", key, fallback, value, sizeof value, ini);
    float v = (float)atof(value);
    return v < minimum ? minimum : v;
}

static void install(HINSTANCE self) {
    char path[MAX_PATH], ini[MAX_PATH];
    DWORD n = GetModuleFileNameA(self, path, MAX_PATH);
    while (n > 0 && path[n - 1] != '\\') n--;
    path[n] = 0;
    snprintf(g_log, sizeof g_log, "%sAppRecipes.LockOnAim.log", path);
    snprintf(ini, sizeof ini, "%sAppRecipes.LockOnAim.ini", path);
    if (!GetPrivateProfileIntA("LockOnAim", "Enabled", 1, ini)) return;
    g_settings.max_speed = ini_float(ini, "MaxSpeed", "1.0", 0.05f);
    g_settings.exponent = ini_float(ini, "ResponseExponent", "2.0", 1.0f);
    g_settings.ramp_seconds = ini_float(ini, "RampSeconds", "0.8", 0.01f);
    g_settings.start_share = fminf(1.0f, ini_float(ini, "StartShare", "0.3", 0.0f));
    g_settings.on_body_share = fminf(1.0f, ini_float(ini, "OnBodyShare", "0.4", 0.05f));
    g_settings.max_offset = ini_float(ini, "MaxOffset", "1.5", 0.1f);
    g_settings.deadzone = GetPrivateProfileIntA("LockOnAim", "Deadzone", 30, ini);
    g_settings.invert = GetPrivateProfileIntA("LockOnAim", "InvertUpDown", 0, ini);
    g_settings.crosshair = GetPrivateProfileIntA("LockOnAim", "Crosshair", 1, ini);

    /* Check every call before changing any, so we never move the marker without the shots. */
    const struct {
        uintptr_t site, function;
    } calls_we_change[] = {
        {MARKER_CALL, GET_TRANSFORMED_BONE_POSITION}, {GUN_ARM_CALL, GET_TRANSFORMED_BONE_POSITION},
        {SHOT_CALL, GET_TRANSFORMED_BONE_POSITION},   {FORCE_DEATH_CALL, COMPUTE_WILL_FORCE_DEATH},
        {CROSSHAIRS_CALL, DRAW_CROSSHAIRS},
    };
    for (size_t i = 0; i < sizeof calls_we_change / sizeof calls_we_change[0]; i++) {
        if (!calls(calls_we_change[i].site, calls_we_change[i].function)) {
            log_line("The call at 0x%X is not the GTA SA 1.0 US code we know, or another mod changed it: off.",
                     (unsigned)calls_we_change[i].site);
            return;
        }
    }
    if (redirect_call(SHOT_CALL, (void *)aim_point_hook) && redirect_call(GUN_ARM_CALL, (void *)aim_point_hook) &&
        redirect_call(FORCE_DEATH_CALL, (void *)force_death_hook) &&
        redirect_call(CROSSHAIRS_CALL, (void *)crosshairs_hook) && redirect_call(MARKER_CALL, (void *)marker_hook)) {
        log_line("On: the right stick moves the lock-on aim (up to %.2f m/s, %.2f m at most, deadzone %d, %s).",
                 g_settings.max_speed, g_settings.max_offset, g_settings.deadzone,
                 g_settings.invert ? "up and down inverted" : "up and down not inverted");
    }
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(self);
        install(self);
    }
    return TRUE;
}
