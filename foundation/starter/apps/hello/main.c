// hello - everything an app can do is in core/maddis.h
#include "maddis.h"

void app(void) {
    static char cpu[32], ram[64];

    maddis_print("hello from my first app");
    maddis_live("cpu", cpu, sizeof cpu);
    maddis_live("ram", ram, sizeof ram);
    maddis_printf("your PC: cpu %s, ram %s", cpu, ram);

    maddis_write("last.txt", "hello was here");      // saved in apps/hello/files/
    maddis_notify("hello from my first app");        // pops up on the island
}
