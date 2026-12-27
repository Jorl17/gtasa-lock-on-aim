/* AppRecipes.LockOnAim.asi 1.1.2: while the player is locked on to a pedestrian with a controller in GTA San Andreas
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
 * The game drops the lock and starts free aim as soon as the right stick is pushed past 100 of 128 in any direction
 * (two comparisons with the constant 100.0 at 0x686965 and 0x686987 in CTaskSimplePlayerOnFoot::ProcessPlayerWeapon).
 * We point those comparisons at a value of our own. Normally it is so high that the stick never drops the lock. When
 * the aim has reached the edge of its range and the player keeps pushing outward, we lower it for one frame, and the
 * game drops the lock in its own way.
 *
 * The lock-on camera looks at the target's spine (CPed::GetBonePosition, called at 0x521EDC in
 * CCam::Process_AimWeapon), and when the lock drops, the free-aim camera starts from the direction the lock-on camera
 * had. We move the camera's point with the aim and shift it smoothly from the spine to the aim point as the aim moves
 * out, so the camera follows the aim without a jump when the stick is first touched, and free aim starts from the
 * view the player has.
 *
 * The free-aim camera turns with the square of the right stick (CPad::AimWeaponLeftRight and AimWeaponUpDown, called
 * at 0x5222DB and 0x5222FD in CCam::Process_AimWeapon), much faster than the aim moves while locked on. For a short
 * time after the lock drops, we scale the stick values those calls return so that free aim starts near the speed the
 * aim had and speeds up to its own.
 *
 * After the game draws its crosshairs (CHud::DrawCrossHairs, called at 0x58FBBF), we draw the free-aim crosshair of
 * the game, the four corners of the SITE_M16 sprite with a dot in the middle, at the aim point.
 *
 * In free aim, L1 locks on to the nearest target to the left of the aim and R1 to the nearest one to the right, or to
 * the nearest one on the other side when there is none. The game has code for this in ProcessPlayerWeapon: it calls
 * CPlayerPed::FindNextWeaponLockOnTarget without a current target (0x686CB9), and the search then starts from the
 * direction of the camera. It skips that code when the player aims with the mouse. GInput points that check, and the
 * one that drops the lock (0x6869AF), at a flag of its own, which is also set while L2 is not fully pressed. We point
 * the first check back at the game's mouse flag. We point the second at a flag of ours, which is a copy of GInput's
 * except after the player locked on with L1 or R1 from free aim: that lock stays until the player releases L2, the
 * target is lost, or the right stick drops the lock. We update our flag where the game reads the aim button
 * (0x686899), before both checks. */

