#pragma once
#include <stdint.h>
#include <string>
/* The setup's picture. Before the disc is found: a sonar drawn here. After that: the disc's own intro film and Survival pictures, read from the player's
   disc, never part of the app. The bar is a green sound wave. Pixels are 0xffBBGGRR. GPL-3.0-or-later. */
#define SCREEN_WIDTH 1920
#define SCREEN_HEIGHT 1080
typedef struct {
    const char *title, *line, *note; /* what happens now, a second line, a third one */
    float done;                      /* 0 to 1, below 0 for no bar */
    int stopped;                     /* the setup needs the player: the wave turns amber and lies still */
} LoadingText;
enum LoadingShow { kSonar, kFilm, kMaps };
int loading_begin(const char *folder);                       /* font.raw from the kit; 0 if it can't be read */
void loading_disc(const std::string &folder);                /* the folder that stands for the disc: its pictures can be used from now on */
void loading_show(LoadingShow what);                         /* what to show behind the text; without the disc it is always the sonar */
const uint32_t *loading_draw(double seconds, const LoadingText *t);
