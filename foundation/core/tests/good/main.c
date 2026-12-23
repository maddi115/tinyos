#include "maddis.h"
void app(void) {                                    // everything a guest may do, and one thing it may not without a yes
    static char got[64];
    int ok = maddis_write("a.txt", "hello") == 0 && maddis_read("a.txt", got, sizeof got) == 5 && got[4] == 'o'
          && maddis_list(got, sizeof got) == 6 && maddis_delete("a.txt") == 0
          && maddis_read("a.txt", got, sizeof got) == MADDIS_NOT_FOUND
          && maddis_notify("hi") == MADDIS_NOT_ALLOWED && maddis_live("cpu", got, sizeof got) == MADDIS_NOT_ALLOWED;
    for (int i = 0; i < 50; i++) maddis_printf("note %d", i);          // more notes than the mailbox has room for
    maddis_sleep(50);
    if (!ok) __builtin_trap();
}
