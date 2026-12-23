/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * vox.c
 *
 * A character's animation set. See vox.h.
 */
#include "vox.h"
#include "raj.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../core/files.h"
#include "../core/hash.h"

/* ICB 0x4acce0: 16 bytes each. */
static const char *const set_names[2][VOX_SETS] = {
    { "unarmed", "gun", "crouched", "crouched_gun" },
    { "unarmed", "crouched" },   /* ED 0x4a22d0 */
};

const char *vox_set_name(int ed, uint32_t set)
{
    const char *n = set < VOX_SETS ? set_names[ed != 0][set] : NULL;

    return n ? n : "";
}

uint32_t vox_set_count(int ed)
{
    return ed ? 2 : VOX_SETS;
}

/* Reads an outfit cluster once; NULL if it is not there. */
static const VoxOutfit *open_outfit(VoxOutfits *o, const char *path)
{
    VoxOutfit *f;
    FILE *fp;
    long size;
    uint32_t i;

    for (i = 0; i < o->count; i++)
        if (strcmp(o->outfit[i].path, path) == 0)
            return o->outfit[i].data ? &o->outfit[i] : NULL;
    if (o->count == VOX_OUTFITS)
        return NULL;
    f = &o->outfit[o->count++];
    memset(f, 0, sizeof(*f));
    snprintf(f->path, sizeof(f->path), "%s", path);
    fp = file_open(path);
    if (fp == NULL)
        return NULL;
    if (fseek(fp, 0, SEEK_END) == 0 && (size = ftell(fp)) > 0 && fseek(fp, 0, SEEK_SET) == 0 &&
        (f->data = malloc((size_t)size)) != NULL && fread(f->data, 1, (size_t)size, fp) == (size_t)size &&
        clu_parse(&f->clu, f->data, (size_t)size) == CLU_OK) {
        f->size = (uint32_t)size;
        fclose(fp);
        return f;
    }
    fclose(fp);
    free(f->data);
    f->data = NULL;
    return NULL;
}

void vox_outfits_free(VoxOutfits *o)
{
    uint32_t i;

    for (i = 0; i < o->count; i++)
        if (o->outfit[i].data) {
            clu_free(&o->outfit[i].clu);
            free(o->outfit[i].data);
        }
    memset(o, 0, sizeof(*o));
}

/* ICB 0x408430, ED 0x4075a0 */
void vox_init(VoxImage *v, int ed, VoxOutfits *outfits, const char *root, const char *character,
              const char *outfit, uint32_t set)
{
    char c[HASH_NAME_LEN + 1], f[HASH_NAME_LEN + 1], path[600];

    memset(v, 0, sizeof(*v));
    v->ed = ed;
    snprintf(v->character, sizeof(v->character), "%s", character);
    snprintf(v->outfit, sizeof(v->outfit), "%s", outfit);
    /* Set 5 draws a warning; the original reads past its table then. */
    v->set = set < vox_set_count(ed) ? set : 0;
    hash_name(character, c);
    hash_name(outfit, f);
    /* "\C\%s\%s.OFT" */
    snprintf(path, sizeof(path), "%s/c/%s/%s.oft", root, c, f);
    v->file = outfits ? open_outfit(outfits, path) : NULL;
    memset(v->present, 0xff, sizeof(v->present));
    v->custom_ready = 0;
}

static int in_cluster(const VoxImage *v, uint32_t hash)
{
    return v->file != NULL && clu_find(&v->file->clu, hash) != NULL;
}

/* Names "<dir><anim>.raj" and ".rab" for slot i. */
static void name_files(VoxImage *v, uint32_t i, const char *dir, const char *anim)
{
    char rab[160];

    snprintf(rab, sizeof(rab), "%s%s.rab", dir, anim);
    snprintf(v->name[i], sizeof(v->name[i]), "%s%s.raj", dir, anim);
    v->rab_hash[i] = hash_string(rab);
    v->raj_hash[i] = hash_string(v->name[i]);
}

/* ICB 0x4086b0, ED 0x407850 */
int vox_init_anim(VoxImage *v, uint32_t type)
{
    char dir[40];

    if ((int)type >= anim_slots(v->ed)->count)
        return 0;
    snprintf(dir, sizeof(dir), "%s\\", vox_set_name(v->ed, v->set));
    name_files(v, type, dir, anim_name(v->ed, (int)type));
    v->present[type] = (int8_t)in_cluster(v, v->rab_hash[type]);
    return v->present[type];
}

int vox_has(VoxImage *v, uint32_t type)
{
    if (type >= VOX_ANIMS)
        return 0;
    if (v->present[type] == -1)
        vox_init_anim(v, type);
    return v->present[type] == 1;
}

/* ICB 0x408800, ED 0x4079a0 */
void vox_init_custom(VoxImage *v, const char *anim, const char *custom, int use_custom)
{
    char dir[40];

    if (v->custom_ready) {
        v->custom_ready = 0;
        return;
    }
    snprintf(dir, sizeof(dir), "%s\\", use_custom ? custom : vox_set_name(v->ed, v->set));
    name_files(v, (uint32_t)anim_slots(v->ed)->custom, dir, anim);
    /* Marked there even when the cluster lacks it (a warning only). */
    v->present[anim_slots(v->ed)->custom] = 1;
}

/* ICB 0x408a70 */
void vox_keep_custom(VoxImage *v)
{
    int c = anim_slots(v->ed)->custom, k = anim_slots(v->ed)->kept;

    v->present[k] = 1;
    memcpy(v->name[k], v->name[c], sizeof(v->name[0]));
    v->raj_hash[k] = v->raj_hash[c];
    v->rab_hash[k] = v->rab_hash[c];
}

const uint8_t *vox_raj(const VoxImage *v, uint32_t type, uint32_t *size)
{
    const CluEntry *e;

    if (type >= VOX_ANIMS || v->file == NULL || v->present[type] != 1 ||
        (e = clu_find(&v->file->clu, v->raj_hash[type])) == NULL || e->offset > v->file->size ||
        e->size > v->file->size - e->offset)
        return NULL;
    if (size)
        *size = e->size;
    return v->file->data + e->offset;
}

uint32_t vox_frames(const VoxImage *v, uint32_t type)
{
    uint32_t size = 0;
    const uint8_t *raj = vox_raj(v, type, &size);   /* first: it sets the size */

    return raj_frames(raj, size);
}

const uint8_t *vox_file(const VoxImage *v, const char *name, uint32_t *size)
{
    const CluEntry *e;

    if (v->file == NULL || (e = clu_find(&v->file->clu, hash_string(name))) == NULL ||
        e->offset > v->file->size || e->size > v->file->size - e->offset)
        return NULL;
    *size = e->size;
    return v->file->data + e->offset;
}
