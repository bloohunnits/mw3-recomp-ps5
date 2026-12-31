/* The app's side of the split: loads game_code.so and fills the slots that split.py's app_glue.s jumps through. GPL-3.0-or-later. */
#include "game_loader.h"
#include <string.h>
#include <unistd.h>

/* The table in game_code.so, written by split.py */
typedef struct { uint64_t abi; const void *image; uint64_t image_bytes; const uint8_t *unwind; uint64_t count; void *function[]; } GameTable;
extern const uint64_t mw3_split_abi, mw3_slot_count, mw3_image_bytes;
extern void *mw3_slots[];
extern uint8_t PPCFuncMappings[];
void *mw3_game_table;
void __unw_add_dynamic_eh_frame_section(uintptr_t eh_frame);

int mw3_connect_game(const char *path) {
    unlink("/app0/game_code.txt");
    const int rc = game_load(path);
    if (rc) return rc;
    const GameTable *t = mw3_game_table;
    if (t->abi != mw3_split_abi || t->count != mw3_slot_count || t->image_bytes != mw3_image_bytes)
        return game_log("this game code was built for another version of the app"), -10;
    for (uint64_t i = 0; i < t->count; i++) mw3_slots[i] = t->function[i];
    memcpy(PPCFuncMappings, t->image, t->image_bytes);
    __unw_add_dynamic_eh_frame_section((uintptr_t)t->unwind);   /* a guest thread ends by throwing through game code */
    game_log("connected: %llu functions", (unsigned long long)t->count);
    return 0;
}