#include <windows.h>
#include "plugin_log.h"
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define GET_TRANSFORMED_BONE_POSITION 0x5E01C0 /* CPed::GetTransformedBonePosition(CVector *, int bone, bool), thiscall */
#define GET_BONE_POSITION 0x5E4280             /* CPed::GetBonePosition(CVector *, int bone, bool), thiscall */
#define CAMERA_TARGET_CALL 0x521EDC            /* in CCam::Process_AimWeapon, the point the lock-on camera looks at */
#define MARKER_CALL 0x60EEC3                  /* in CPlayerPed::ProcessControl, once per frame while locked on */
#define GUN_ARM_CALL 0x61EDEF                 /* in CTaskSimpleUseGun, the point the player's arm aims at */
#define SHOT_CALL 0x73FE47                    /* in CWeapon::FireInstantHit, the point a player's shot goes to */
#define COMPUTE_WILL_FORCE_DEATH 0x4AD610     /* CPedDamageResponseCalculator::ComputeWillForceDeath(ped, response) */
#define FORCE_DEATH_CALL 0x4B324B             /* its call in CPedDamageResponseCalculator::ComputeWillKillPed */
#define DRAW_CROSSHAIRS 0x58E020              /* CHud::DrawCrossHairs() */
#define AIM_LEFT_RIGHT 0x541040               /* CPad::AimWeaponLeftRight(CPed *), thiscall, returns int16 */
#define AIM_UP_DOWN 0x5410C0                  /* CPad::AimWeaponUpDown(CPed *), thiscall, returns int16 */
#define AIM_LEFT_RIGHT_CALL 0x5222DB          /* their calls for the free-aim camera in CCam::Process_AimWeapon */
#define AIM_UP_DOWN_CALL 0x5222FD
#define CROSSHAIRS_CALL 0x58FBBF              /* its call in CHud::Draw */
#define CALC_SCREEN_COORS 0x70CE30            /* CSprite::CalcScreenCoors(const RwV3d &, RwV3d *, float *, float *, bool, bool) */
#define SPRITE2D_DRAW 0x728350                /* CSprite2d::Draw(const CRect &, const CRGBA &), thiscall */
#define DRAW_RECT 0x727B60                    /* CSprite2d::DrawRect(const CRect &, const CRGBA &) */
#define WEAPON_RADIUS_ON_SCREEN 0x609CD0      /* CPlayerPed::GetWeaponRadiusOnScreen(), thiscall */
#define HUD_SPRITE_SITE_M16 (0xBAB1FC + 1 * 4) /* CHud::Sprites[SPRITE_SITE_M16] */
#define SCREEN_HEIGHT_PIXELS 0xC17048         /* RsGlobal.maximumHeight */
#define PLAYER_PED 0xB7CD98                   /* CWorld::Players[0].m_pPed */
#define PAD0_RIGHT_STICK_X 0xB7345C           /* CPad::Pads[0].NewState.RightStickX, -128 (left) to 127 (right) */
#define PAD0 0xB73458                         /* CPad::Pads[0] */
#define TIME_STEP 0xB7CB5C                    /* CTimer::ms_fTimeStep, 1.0 = 1/50 s */
#define GAME_TIME_MS 0xB7CB84                 /* CTimer::m_snTimeInMilliseconds */
#define PED_PLAYER_DATA 0x480                 /* CPed::m_pPlayerData */
#define PED_WEAPONS 0x5A0                     /* CPed::m_aWeapons, CWeapon of 0x1C bytes, m_Type first */
#define PED_ACTIVE_WEAPON_SLOT 0x718          /* CPed::m_nActiveWeaponSlot */
#define PLAYER_FLAGS 0x34                     /* CPlayerData flags */
#define FREE_AIMING_BIT 0x08                  /* CPlayerData::m_bFreeAiming */
#define STICK_BREAK_COMPARE_1 0x686965         /* fcomps [0x858628]: |AimWeaponLeftRight| against 100.0 */
#define STICK_BREAK_COMPARE_2 0x686987         /* fcomps [0x858628]: |AimWeaponUpDown| against 100.0 */
#define GET_TARGET 0x540670                    /* CPad::GetTarget(), thiscall: the player holds the aim button */
#define GET_TARGET_CALL 0x686899               /* its call before the targeting code in ProcessPlayerWeapon */
#define SHIFT_TARGET_LEFT 0x540850             /* CPad::ShiftTargetLeftJustDown(), thiscall */
#define SHIFT_TARGET_RIGHT 0x540880            /* CPad::ShiftTargetRightJustDown(), thiscall */
#define FIND_NEXT_TARGET 0x60E530              /* CPlayerPed::FindNextWeaponLockOnTarget(CEntity *, bool left), thiscall */
#define FIND_FROM_FREE_AIM_CALL 0x686CB9       /* its call for free aim, without a current target */
#define MOUSE_AIM 0xB6EC2E                     /* CCamera::m_bUseMouse3rdPerson */
#define PICK_CHECK 0x686C64                    /* mov al, [MOUSE_AIM]: L1 and R1 do nothing in free aim when it is set */
#define DROP_CHECK 0x6869AF                    /* cmp byte [MOUSE_AIM], 1: the lock drops when it is 1 */
#define PED_TARGET 0x71C                       /* CPed::m_pTargetedObject */
#define MAX_PRESS_LINES 200                    /* the most L1 and R1 presses we log in one session */
#define CAMERA_SHIFT_EXTENT 0.8f              /* the lock-on camera reaches the aim point at this extent */
#define NEVER_BREAK 1.0e9f
#define BREAK_NOW -1.0f
#define LOST_LOCK_MS 300                      /* a longer gap between marker frames means the lock ended */
#define CROSSHAIR_LOST_MS 100                 /* we draw the crosshair only right after a marker frame */

