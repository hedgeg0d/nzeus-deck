#ifndef NZEUS_SYSINFO_H
#define NZEUS_SYSINFO_H
#include <stddef.h>

/* A few lines about the system (kernel, memory, SD card, Wi-Fi, uptime),
 * read live from Linux, for the System window. */
void sysinfo_text(char *buf, size_t size);
long sysinfo_meminfo_kb(const char *key);       /* one /proc/meminfo value in kB, -1 if missing */
void sysinfo_kernel(char *buf, size_t size);    /* "4.4.186-release" */
void sysinfo_version(char *buf, size_t size);   /* "NZEUS Deck v1.0-beta.4" (from the card's nzeus/VERSION) */
extern const char *sysinfo_version_file;        /* that file (tests point it elsewhere) */

#endif
