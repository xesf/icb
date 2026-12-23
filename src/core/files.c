/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * files.c
 *
 * See files.h.
 */
#include "files.h"

#include <string.h>

#if defined(_WIN32)

int file_find(const char *path, char *out, size_t size)
{
    size_t n = strlen(path);

    if (n >= size)
        return 0;
    memcpy(out, path, n + 1);
    return 1;
}

#else

#include <dirent.h>
#include <unistd.h>

static int lower(int c)
{
    return c >= 'A' && c <= 'Z' ? c + 'a' - 'A' : c;
}

/* The entry of the folder `out` (cut at `n`) called `name`, put after it. */
static int find_in(char *out, size_t n, size_t size, const char *name, size_t len)
{
    const struct dirent *e;
    int found = 0;
    DIR *d;

    if (n == 0)
        d = opendir(".");
    else
        d = opendir(out);
    if (d == NULL)
        return 0;
    while (!found && (e = readdir(d)) != NULL) {
        size_t i;

        for (i = 0; i < len && e->d_name[i] && lower((unsigned char)e->d_name[i]) == lower((unsigned char)name[i]); i++)
            ;
        if (i == len && e->d_name[i] == '\0' && n + len < size) {
            memcpy(out + n, e->d_name, len + 1);
            found = 1;
        }
    }
    closedir(d);
    return found;
}

int file_find(const char *path, char *out, size_t size)
{
    size_t n = 0;

    if (strlen(path) >= size)
        return 0;
    if (access(path, F_OK) == 0) {
        memcpy(out, path, strlen(path) + 1);
        return 1;
    }
    out[0] = '\0';
    while (*path) {
        size_t len = strcspn(path, "/");

        if (len == 0) {
            out[n++] = *path++;
            out[n] = '\0';
            continue;
        }
        memcpy(out + n, path, len);
        out[n + len] = '\0';
        if (access(out, F_OK) != 0) {
            out[n] = '\0';
            if (!find_in(out, n, size, path, len))
                return 0;
        }
        n += len;
        path += len;
    }
    return 1;
}

#endif

FILE *file_open(const char *path)
{
    char found[1024];
    FILE *f = fopen(path, "rb");

    if (f == NULL && file_find(path, found, sizeof(found)))
        f = fopen(found, "rb");
    return f;
}
