/* Runs the targeting code of GTA San Andreas 1.0 US, from the aim button check to the end of the target choice in
 * ProcessPlayerWeapon, together with the add-on's hooks. We load the sections of the game's file at their own
 * addresses and replace the functions that need a running game. Argument: the path of gta_sa.exe. */
#include "lock_on_aim.c"
#include <stdlib.h>

#define SLICE_START 0x686897
#define SLICE_END 0x686D16  /* the target is chosen */
#define SLICE_NO_AIM 0x686EBC /* the player does not aim */
#define PEDS 4

/* This program starts at 0x400000 like the game, and this space covers the addresses of the game after it. */
static uint8_t g_space[0x1000000];
static int g_failures;
__attribute__((used)) static uint8_t *g_peds;                       /* a pedestrian pool; pedestrian 0 is the player */
static uint8_t g_player_data[0x200], g_flags_alive[PEDS], g_dead[PEDS], g_hidden[PEDS];
static uint8_t g_half_press;                  /* stands in for the flag of GInput */
static uint32_t g_weapon_info[0x20];
__attribute__((used)) static uint32_t g_task_info[0x20];
static int g_aim_button, g_left, g_right;

static void check(const char *what, int ok) { printf("%s  %s\n", ok ? "ok  " : "FAIL", what); g_failures += !ok; }
static int index_of(void *ped) { return ped ? (int)(((uint8_t *)ped - g_peds) / 0x7C4) : -1; }
static void *target(void) { return *(void **)(g_peds + PED_TARGET); }

static void jump(uintptr_t at, void *to) {
    *(uint8_t *)at = 0xE9;
    *(int32_t *)(at + 1) = (int32_t)((uintptr_t)to - (at + 5));
}
/* Make the function at `at` return `value` and remove `arguments` bytes of arguments. */
static void returns(uintptr_t at, uint32_t value, int arguments) {
    uint8_t code[8] = {0xB8, 0, 0, 0, 0, 0xC2, (uint8_t)arguments, 0};
    memcpy(code + 1, &value, 4);
    memcpy((void *)at, code, 8);
}
static _Bool __fastcall aim_button(void *pad) { (void)pad; return g_aim_button; }
static _Bool __fastcall left_button(void *pad) { (void)pad; return g_left; }
static _Bool __fastcall right_button(void *pad) { (void)pad; return g_right; }
static _Bool __cdecl no(void) { return 0; }
static _Bool __cdecl alive(void *ped) { return !g_dead[index_of(ped)]; }
static _Bool __cdecl behind_wall(void *player, void *ped) { (void)player; return g_hidden[index_of(ped)]; }
static void __fastcall clear_target(void *player) { *(void **)((uint8_t *)player + PED_TARGET) = NULL; }
/* The automatic lock-on of a new full press: the first living pedestrian, and a target the player has stays. */
static _Bool __fastcall find_target(void *player) {
    void **t = (void **)((uint8_t *)player + PED_TARGET);
    for (int i = 1; !*t && i < PEDS; i++)
        if (g_flags_alive[i] && !g_dead[i]) *t = g_peds + i * 0x7C4;
    return *t != NULL;
}

