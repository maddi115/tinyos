// maddis.h - the only thing an app includes.
//
//   #include "maddis.h"
//   void app(void) { maddis_print("hello"); }
//
// Put it in apps/hello/main.c (yours) or guests/hello/main.c (from someone else),
// then type:  maddis run hello
//
// Every call leaves a note in the app's mailbox, and maddis does the job.
// Guest apps can use only what is in this file: no printf, no fopen, no internet.
#ifndef MADDIS_H
#define MADDIS_H

#define MADDIS_FILE_MAX  65536          // the biggest file, in bytes
#define MADDIS_NAME_MAX  48             // letters, numbers, dot, dash and _ only

// what a call can answer when it did not work
#define MADDIS_NOT_FOUND   (-1)
#define MADDIS_NOT_ALLOWED (-2)         // a bad name, or something you did not say yes to
#define MADDIS_FULL        (-3)         // too big, too many files, or too often

void app(void);                         // you write this one

void maddis_print(const char *text);                             // one line in the terminal
void maddis_printf(const char *how, ...);                        // the same, with %d %u %x %s %c %%

int  maddis_write(const char *name, const char *text);           // save a file in the app's own files/
int  maddis_read(const char *name, char *out, int max);          // read it back: how many bytes, or an error
int  maddis_delete(const char *name);
int  maddis_list(char *out, int max);                            // the app's file names, one per line

int  maddis_notify(const char *text);                            // pop up on the island  (guests: put notify in wants.txt)
int  maddis_live(const char *what, char *out, int max);          // "cpu" or "ram"        (guests: put live in wants.txt)
void maddis_sleep(int ms);                                       // rest. a loop that never rests gets a guest stopped

#endif
