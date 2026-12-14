#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { kSaveBytes = 2048 };

/* launch_path has already passed SnesDs_ResolveLaunchPath, or is NULL. */
bool save_open(const char *launch_path, uint8_t *ram);
bool save_tick(const uint8_t *ram);
