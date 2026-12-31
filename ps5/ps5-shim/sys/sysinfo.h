#pragma once
#include <string.h>
struct sysinfo { long uptime; unsigned long totalram, freeram, totalswap, freeswap; unsigned mem_unit; };
static inline int sysinfo(struct sysinfo *s){ memset(s,0,sizeof *s); s->totalram=s->freeram=8ul<<30; s->mem_unit=1; return 0; }
