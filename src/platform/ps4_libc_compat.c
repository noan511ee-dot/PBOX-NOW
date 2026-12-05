// SPDX-License-Identifier: GPL-3.0-or-later
// Compatibility symbols emitted by newer host-oriented headers but absent from
// the OpenOrbis PS4 libc. These forward to the PS4 libc entry points.
#include <fcntl.h>
#include <stdarg.h>
#include <stdlib.h>

long pbox_isoc23_strtol(const char *text, char **end, int base) __asm__("__isoc23_strtol");
long pbox_isoc23_strtol(const char *text, char **end, int base) {
    return strtol(text, end, base);
}

int pbox_fcntl64(int fd, int command, ...) __asm__("fcntl64");
int pbox_fcntl64(int fd, int command, ...) {
    va_list ap;
    va_start(ap, command);
    long argument = va_arg(ap, long);
    va_end(ap);
    return fcntl(fd, command, argument);
}
