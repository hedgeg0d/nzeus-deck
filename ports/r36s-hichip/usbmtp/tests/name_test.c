/* name_test.c - checks umtprd-nzeus.patch's name rule on this PC.
 * A name the PC sends (UTF-16, as MTP sends it) becomes a file or folder name
 * on the console: it must never point into another folder.
 * Built by test-umtprd-build.sh with uMTP-Responder's own src/usbstring.c. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "usbstring.h"

static int fails;

/* turn plain ASCII into the UTF-16 (little-endian) words MTP uses */
static void to_utf16(const char *s, uint16_t *out)
{
    unsigned char *b = (unsigned char *)out;
    size_t i;
    for (i = 0; s[i]; i++) { b[2 * i] = (unsigned char)s[i]; b[2 * i + 1] = 0; }
    b[2 * i] = 0; b[2 * i + 1] = 0;
}

static void check(const char *from_pc, const char *want)
{
    uint16_t u[300];
    char got[256];
    to_utf16(from_pc, u);
    unicode2charstring(got, u, sizeof got);
    if (strcmp(got, want)) {
        printf("FAIL name '%s' became '%s' (want '%s')\n", from_pc, got, want);
        fails++;
    } else {
        printf("ok   name '%s' -> '%s'\n", from_pc, got);
    }
}

int main(void)
{
    check("Crash Bandicoot (USA).bin", "Crash Bandicoot (USA).bin");   /* normal names unchanged */
    check("Disc 1.cue", "Disc 1.cue");
    check(".hidden", ".hidden");
    check("...", "...");
    check("a/b", "a_b");                                   /* never a path */
    check("../../etc/passwd", ".._.._etc_passwd");
    check("/etc", "_etc");
    check("..", "_.");                                     /* never "go up" */
    check(".", "_");
    printf(fails ? "NAME_TEST_FAILED\n" : "NAME_TEST_OK\n");
    return fails != 0;
}
