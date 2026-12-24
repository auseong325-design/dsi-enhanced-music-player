// For what the drawer does with files. One such call can take a slow card a
// tenth of a second, and a save makes a dozen: the sound is served before each.
#ifndef NTR_DRAWER_CARD_H
#define NTR_DRAWER_CARD_H
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>
void host_pump(void);
#define open(...)       (host_pump(), open(__VA_ARGS__))
#define close(f)        (host_pump(), close(f))
#define stat(p, s)      (host_pump(), stat(p, s))
#define rename(a, b)    (host_pump(), rename(a, b))
#define unlink(p)       (host_pump(), unlink(p))
#define mkdir(p, m)     (host_pump(), mkdir(p, m))
#define opendir(p)      (host_pump(), opendir(p))
#endif
