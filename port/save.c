/* Keep DS filesystem access out of SNES bus writes. Commit only when the
 * cartridge's SRAM has been stable for a second. Avoid flash writes in races. */
#include "save.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

enum { kPath = 1024 };
static char primary[kPath], backup[kPath], candidate[kPath];
static uint8_t committed[kSaveBytes], pending[kSaveBytes];
static unsigned quiet;
static bool exists;

enum FileState { ABSENT, VALID, INVALID };

static enum FileState read_image(const char *path, uint8_t *image)
{
    FILE *f = fopen(path, "rb");
    if (!f) return errno == ENOENT ? ABSENT : INVALID;
    bool ok = fread(image, 1, kSaveBytes, f) == kSaveBytes &&
              fgetc(f) == EOF && !ferror(f);
    if (fclose(f)) ok = false;
    return ok ? VALID : INVALID;
}

bool save_open(const char *launch_path, uint8_t *ram)
{
    const char *name = launch_path ? launch_path : "fat:/FZeroDS.nds";
    const char *extension = strrchr(name, '.');
    if (!extension || extension - name > kPath - 5) return false;
    int length = (int)(extension - name);
    snprintf(primary, kPath, "%.*s.srm", length, name);
    snprintf(backup, kPath, "%.*s.bak", length, name);
    snprintf(candidate, kPath, "%.*s.tmp", length, name);

    enum FileState state = read_image(primary, committed);
    if (state == INVALID) return false;  /* Never replace a malformed save. */
    if (state == ABSENT) {
        state = read_image(backup, committed);
        if (state == INVALID || (state == VALID && rename(backup, primary))) return false;
    }
    exists = state == VALID;
    if (exists) memcpy(ram, committed, kSaveBytes);
    else memcpy(committed, ram, kSaveBytes);
    quiet = 0;
    return true;
}

static bool commit(void)
{
    FILE *f = fopen(candidate, "wb");
    if (!f) return false;
    bool ok = fwrite(pending, 1, kSaveBytes, f) == kSaveBytes &&
              fflush(f) == 0 && fsync(fileno(f)) == 0;
    if (fclose(f)) ok = false;
    uint8_t check[kSaveBytes];
    if (!ok || read_image(candidate, check) != VALID || memcmp(check, pending, kSaveBytes))
        return false;
    if (exists) {
        if (remove(backup) && errno != ENOENT) return false;
        if (rename(primary, backup)) return false;
    }
    if (rename(candidate, primary)) {
        if (exists) (void)rename(backup, primary);
        return false;
    }
    exists = true;
    memcpy(committed, pending, kSaveBytes);
    return true;
}

bool save_tick(const uint8_t *ram)
{
    if (!memcmp(committed, ram, kSaveBytes)) {
        quiet = 0;
    } else if (!quiet || memcmp(pending, ram, kSaveBytes)) {
        memcpy(pending, ram, kSaveBytes);
        quiet = 60;
    } else if (!--quiet) {
        return commit();
    }
    return true;
}
