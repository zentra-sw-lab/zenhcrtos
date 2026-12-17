#ifndef CTXSCREEN_PLAYER_H
#define CTXSCREEN_PLAYER_H

#include <ctxscreen_api.h>

extern const ctxscreen_av_callbacks_t ctxscreen_player;
void ctxscreen_screen_start(void);
void ctxscreen_screen_event(const ctxscreen_event_t *event);
void ctxscreen_screen_update(const char *name, int error);
void ctxscreen_player_start_stats(void);
void ctxscreen_player_event(const ctxscreen_event_t *event);
void ctxscreen_player_status(void);
int ctxscreen_player_volume(int requested);
int ctxscreen_player_tone(void);

#endif