__attribute__((used)) static uint8_t g_frame[0x40200];
__attribute__((used)) static uint32_t g_saved_esp;
__attribute__((naked, used)) static void slice_done(void) {
    __asm__("movl _g_saved_esp, %esp\n popl %edi\n popl %esi\n popl %ebx\n popl %ebp\n ret");
}
__attribute__((naked)) static void run_slice(void) {
    __asm__("pushl %ebp\n pushl %ebx\n pushl %esi\n pushl %edi\n movl %esp, _g_saved_esp\n"
            "leal _g_frame+0x40000, %esp\n movl _g_peds, %esi\n movl $_g_task_info, %ebx\n movl $0xB73458, %ebp\n"
            "movl $0x686897, %eax\n jmp *%eax");
}
static void frame(void) {
    *(uint32_t *)GAME_TIME_MS += 16;
    *(uint32_t *)(g_frame + 0x40000 + 0x2C) = (uint32_t)g_task_info;
    run_slice();
    /* What the game does after the slice: a gun with a target is not free-aiming. */
    if (target()) g_player_data[PLAYER_FLAGS] &= ~FREE_AIMING_BIT;
    g_left = g_right = 0;
}
static void place(int i, float x, float y) {
    uint8_t *ped = g_peds + i * 0x7C4;
    ((float *)(ped + 4))[0] = x;
    ((float *)(ped + 4))[1] = y;
    ped[0x1C] = 0x80; /* visible */
    ped[0x36] = 3;    /* a pedestrian */
    *(uint32_t *)(ped + 0x530) = 1;
    *(uint32_t *)(ped + 0x598) = 4;
    g_flags_alive[i] = 1;
}
/* Free aim along +y, with L2 part way or fully pressed. */
static void free_aim(int half) {
    g_aim_button = 0; frame();
    for (int i = 1; i < PEDS; i++) *(uint32_t *)(g_peds + i * 0x7C4 + 0x530) = 1;
    memset(g_dead, 0, sizeof g_dead); memset(g_hidden, 0, sizeof g_hidden);
    *(void **)(g_peds + PED_TARGET) = NULL;
    g_player_data[PLAYER_FLAGS] |= FREE_AIMING_BIT;
    g_aim_button = 1; g_half_press = (uint8_t)half; frame();
}
static int press(int left) { g_left = left; g_right = !left; frame(); return index_of(target()); }
static void kill_target(void) { int i = index_of(target()); g_dead[i] = 1; *(uint32_t *)(g_peds + i * 0x7C4 + 0x530) = 0x37; }

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 2) return 2;
    uintptr_t first = (uintptr_t)g_space, last = first + sizeof g_space;
    DWORD old;
    if (first > 0x50BFF0 || last < 0xC20000 || !VirtualProtect(g_space, sizeof g_space, PAGE_EXECUTE_READWRITE, &old)) {
        printf("the space is at 0x%X to 0x%X\n", (unsigned)first, (unsigned)last);
        return 2;
    }
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 2;
    static uint8_t head[0x1000];
    fread(head, 1, sizeof head, f);
    IMAGE_NT_HEADERS32 *nt = (void *)(head + *(int32_t *)(head + 0x3C));
    IMAGE_SECTION_HEADER *section = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        if (section[i].VirtualAddress + section[i].SizeOfRawData > 0x1200000) continue;
        uint8_t *data = malloc(section[i].SizeOfRawData);
        fseek(f, (long)section[i].PointerToRawData, SEEK_SET);
        fread(data, 1, section[i].SizeOfRawData, f);
        for (uint32_t j = 0; j < section[i].SizeOfRawData; j++) {
            uint32_t at = section[i].VirtualAddress + j;
            if (0x400000 + at >= first && 0x400000 + at < last) *(uint8_t *)(0x400000 + at) = data[j];
        }
        free(data);
    }
    fclose(f);

    static uint8_t pool_flags[PEDS];
    static struct { void *objects; uint8_t *flags; int size; } peds = {0, pool_flags, PEDS}, none = {0, pool_flags, 0};
    g_peds = calloc(PEDS, 0x7C4);
    peds.objects = g_peds;
    *(void **)0xB74490 = &peds; *(void **)0xB7449C = &none; *(void **)0xB74494 = &none;
    *(void **)PLAYER_PED = g_peds;
    *(void **)(g_peds + PED_PLAYER_DATA) = g_player_data;
    static float player_matrix[18] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0};
    *(void **)(g_peds + 0x14) = player_matrix;
    g_peds[0x36] = 3; *(uint32_t *)(g_peds + 0x530) = 1;
    g_peds[PED_ACTIVE_WEAPON_SLOT] = 2; g_player_data[0x20] = 2;
    *(uint32_t *)(g_peds + PED_WEAPONS + 2 * 0x1C) = 22;
    g_weapon_info[0] = 0; ((float *)g_weapon_info)[1] = 35.0f; g_weapon_info[6] = 1;
    g_task_info[0] = 1; g_task_info[6] = 1; g_task_info[3] = 1000000; /* the weapon can lock on */
    *(float *)0xB6F9AC = 0.0f; *(float *)0xB6F9B0 = 1.0f; /* the camera looks along +y, from the origin */
    place(1, -3.0f, 10.0f); place(2, 1.0f, 10.0f); place(3, 5.0f, 10.0f);

    static const struct { uintptr_t at; uint32_t value; int arguments; } fixed[] = {
        {0x50BFF0, 0, 0}, {0x56D270, 0, 0}, {0x60C0C0, 0, 8}, {0x5E6580, 1, 0},
        {0x5F7F40, 0, 0}, {0x609F80, 1, 20}, {0x541040, 0, 4}, {0x5410C0, 0, 4}, {0x571A00, 0, 4}, {0x571B70, 0, 4},
        {0x60B650, 0, 4}, {0x5DF8F0, 0, 0}, {0x5406B0, 0, 0},
    };
    for (size_t i = 0; i < sizeof fixed / sizeof fixed[0]; i++) returns(fixed[i].at, fixed[i].value, fixed[i].arguments);
    returns(0x743C60, (uint32_t)g_weapon_info, 0);
    /* The function starts with a detour that pushes its exception handler. We push a handler of zero in its place. */
    memcpy((void *)(FIND_NEXT_TARGET + 2), "\x68\0\0\0\0", 5);
    redirect_call(0x686994, (void *)no); redirect_call(0x60E850, (void *)no); /* whether cars can be targets */
    jump(GET_TARGET, (void *)aim_button); jump(SHIFT_TARGET_LEFT, (void *)left_button); jump(SHIFT_TARGET_RIGHT, (void *)right_button);
    jump(0x609D90, (void *)alive); jump(0x60B550, (void *)behind_wall); jump(0x609C80, (void *)clear_target); jump(0x60DC50, (void *)find_target);
    jump(SLICE_END, (void *)slice_done); jump(SLICE_NO_AIM, (void *)slice_done);
    /* GInput points these checks at its own flag. */
    replace_operand(DROP_CHECK, "\x80\x3D", (uintptr_t)&g_half_press);
    replace_operand(PICK_CHECK, "\xA0", (uintptr_t)&g_half_press);
    replace_operand(0x686905, "\xA0", (uintptr_t)&g_half_press);
    replace_operand(0x686CE6, "\xA0", (uintptr_t)&g_half_press);
    snprintf(g_log, sizeof g_log, "%s.log", argv[0]);
    remove(g_log);

    free_aim(1); int half_before = press(1);
    free_aim(0); int full_before = press(1);
    printf("      without the add-on: L1 in free aim picks %d half pressed, %d fully pressed\n", half_before, full_before);
    check("without the add-on, L1 does nothing in free aim with L2 half pressed", half_before == -1);
    free_aim(0); press(1); g_half_press = 1; frame();
    check("without the add-on, easing off L2 drops a lock", !target());

    install_free_aim_pick();
    for (int half = 1; half >= 0; half--) {
        printf("L2 %s:\n", half ? "half pressed" : "fully pressed");
        free_aim(half); check("  free aim stays free without a press", !target());
        frame(); frame(); check("  and stays free", !target());
        check("  L1 locks on to the nearest one to the left", press(1) == 1);
        for (int i = 0; i < 5; i++) frame();
        check("  the lock stays", index_of(target()) == 1);
        check("  R1 then switches to the next one", press(0) == 2);
        for (int i = 0; i < 5; i++) frame();
        check("  that lock stays", index_of(target()) == 2);
        check("  R1 again switches to the next one", press(0) == 3);
        free_aim(half); check("  R1 locks on to the nearest one to the right", press(0) == 2);
        kill_target(); frame(); frame();
        if (half) check("  after a kill the player is in free aim", !target());
        if (!target()) check("  after a kill, R1 locks on to the next one", press(0) == 3);
        g_aim_button = 0; frame(); check("  releasing L2 ends it", !g_pick.held);
        free_aim(half); g_hidden[1] = 1; check("  with nobody to the left, L1 takes the nearest one", press(1) == 2);
        free_aim(half); g_hidden[1] = g_hidden[2] = g_hidden[3] = 1; check("  with nobody in reach, nothing happens", press(1) == -1 && !g_pick.held);
    }
    printf("Changing the press:\n");
    free_aim(0); press(1); g_half_press = 1; frame(); frame(); check("  a lock from free aim stays when L2 eases off", index_of(target()) == 1);
    free_aim(1); press(1); g_half_press = 0; frame(); find_target(g_peds); frame(); check("  and when L2 is pressed fully", index_of(target()) == 1);
    free_aim(0); g_player_data[PLAYER_FLAGS] &= ~FREE_AIMING_BIT; find_target(g_peds); frame();
    check("  the game's own lock is there", index_of(target()) == 1);
    check("  R1 switches it as in the game", press(0) == 2 && !g_pick.held);
    g_half_press = 1; frame(); check("  and it drops when L2 eases off, as in the game", !target());
    printf("Mouse:\n");
    free_aim(1); *(uint8_t *)MOUSE_AIM = 1; check("  with the mouse, nothing is picked", press(1) == -1); *(uint8_t *)MOUSE_AIM = 0;
    printf("GInput loading later:\n");
    replace_operand(PICK_CHECK, "\xA0", (uintptr_t)&g_half_press); replace_operand(DROP_CHECK, "\x80\x3D", (uintptr_t)&g_half_press);
    free_aim(1); press(1); frame(); frame(); check("  the lock still works", index_of(target()) == 1);
    printf("%d failures\n", g_failures);
    return g_failures != 0;
}
