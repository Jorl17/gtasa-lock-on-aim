/* AppRecipes.LockOnAim.asi: while the player is locked on to a pedestrian with a controller in GTA San Andreas
 * 1.0 US, the right stick slowly moves the aim point anywhere around the target, as with the assisted aiming of
 * GTA V. The lock-on stays: L1 and R1 still switch targets, and the target marker with the target's health shows
 * where the shots go.
 *
 * Each frame of CPlayerPed::ProcessControl, while the player is locked on to a pedestrian, the game chooses a point on
 * the target: a bone and an offset along it, kept in CPlayerData (m_nTargetBone at +0x70 and m_vecTargetBoneOffset
 * at +0x74). It is the chest, or the head when the target is close. Three places turn that bone and offset into a
 * world position with CPed::GetTransformedBonePosition: the target marker (0x60EEC3 in CPlayerPed::ProcessControl),
 * the arm that points the gun (0x61EDEF in CTaskSimpleUseGun) and the shot (0x73FE47 in CWeapon::FireInstantHit).
 *
 * We replace those three calls. Each one still gets the game's point, and we add our offset to it when the pedestrian
 * is the one the player aims at. The right stick moves that offset sideways and up and down, slowly near the target
 * and faster the further and the longer the stick is pushed. Because the offset is relative to the target, the aim
 * moves along with a target that moves. The offset starts at zero for every new target. */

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
#define PLAYER_PED 0xB7CD98                   /* CWorld::Players[0].m_pPed */
#define PAD0_RIGHT_STICK_X 0xB7345C           /* CPad::Pads[0].NewState.RightStickX, -128 (left) to 127 (right) */
#define PAD0_RIGHT_STICK_Y 0xB7345E           /* CPad::Pads[0].NewState.RightStickY, -128 (up) to 127 (down) */
#define TIME_STEP 0xB7CB5C                    /* CTimer::ms_fTimeStep, 1.0 = 1/50 s */
#define GAME_TIME_MS 0xB7CB84                      /* CTimer::m_snTimeInMilliseconds */
#define LOST_LOCK_MS 300                      /* a longer gap between marker frames means the lock ended */

typedef void(__thiscall *GetTransformedBonePosition)(void *ped, float *offset_in_position_out, int bone, int update);
static const GetTransformedBonePosition g_original = (GetTransformedBonePosition)GET_TRANSFORMED_BONE_POSITION;

static struct {
    float max_speed;      /* metres per second with the stick fully pushed for a while */
    float exponent;       /* response curve: speed grows with the stick deflection to this power */
    float ramp_seconds;   /* time of continuous pushing until the full speed */
    float start_share;    /* share of the speed at the start of a push */
    float max_offset;     /* metres from the game's point */
    int deadzone;         /* stick values from -deadzone to deadzone do nothing */
    int invert;           /* 1: pushing the stick down raises the aim, as with inverted looking */
} g_settings;

static struct {
    void *target;     /* the pedestrian the player is locked on to */
    uint32_t last_ms; /* the last marker frame for that target */
    float held;       /* seconds the stick has been pushed without a pause */
    float side;       /* metres to the right of the game's point, seen from the player */
    float up;         /* metres above the game's point */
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

/* Move the offset with the right stick, once per frame while locked on to `target`. */
static void update_offset(void *target) {
    uint32_t now = *(uint32_t *)GAME_TIME_MS;
    if (target != g_aim.target || now - g_aim.last_ms > LOST_LOCK_MS) {
        g_aim.target = target;
        g_aim.side = g_aim.up = g_aim.held = 0.0f;
    }
    g_aim.last_ms = now;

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
    float step = g_settings.max_speed * ramp * seconds;
    g_aim.side += curve(x) * step;
    g_aim.up += curve(g_settings.invert ? y : -y) * step;
    float length = sqrtf(g_aim.side * g_aim.side + g_aim.up * g_aim.up);
    if (length > g_settings.max_offset) {
        g_aim.side *= g_settings.max_offset / length;
        g_aim.up *= g_settings.max_offset / length;
    }
}

/* Add the offset to `position`, a point on `target`, seen from the player. */
static void add_offset(void *target, float *position) {
    uint8_t *player = *(uint8_t **)PLAYER_PED;
    if (!player || target != g_aim.target || *(uint32_t *)GAME_TIME_MS - g_aim.last_ms > LOST_LOCK_MS) return;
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
    g_original(target, position, bone, update);
    add_offset(target, position);
}

static void __fastcall aim_point_hook(void *target, void *unused, float *position, int bone, int update) {
    (void)unused;
    g_original(target, position, bone, update);
    add_offset(target, position);
}

/* Point the call at `site_address`, checked to be a call of GetTransformedBonePosition, at `hook`. */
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
    g_settings.max_speed = ini_float(ini, "MaxSpeed", "1.5", 0.05f);
    g_settings.exponent = ini_float(ini, "ResponseExponent", "2.0", 1.0f);
    g_settings.ramp_seconds = ini_float(ini, "RampSeconds", "0.4", 0.01f);
    g_settings.start_share = fminf(1.0f, ini_float(ini, "StartShare", "0.35", 0.0f));
    g_settings.max_offset = ini_float(ini, "MaxOffset", "2.5", 0.1f);
    g_settings.deadzone = GetPrivateProfileIntA("LockOnAim", "Deadzone", 30, ini);
    g_settings.invert = GetPrivateProfileIntA("LockOnAim", "InvertUpDown", 0, ini);

    /* Check all three before changing any, so we never move the marker without the shots. */
    const uintptr_t sites[] = {MARKER_CALL, GUN_ARM_CALL, SHOT_CALL};
    for (int i = 0; i < 3; i++) {
        const unsigned char *site = (const unsigned char *)sites[i];
        if (site[0] != 0xE8 || (uintptr_t)(site + 5) + *(const int32_t *)(site + 1) != GET_TRANSFORMED_BONE_POSITION) {
            log_line("The call at 0x%X is not the GTA SA 1.0 US code we know, or another mod changed it: off.",
                     (unsigned)sites[i]);
            return;
        }
    }
    if (redirect_call(SHOT_CALL, (void *)aim_point_hook) && redirect_call(GUN_ARM_CALL, (void *)aim_point_hook) &&
        redirect_call(MARKER_CALL, (void *)marker_hook)) {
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
