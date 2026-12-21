#ifndef MUSIC_SESSION_H
#define MUSIC_SESSION_H
#include "config.h"
#include "player.h"
bool session_restore(const config_t *cfg);
bool session_snapshot(config_t *cfg);
bool session_export(char *name, size_t cap);
#endif
