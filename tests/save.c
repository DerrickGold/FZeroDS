#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "save.h"

static void settle(uint8_t *ram)
{
    for (int i = 0; i < 61; ++i) assert(save_tick(ram));
}

int main(void)
{
    uint8_t ram[kSaveBytes] = {0};
    assert(save_open("my game.nds", ram));
    ram[12] = 9;
    for (int i = 0; i < 51; ++i) assert(save_tick(ram));
    ram[12] = 3;
    for (int i = 0; i < 51; ++i) assert(save_tick(ram));
    assert(!fopen("my game.srm", "rb"));
    settle(ram);

    memset(ram, 0, sizeof(ram));
    assert(save_open("my game.nds", ram) && ram[12] == 3);
    ram[12] = 7;
    settle(ram);
    assert(save_open("my game.nds", ram) && ram[12] == 7);
    assert(!remove("my game.srm"));
    assert(save_open("my game.nds", ram) && ram[12] == 3);

    FILE *f = fopen("my game.srm", "wb");
    assert(f && fputc(5, f) == 5 && !fclose(f));
    ram[0] = 6;
    assert(!save_open("my game.nds", ram) && ram[0] == 6);
    f = fopen("my game.srm", "rb");
    assert(f && fgetc(f) == 5 && fgetc(f) == EOF && !fclose(f));
    puts("Save debounce, reload, backup recovery and malformed-file checks passed");
}