typedef void(__thiscall *GetTransformedBonePosition)(void *ped, float *offset_in_position_out, int bone, int update);
typedef void(__thiscall *GetBonePosition)(void *ped, float *position_out, int bone, int update);
typedef _Bool(__thiscall *ComputeWillForceDeath)(void *calculator, void *ped, void *response);
typedef void(__cdecl *DrawCrossHairs)(void);
typedef int16_t(__thiscall *AimWeaponAxis)(void *pad, void *ped);
typedef _Bool(__cdecl *CalcScreenCoors)(const float *world, float *screen, float *w, float *h, _Bool far, _Bool near);
typedef void(__thiscall *Sprite2dDraw)(void *sprite, const float *rect, const uint8_t *rgba);
typedef void(__cdecl *DrawRect)(const float *rect, const uint8_t *rgba);
typedef float(__thiscall *WeaponRadiusOnScreen)(void *player);
typedef _Bool(__thiscall *PadButton)(void *pad);
typedef _Bool(__thiscall *FindNextTarget)(void *player, void *target, int left);

static const GetTransformedBonePosition g_bone_position = (GetTransformedBonePosition)GET_TRANSFORMED_BONE_POSITION;
static const GetBonePosition g_camera_target = (GetBonePosition)GET_BONE_POSITION;
static const ComputeWillForceDeath g_will_force_death = (ComputeWillForceDeath)COMPUTE_WILL_FORCE_DEATH;
/* The functions the calls we take over went to: the game's, or another mod's that took the call before us. */
static void *g_draw_crosshairs = (void *)DRAW_CROSSHAIRS;
static void *g_aim_left_right = (void *)AIM_LEFT_RIGHT;
static void *g_aim_up_down = (void *)AIM_UP_DOWN;
static void *g_get_target = (void *)GET_TARGET;
static void *g_find_from_free_aim = (void *)FIND_NEXT_TARGET;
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
    float edge_side;      /* the range around the game's point, in metres: to each side, */
    float edge_up;        /* upwards, */
    float edge_down;      /* and downwards; the range is an ellipse with these half-axes */
    float break_seconds;  /* pushing outward at the edge for this long drops the lock */
    int deadzone;         /* stick values from -deadzone to deadzone do nothing */
    int crosshair;        /* 1: draw the free-aim crosshair at the aim point */
    float free_start;     /* share of free-aim speed right after the lock drops */
    float free_ramp;      /* seconds until free aim reaches its own speed */
    int free_aim_pick;    /* 1: L1 and R1 lock on from free aim */
} g_settings;

static struct {
    void *target;     /* the pedestrian the player is locked on to */
    uint32_t last_ms; /* the last marker frame for that target */
    float held;       /* seconds the stick has been pushed without a pause */
    float side;       /* metres to the right of the game's point, seen from the player */
    float up;         /* metres above the game's point */
    float at_edge;    /* seconds of pushing outward at the edge of the range */
    float point[3];   /* the aim point of the last marker frame */
    float base[3];    /* the game's point on the target in that frame, without our offset */
} g_aim;

/* What we know about L1 and R1 while the player aims. */
static struct {
    int held;                         /* the player locked on with L1 or R1 from free aim, and the lock has not ended */
    int pressed;                      /* L1 or R1 was pressed in the last frame: 1 for L1, 2 for R1 */
    void *target_before;              /* the target when it was pressed */
    int lines;                        /* the presses we have logged */
    const volatile uint8_t *mouse_or_half_press; /* the flag DROP_CHECK read before we took it over */
} g_pick = {.mouse_or_half_press = (const volatile uint8_t *)MOUSE_AIM};
static volatile uint8_t g_drop_lock; /* the flag DROP_CHECK reads */

