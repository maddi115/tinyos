// viewer1-counter - an example of an app from someone else. It counts how often you ran it.
// It is in guests/, so it runs in the sandbox: it can only use what is in maddis.h.
#include "maddis.h"

void app(void) {
    static char text[16];
    int runs = 0;

    if (maddis_read("runs.txt", text, sizeof text) > 0)
        for (int i = 0; text[i] >= '0' && text[i] <= '9' && i < 8; i++) runs = runs * 10 + (text[i] - '0');
    runs++;

    char out[16], back[16];
    int n = 0, k = 0;
    for (int v = runs; v; v /= 10) back[n++] = '0' + v % 10;
    while (n) out[k++] = back[--n];
    out[k] = 0;
    maddis_write("runs.txt", out);

    maddis_printf("you have run me %d times", runs);
    if (maddis_notify("counted!") == MADDIS_NOT_ALLOWED) maddis_print("(you did not let me pop up on the island, that's ok)");
}
