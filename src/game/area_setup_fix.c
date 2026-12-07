/* Port-side fix for Area_RunSetupIf and Area_RunSetupIfNot.
 *
 * In bof3-decomp (src/engine/area/map/area_setup_script.c), both functions are declared
 * `void` and end in `cursor++;`, relying on MIPS GCC 2.7.2 leaving the advanced pointer in
 * $v0. Modern GCC drops `cursor++` as dead code, leaving Area_RunSetupBranch stuck on 0xFE.
 */
#define Area_RunSetupIf bof3_decl_Area_RunSetupIf
#define Area_RunSetupIfNot bof3_decl_Area_RunSetupIfNot
#include "engine/game/00/game_00.h"
#undef Area_RunSetupIf
#undef Area_RunSetupIfNot

static u8* RunSetupConditional(u8* cursor, int invert) {
    u8 flag = 0;
    u8 count = 0;
    int taken = ((*(ScriptOpCallback*)(&g_AreaScriptTests + ((*cursor++ & SCRIPT_TEST_MASK) * 4)))(
                     &cursor) &
                 BYTE_MASK) != 0;
    if (invert) {
        taken = !taken;
    }

    count++;
    cursor++;
    while (count != 0 || cursor[0] != AREA_SETUP_CONTROL_BLOCK_END) {
        const int run_branch = taken ? (flag == 0) : (flag != 0);
        if (run_branch) {
            cursor = Area_RunSetupBlockStep(cursor, (s8*)&flag, &count);
        } else {
            cursor = Area_SkipSetupBlockStep(cursor, (s8*)&flag, &count);
        }
    }
    return cursor + 1;
}

u8* Area_RunSetupIf(u8* cursor) {
    return RunSetupConditional(cursor, 0);
}

u8* Area_RunSetupIfNot(u8* cursor) {
    return RunSetupConditional(cursor, 1);
}