/* The threshold the game compares the right stick with before it drops the lock. */
static float g_break_threshold = NEVER_BREAK;
static uint32_t g_break_ms;
static int g_free_aim_ramp; /* 1 from dropping the lock until free aim reaches its own speed */
static int g_crosshair_drawn;
static char g_log[MAX_PATH], g_ini[MAX_PATH];

static void log_line(const char *format, ...) {
    va_list args;
    va_start(args, format);
    plugin_log_v(g_log, format, args);
    va_end(args);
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

/* How far the aim is towards the edge of its range: 0 at the game's point, 1 on the edge. */
static float extent(void) {
    float half_up = g_aim.up > 0.0f ? g_settings.edge_up : g_settings.edge_down;
    float u = g_aim.side / g_settings.edge_side, v = g_aim.up / half_up;
    return sqrtf(u * u + v * v);
}

/* Move the offset with the right stick, once per frame while locked on to `target`. */
static void update_offset(void *target) {
    if (target != g_aim.target || now_ms() - g_aim.last_ms > LOST_LOCK_MS) {
        g_aim.target = target;
        g_aim.side = g_aim.up = g_aim.held = g_aim.at_edge = 0.0f;
    }
    g_aim.last_ms = now_ms();

    float x = stick_axis(*(int16_t *)PAD0_RIGHT_STICK_X);
    /* Up and down as the free-aim camera reads them, which turns up for positive values (CCam::Process_AimWeapon adds
     * them to its vertical angle). GInput's InvertLook and the DualSense add-on's "Aim not inverted" are in them, so the
     * lock-on aim moves the same way as free aim. */
    float push_up = stick_axis(((AimWeaponAxis)AIM_UP_DOWN)((void *)PAD0, *(void **)PLAYER_PED));
    float seconds = *(float *)TIME_STEP / 50.0f;
    if (x == 0.0f && push_up == 0.0f) {
        g_aim.held = g_aim.at_edge = 0.0f;
        return;
    }
    g_aim.held += seconds;
    float ramp = g_settings.start_share +
                 (1.0f - g_settings.start_share) * fminf(1.0f, g_aim.held / g_settings.ramp_seconds);
    float share = over_body(target, g_aim.point) ? g_settings.on_body_share : 1.0f;
    float step = g_settings.max_speed * ramp * share * seconds;
    g_aim.side += curve(x) * step;
    g_aim.up += curve(push_up) * step;
    float out = extent();
    if (out < 1.0f) {
        g_aim.at_edge = 0.0f;
        return;
    }
    g_aim.side /= out;
    g_aim.up /= out;
    float half_side = g_settings.edge_side, half_up = g_aim.up > 0.0f ? g_settings.edge_up : g_settings.edge_down;
    /* At the edge: count the time the stick pushes outward, along the normal of the ellipse, and drop the lock after
     * break_seconds. */
    float normal_side = g_aim.side / (half_side * half_side), normal_up = g_aim.up / (half_up * half_up);
    float outward = (x * normal_side + push_up * normal_up) /
                    (sqrtf(normal_side * normal_side + normal_up * normal_up) * sqrtf(x * x + push_up * push_up));
    if (outward <= 0.5f) {
        g_aim.at_edge = 0.0f;
        return;
    }
    g_aim.at_edge += seconds;
    if (g_aim.at_edge >= g_settings.break_seconds) {
        g_break_threshold = BREAK_NOW;
        g_break_ms = now_ms();
        g_free_aim_ramp = 1;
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

static int redirect_call(uintptr_t site_address, void *hook);
static void __cdecl crosshairs_hook(void);
static int16_t __fastcall aim_left_right_hook(void *pad, void *unused, void *ped);
static int16_t __fastcall aim_up_down_hook(void *pad, void *unused, void *ped);
static _Bool __fastcall get_target_hook(void *pad, void *unused);
static _Bool __fastcall find_from_free_aim_hook(void *player, void *unused, void *target, int left);

/* A call of the game that we take over. Another mod may point it at its own function, before or after we do. */
typedef struct {
    uintptr_t site;
    uintptr_t game_function;
    void *hook;
    void **next; /* where we keep the function the call went to, which our hook calls */
    const char *what;
    int reported;
} TakenCall;

static TakenCall g_taken_calls[] = {
    {CROSSHAIRS_CALL, DRAW_CROSSHAIRS, (void *)crosshairs_hook, &g_draw_crosshairs, "crosshair", 0},
    {AIM_LEFT_RIGHT_CALL, AIM_LEFT_RIGHT, (void *)aim_left_right_hook, &g_aim_left_right, "free-aim stick left-right", 0},
    {AIM_UP_DOWN_CALL, AIM_UP_DOWN, (void *)aim_up_down_hook, &g_aim_up_down, "free-aim stick up-down", 0},
};

static TakenCall g_pick_calls[] = {
    {GET_TARGET_CALL, GET_TARGET, (void *)get_target_hook, &g_get_target, "aim button", 0},
    {FIND_FROM_FREE_AIM_CALL, FIND_NEXT_TARGET, (void *)find_from_free_aim_hook, &g_find_from_free_aim,
     "free-aim target search", 0},
};

/* If a call no longer goes to our hook, keep the function it goes to for our hook to call, and point the call at
 * our hook again. We do this when we install and on every frame the player is locked on. */
static void keep_calls(TakenCall *calls, size_t count) {
    for (size_t i = 0; i < count; i++) {
        TakenCall *call = &calls[i];
        unsigned char *site = (unsigned char *)call->site;
        if (site[0] != 0xE8) {
            if (!call->reported) log_line("The %s call at 0x%X is not a call any more: left alone.", call->what, (unsigned)call->site);
            call->reported = 1;
            continue;
        }
        uintptr_t current = (uintptr_t)(site + 5) + *(int32_t *)(site + 1);
        if (current == (uintptr_t)call->hook) continue;
        *call->next = (void *)current;
        if (redirect_call(call->site, call->hook) && current != call->game_function)
            log_line("Another mod changed the %s call to 0x%X: we call it from ours.", call->what, (unsigned)current);
    }
}

static void keep_taken_calls(void) { keep_calls(g_taken_calls, sizeof g_taken_calls / sizeof g_taken_calls[0]); }

/* Change the address in the instruction at `at`, whose opcode bytes are `opcode`. Returns the address it had, or 0
 * when the instruction is another one. */
static uintptr_t replace_operand(uintptr_t at, const char *opcode, uintptr_t address) {
    size_t length = strlen(opcode);
    void *operand = (void *)(at + length);
    uint32_t before, after = (uint32_t)address;
    if (memcmp((const void *)at, opcode, length) != 0) return 0;
    memcpy(&before, operand, 4);
    if (before == after) return before;
    DWORD old;
    if (!VirtualProtect(operand, 4, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memcpy(operand, &after, 4);
    VirtualProtect(operand, 4, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void *)at, length + 4);
    return before;
}

/* Point the two checks at the flags we want. GInput may change them before or after we load, so we do this every
 * frame the player aims. */
static int keep_pick_checks(void) {
    uintptr_t before = replace_operand(DROP_CHECK, "\x80\x3D", (uintptr_t)&g_drop_lock);
    if (!before) return 0;
    if (before != (uintptr_t)&g_drop_lock) g_pick.mouse_or_half_press = (const volatile uint8_t *)before;
    return replace_operand(PICK_CHECK, "\xA0", MOUSE_AIM) != 0;
}

static void log_press(const char *result) {
    if (g_pick.lines >= MAX_PRESS_LINES) return;
    g_pick.lines++;
    uint8_t *player = *(uint8_t **)PLAYER_PED;
    int slot = *(const int8_t *)(player + PED_ACTIVE_WEAPON_SLOT);
    log_line("%s, L2 %s, weapon %d: %s.", g_pick.pressed == 1 ? "L1" : "R1",
             *g_pick.mouse_or_half_press ? "part way" : "fully pressed",
             *(const int32_t *)(player + PED_WEAPONS + slot * 0x1C), result);
}

/* Runs once per frame, before the targeting code: whether the player holds the aim button. */
static _Bool __fastcall get_target_hook(void *pad, void *unused) {
    (void)unused;
    _Bool aiming = ((PadButton)g_get_target)(pad);
    uint8_t *player = *(uint8_t **)PLAYER_PED;
    if (pad != (void *)PAD0 || !player) return aiming;
    void *target = *(void **)(player + PED_TARGET);
    if (g_pick.pressed && aiming) {
        if (target && target != g_pick.target_before) {
            log_press(g_pick.target_before ? "switched to another target" : "locked on from free aim");
        } else {
            log_press(target ? "no other target on that side" : "no target in reach");
        }
    }
    if (!aiming || !target) g_pick.held = 0;
    g_pick.pressed = !aiming                                 ? 0
                     : ((PadButton)SHIFT_TARGET_LEFT)(pad)  ? 1
                     : ((PadButton)SHIFT_TARGET_RIGHT)(pad) ? 2
                                                            : 0;
    g_pick.target_before = target;
    keep_pick_checks();
    g_drop_lock = g_pick.held ? *(const volatile uint8_t *)MOUSE_AIM : *g_pick.mouse_or_half_press;
    return aiming;
}

/* The game searches one side of the aim. With nobody there we search the other side, so that a press also locks on
 * when the aim is just past the only target. */
static _Bool __fastcall find_from_free_aim_hook(void *player, void *unused, void *target, int left) {
    (void)unused;
    FindNextTarget find = (FindNextTarget)g_find_from_free_aim;
    left = left & 0xFF; /* the caller sets only the low byte */
    _Bool found = find(player, target, left) || find(player, target, !left);
    if (found) {
        g_pick.held = 1;
        g_aim.target = NULL; /* the aim starts at the game's point on the target */
    }
    return found;
}

static void __fastcall marker_hook(void *target, void *unused, float *position, int bone, int update) {
    (void)unused;
    keep_taken_calls();
    update_offset(target);
    g_bone_position(target, position, bone, update);
    memcpy(g_aim.base, position, sizeof g_aim.base);
    add_offset(position);
    memcpy(g_aim.point, position, sizeof g_aim.point);
}

static void __fastcall aim_point_hook(void *target, void *unused, float *position, int bone, int update) {
    (void)unused;
    g_bone_position(target, position, bone, update);
    if (target == g_aim.target && locked_on(LOST_LOCK_MS)) memcpy(position, g_aim.point, sizeof g_aim.point);
}

/* The lock-on camera looks at the target's spine, and the game's aim point is higher, on the chest or the head. We
 * move the camera's point by our offset, and shift it from the spine towards the game's point as the aim moves out,
 * smoothly, so that it is on the aim point when the aim reaches the edge and the lock may drop. At zero offset the
 * camera looks where the game has it look, so touching the stick does not make it jump. */
static void __fastcall camera_target_hook(void *target, void *unused, float *position, int bone, int update) {
    (void)unused;
    g_camera_target(target, position, bone, update);
    if (target != g_aim.target || !locked_on(LOST_LOCK_MS)) return;
    float t = fminf(1.0f, extent() / CAMERA_SHIFT_EXTENT);
    float shift = t * t * (3.0f - 2.0f * t);
    for (int i = 0; i < 3; i++)
        position[i] += shift * (g_aim.base[i] - position[i]) + (g_aim.point[i] - g_aim.base[i]);
}

static _Bool __fastcall force_death_hook(void *calculator, void *unused, void *ped, void *response) {
    (void)unused;
    uint8_t *player = *(uint8_t **)PLAYER_PED;
    uint8_t *player_data = player ? *(uint8_t **)(player + PED_PLAYER_DATA) : NULL;
    void *damager = *(void **)calculator; /* CPedDamageResponseCalculator::m_pDamager */
    if (!player_data || damager != player || !locked_on(LOST_LOCK_MS))
        return g_will_force_death(calculator, ped, response);
    uint8_t flags = player_data[PLAYER_FLAGS];
    player_data[PLAYER_FLAGS] = flags | FREE_AIMING_BIT;
    _Bool result = g_will_force_death(calculator, ped, response);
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

/* Scale for the free-aim stick: the camera turns with the square of the stick, so we scale the stick by the square
 * root of the share of the speed we want. */
static float free_aim_stick_scale(void) {
    if (!g_free_aim_ramp) return 1.0f;
    float t = (now_ms() - g_break_ms) / 1000.0f;
    if (t >= g_settings.free_ramp) {
        g_free_aim_ramp = 0;
        return 1.0f;
    }
    float share = g_settings.free_start + (1.0f - g_settings.free_start) * t / g_settings.free_ramp;
    return sqrtf(share);
}

static int16_t __fastcall aim_left_right_hook(void *pad, void *unused, void *ped) {
    (void)unused;
    return (int16_t)(((AimWeaponAxis)g_aim_left_right)(pad, ped) * free_aim_stick_scale());
}

static int16_t __fastcall aim_up_down_hook(void *pad, void *unused, void *ped) {
    (void)unused;
    return (int16_t)(((AimWeaponAxis)g_aim_up_down)(pad, ped) * free_aim_stick_scale());
}

static void __cdecl crosshairs_hook(void) {
    ((DrawCrossHairs)g_draw_crosshairs)();
    /* The game dropped the lock in the frame after we lowered the threshold. */
    if (g_break_threshold == BREAK_NOW && now_ms() != g_break_ms) g_break_threshold = NEVER_BREAK;
    uint8_t *player = *(uint8_t **)PLAYER_PED;
    if (!g_settings.crosshair || !player || !locked_on(CROSSHAIR_LOST_MS) || !has_free_aim_crosshair(player)) return;
    float screen[3], w, h;
    if (!g_screen_coors(g_aim.point, screen, &w, &h, 1, 1)) return;
    draw_crosshair(player, screen[0], screen[1]);
    if (!g_crosshair_drawn) {
        g_crosshair_drawn = 1;
        log_line("Drew the free-aim crosshair at the lock-on aim for the first time.");
    }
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

static void install_free_aim_pick(void) {
    if (!calls(GET_TARGET_CALL, GET_TARGET) || !calls(FIND_FROM_FREE_AIM_CALL, FIND_NEXT_TARGET) ||
        memcmp((const void *)DROP_CHECK, "\x80\x3D", 2) != 0 || *(const uint8_t *)PICK_CHECK != 0xA0) {
        log_line("The targeting code is not the GTA SA 1.0 US code we know, or another mod changed it: L1 and R1 do "
                 "not lock on from free aim.");
        return;
    }
    keep_calls(g_pick_calls, sizeof g_pick_calls / sizeof g_pick_calls[0]);
    log_line("On: L1 and R1 lock on from free aim, with L2 pressed part way or fully.");
}

static void read_settings(void) {
    const char *ini = g_ini;
    g_settings.max_speed = ini_float(ini, "MaxSpeed", "1.5", 0.05f);
    g_settings.exponent = ini_float(ini, "ResponseExponent", "2.0", 1.0f);
    g_settings.ramp_seconds = ini_float(ini, "RampSeconds", "0.35", 0.01f);
    g_settings.start_share = fminf(1.0f, ini_float(ini, "StartShare", "0.3", 0.0f));
    g_settings.on_body_share = fminf(1.0f, ini_float(ini, "OnBodyShare", "0.75", 0.05f));
    g_settings.edge_side = ini_float(ini, "EdgeSide", "0.45", 0.05f);
    g_settings.edge_up = ini_float(ini, "EdgeUp", "0.8", 0.05f);
    g_settings.edge_down = ini_float(ini, "EdgeDown", "1.0", 0.05f);
    g_settings.break_seconds = ini_float(ini, "BreakSeconds", "0.0", 0.0f);
    g_settings.deadzone = GetPrivateProfileIntA("LockOnAim", "Deadzone", 30, ini);
    g_settings.crosshair = GetPrivateProfileIntA("LockOnAim", "Crosshair", 1, ini);
    g_settings.free_start = fminf(1.0f, ini_float(ini, "FreeAimStartShare", "0.15", 0.0f));
    g_settings.free_ramp = ini_float(ini, "FreeAimRampSeconds", "0.5", 0.0f);
    g_settings.free_aim_pick = GetPrivateProfileIntA("LockOnAim", "FreeAimPick", 1, ini);

}

/* The App Recipes page in the SleekConfig menu calls this after it writes to our ini. */
__declspec(dllexport) void AppRecipes_ReadSettings(void) {
    read_settings();
}

static void install(HINSTANCE self) {
    char path[MAX_PATH];
    DWORD n = GetModuleFileNameA(self, path, MAX_PATH);
    while (n > 0 && path[n - 1] != '\\') n--;
    path[n] = 0;
    snprintf(g_log, sizeof g_log, "%sAppRecipes.LockOnAim.log", path);
    snprintf(g_ini, sizeof g_ini, "%sAppRecipes.LockOnAim.ini", path);
    if (!GetPrivateProfileIntA("LockOnAim", "Enabled", 1, g_ini)) return;
    read_settings();

    /* Check every call before changing any, so we never move the marker without the shots. */
    const struct {
        uintptr_t site, function;
    } calls_we_change[] = {
        {MARKER_CALL, GET_TRANSFORMED_BONE_POSITION}, {GUN_ARM_CALL, GET_TRANSFORMED_BONE_POSITION},
        {SHOT_CALL, GET_TRANSFORMED_BONE_POSITION},   {FORCE_DEATH_CALL, COMPUTE_WILL_FORCE_DEATH},
        {CAMERA_TARGET_CALL, GET_BONE_POSITION},
    };
    for (size_t i = 0; i < sizeof calls_we_change / sizeof calls_we_change[0]; i++) {
        if (!calls(calls_we_change[i].site, calls_we_change[i].function)) {
            log_line("The call at 0x%X is not the GTA SA 1.0 US code we know, or another mod changed it: off.",
                     (unsigned)calls_we_change[i].site);
            return;
        }
    }
    const uintptr_t compares[] = {STICK_BREAK_COMPARE_1, STICK_BREAK_COMPARE_2};
    const unsigned char compare_bytes[6] = {0xD8, 0x1D, 0x28, 0x86, 0x85, 0x00}; /* fcomps dword [0x858628] */
    for (int i = 0; i < 2; i++) {
        if (memcmp((const void *)compares[i], compare_bytes, sizeof compare_bytes) != 0) {
            log_line("The stick comparison at 0x%X is not the GTA SA 1.0 US code we know, or another mod changed it: off.",
                     (unsigned)compares[i]);
            return;
        }
    }
    for (int i = 0; i < 2; i++) {
        float *threshold = &g_break_threshold;
        DWORD old;
        if (!VirtualProtect((void *)(compares[i] + 2), 4, PAGE_EXECUTE_READWRITE, &old)) return;
        memcpy((void *)(compares[i] + 2), &threshold, 4);
        VirtualProtect((void *)(compares[i] + 2), 4, old, &old);
    }
    if (redirect_call(SHOT_CALL, (void *)aim_point_hook) && redirect_call(GUN_ARM_CALL, (void *)aim_point_hook) &&
        redirect_call(FORCE_DEATH_CALL, (void *)force_death_hook) &&
        redirect_call(CAMERA_TARGET_CALL, (void *)camera_target_hook) && redirect_call(MARKER_CALL, (void *)marker_hook)) {
        keep_taken_calls();
        log_line("1.1.2 on: the right stick moves the lock-on aim (up to %.2f m/s, lock drops after %.2f s pushing out at "
                 "%.2f m to the side, %.2f m up or %.2f m down, deadzone %d).",
                 g_settings.max_speed, g_settings.break_seconds, g_settings.edge_side, g_settings.edge_up,
                 g_settings.edge_down, g_settings.deadzone);
        if (g_settings.free_aim_pick) install_free_aim_pick();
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
