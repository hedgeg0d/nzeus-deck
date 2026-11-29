/* App Store component ordering, independent of the graphical test environment. */
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "appstore.h"

static void write_file(const char *path, const char *data)
{
    FILE *f = fopen(path, "w"); assert(f); assert(fputs(data, f) >= 0); assert(!fclose(f));
}

static void check_last(int *out, int n, const char *name)
{
    assert(n > 1); assert(!strcmp(as_get(out[n - 1])->name, name));
}

int main(void)
{
    char dir[] = "/tmp/nzeus-store-sort-XXXXXX", cat[256], nz[256];
    int out[16], n;
    assert(mkdtemp(dir));
    snprintf(cat, sizeof cat, "%s/catalog", dir);
    snprintf(nz, sizeof nz, "%s/apps", dir);
    write_file(cat, "#nzeus-appstore 1 built=test\n"
                    "2048\tgames\tprog\tT\t15\t1\t2048\t\tFun game\n"
                    "zzz\tgames\tprog\tS\t15\t1\tzzz\t\tFun game\n");
    write_file(nz, "#nzeus-apps 1\n"
                   "hub\tgames\t1\t10\turl\tsha\tdev\tGPL\tFun hub\tcore missing\n"
                   "core\tgames\t1\t10\turl\tsha\tdev\tGPL\tFun core\n");
    assert(!setenv("NZ_APPSTORE_CATALOG", cat, 1));
    assert(!setenv("NZ_APPSTORE_NZAPPS", nz, 1));
    assert(as_load() == 4);
    assert(as_get(as_find("core"))->part && !as_get(as_find("hub"))->part);
    n = as_list(AS_CAT_GAMES, out, 16); check_last(out, n, "core");
    n = as_list(AS_CAT_TESTED, out, 16); check_last(out, n, "core");
    n = as_list(AS_CAT_NZEUS, out, 16); check_last(out, n, "core");
    n = as_search("Fun", out, 16); check_last(out, n, "core");
    as_set_installed_from_status("INSTALLED core\nINSTALLED 2048\n");
    n = as_list(AS_CAT_INSTALLED, out, 16); check_last(out, n, "core");
    as_free(); unlink(cat); unlink(nz); rmdir(dir);
    return 0;
}
