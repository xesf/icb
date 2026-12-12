/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * icbtool.c
 *
 * Command-line tool for the game data of In Cold Blood and El Dorado.
 *
 *   icbtool hash <name>...            hash and folder name of each name
 *   icbtool list <cluster>            files in a CLU cluster
 *   icbtool extract <cluster> <dir>   write every file of a cluster to <dir>
 *   icbtool check <game dir>          parse every cluster under a game folder
 */
#include "../core/clu.h"
#include "../core/hash.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#define make_dir(p) _mkdir(p)
#else
#define make_dir(p) mkdir((p), 0777)
#endif

static int open_cluster(const char *path, Clu *clu, FILE **out, long *file_size)
{
    FILE *f = fopen(path, "rb");
    int err;

    if (f == NULL) {
        fprintf(stderr, "%s: %s\n", path, strerror(errno));
        return 0;
    }
    err = clu_read(clu, f);
    if (err != CLU_OK) {
        fprintf(stderr, "%s: %s\n", path, clu_error(err));
        fclose(f);
        return 0;
    }
    fseek(f, 0, SEEK_END);
    *file_size = ftell(f);
    *out = f;
    return 1;
}

static int cmd_hash(int argc, char **argv)
{
    int i;

    for (i = 0; i < argc; i++) {
        char name[HASH_NAME_LEN + 1];
        uint32_t h = hash_name(argv[i], name);
        char *p;

        for (p = name; *p; p++)
            *p = (char)tolower((unsigned char)*p);
        printf("%08x  %s  %s\n", h, name, argv[i]);
    }
    return 0;
}

static int cmd_list(const char *path)
{
    Clu clu;
    FILE *f;
    long size;
    uint32_t i;

    if (!open_cluster(path, &clu, &f, &size))
        return 1;
    printf("# %s: \"%s\" schema %u, header %u bytes, %u files, cluster hash %08x\n",
           path, clu.name, clu.schema, clu.header_size, clu.count, clu.cluster_hash);
    for (i = 0; i < clu.count; i++) {
        const CluEntry *e = &clu.entries[i];
        printf("%08x  %10u  %10u  %s\n", e->hash, e->offset, e->size, e->name ? e->name : "");
    }
    clu_free(&clu);
    fclose(f);
    return 0;
}

static int cmd_extract(const char *path, const char *dir)
{
    Clu clu;
    FILE *f;
    long size;
    uint32_t i;
    int bad = 0;

    if (!open_cluster(path, &clu, &f, &size))
        return 1;
    make_dir(dir);
    for (i = 0; i < clu.count; i++) {
        const CluEntry *e = &clu.entries[i];
        char out[1024];
        uint8_t *buf;
        FILE *o;

        if ((long)e->offset + (long)e->size > size || (buf = malloc(e->size ? e->size : 1)) == NULL) {
            fprintf(stderr, "%s: entry %u out of range\n", path, i);
            bad = 1;
            continue;
        }
        if (e->name && e->name[0] && !strpbrk(e->name, "/\\:"))
            snprintf(out, sizeof(out), "%s/%s", dir, e->name);
        else
            snprintf(out, sizeof(out), "%s/%08x", dir, e->hash);
        fseek(f, (long)e->offset, SEEK_SET);
        if (fread(buf, 1, e->size, f) != e->size || (o = fopen(out, "wb")) == NULL) {
            fprintf(stderr, "%s: cannot write entry %u\n", out, i);
            free(buf);
            bad = 1;
            continue;
        }
        fwrite(buf, 1, e->size, o);
        fclose(o);
        free(buf);
    }
    clu_free(&clu);
    fclose(f);
    return bad;
}

/* Checks one file that may be a cluster: header, entry bounds, overlaps, hashes. */
static void check_file(const char *path, int *clusters, int *problems)
{
    FILE *f = fopen(path, "rb");
    char magic[4];
    Clu clu;
    long size;
    uint32_t i, j;
    int err;

    if (f == NULL)
        return;
    if (fread(magic, 1, 4, f) != 4 || memcmp(magic, "CLU", 4) != 0) {
        fclose(f);
        return;
    }
    rewind(f);
    (*clusters)++;
    err = clu_read(&clu, f);
    if (err != CLU_OK) {
        printf("%s: %s\n", path, clu_error(err));
        (*problems)++;
        fclose(f);
        return;
    }
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    for (i = 0; i < clu.count; i++) {
        const CluEntry *e = &clu.entries[i];

        if (e->offset < clu.header_size || (long)e->offset + (long)e->size > size) {
            printf("%s: entry %u (%08x) outside the file\n", path, i, e->hash);
            (*problems)++;
        }
        if (e->name && e->name[0] && hash_string(e->name) != e->hash) {
            printf("%s: entry %u name \"%s\" hashes to %08x, table has %08x\n",
                   path, i, e->name, hash_string(e->name), e->hash);
            (*problems)++;
        }
        for (j = 0; j < i; j++)
            if (clu.entries[j].hash == e->hash) {
                printf("%s: entries %u and %u share hash %08x\n", path, j, i, e->hash);
                (*problems)++;
            }
    }
    clu_free(&clu);
    fclose(f);
}

static void check_dir(const char *dir, int *clusters, int *problems)
{
    DIR *d = opendir(dir);
    struct dirent *de;

    if (d == NULL)
        return;
    while ((de = readdir(d)) != NULL) {
        char path[1024];
        struct stat st;

        if (de->d_name[0] == '.')
            continue;
        snprintf(path, sizeof(path), "%s/%s", dir, de->d_name);
        if (stat(path, &st) != 0)
            continue;
        if (S_ISDIR(st.st_mode))
            check_dir(path, clusters, problems);
        else if (S_ISREG(st.st_mode))
            check_file(path, clusters, problems);
    }
    closedir(d);
}

static int cmd_check(const char *dir)
{
    int clusters = 0, problems = 0;

    check_dir(dir, &clusters, &problems);
    printf("%d clusters, %d problems\n", clusters, problems);
    return problems != 0 || clusters == 0;
}

static int usage(void)
{
    fputs("usage: icbtool hash <name>...\n"
          "       icbtool list <cluster>\n"
          "       icbtool extract <cluster> <dir>\n"
          "       icbtool check <game dir>\n", stderr);
    return 2;
}

int main(int argc, char **argv)
{
    if (argc >= 3 && strcmp(argv[1], "hash") == 0)
        return cmd_hash(argc - 2, argv + 2);
    if (argc == 3 && strcmp(argv[1], "list") == 0)
        return cmd_list(argv[2]);
    if (argc == 4 && strcmp(argv[1], "extract") == 0)
        return cmd_extract(argv[2], argv[3]);
    if (argc == 3 && strcmp(argv[1], "check") == 0)
        return cmd_check(argv[2]);
    return usage();
}
