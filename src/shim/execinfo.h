#pragma once
/* The console has no execinfo: the compiler's unwinder walks, and addresses are printed from the program's start (look them up in pie.sym). */
#include <unwind.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif
extern char __executable_start[] __attribute__((visibility("hidden")));
#ifdef __cplusplus
}
#endif
struct ps5_walk { void **at; int n, max; };
static inline _Unwind_Reason_Code ps5_walk_step(struct _Unwind_Context *c, void *p) {
    struct ps5_walk *w = (struct ps5_walk *)p;
    if (w->n >= w->max) return _URC_END_OF_STACK;
    w->at[w->n++] = (void *)_Unwind_GetIP(c);
    return _URC_NO_REASON;
}
static inline int backtrace(void **at, int max) { struct ps5_walk w = { at, 0, max }; _Unwind_Backtrace(ps5_walk_step, &w); return w.n; }
static inline void backtrace_symbols_fd(void *const *at, int n, int fd) { (void)fd; for (int i = 0; i < n; i++) fprintf(stderr, "%d mw3+0x%lx\n", i, (unsigned long)((char *)at[i] - __executable_start)); }
