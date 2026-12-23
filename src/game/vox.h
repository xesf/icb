/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * vox.h
 *
 * A character's animation set: the original's _vox_image (ICB 24228
 * bytes), which names the files of a character in an outfit and one of
 * its four weapon sets, and knows which animations exist. The files are
 * in the outfit's cluster, c/<character>/<outfit>.oft under the game
 * folder (names hashed), as "<set>\<animation>.raj" and ".rab".
 *
 * Only the logic's part is here: the animation info (.raj). The mesh,
 * textures, palettes and bones (.rap, .revtex, .rab) are for drawing.
 */
#ifndef ICB_GAME_VOX_H
#define ICB_GAME_VOX_H

#include <stdint.h>

#include "../core/clu.h"
#include "anim.h"

#define VOX_ANIMS       ANIM_MAX
#define VOX_SETS        4    /* unarmed, gun, crouched, crouched_gun */
#define VOX_OUTFITS     24

/* An outfit cluster, read whole; shared by the characters that wear it. */
typedef struct {
    char     path[600];
    uint8_t *data;
    uint32_t size;
    Clu      clu;
} VoxOutfit;

typedef struct {
    VoxOutfit outfit[VOX_OUTFITS];
    uint32_t  count;
} VoxOutfits;

typedef struct {
    int              ed;              /* El Dorado's animation list */
    char             character[32];   /* +330 */
    char             outfit[16];      /* +458 */
    uint32_t         set;             /* +588: the weapon set */
    const VoxOutfit *file;            /* +1464/+1608: its cluster; NULL if none */
    /* +0..: -1 not looked up yet, 0 missing, 1 there. */
    int8_t           present[VOX_ANIMS];
    char             name[VOX_ANIMS][72];  /* +12484: the .raj file names */
    uint32_t         raj_hash[VOX_ANIMS];  /* +1144 */
    uint32_t         rab_hash[VOX_ANIMS];  /* +848 */
    /* +1756: fn_preload_custom_mega_anim set the custom animation up
     * already; the next Init_custom_animation keeps it once. */
    uint8_t          custom_ready;
} VoxImage;

/* The animation sets, folders of a character's animations: In Cold
 * Blood's unarmed, gun, crouched and crouched_gun; El Dorado's unarmed
 * and crouched. fn_set_weapon takes these names. */
const char *vox_set_name(int ed, uint32_t set);
uint32_t vox_set_count(int ed);

/* ICB 0x408430, ED 0x4075a0: _vox_image::Init. Names the outfit's cluster under the
 * game folder root and forgets which animations exist. */
void vox_init(VoxImage *v, int ed, VoxOutfits *outfits, const char *root, const char *character,
              const char *outfit, uint32_t set);
/* ICB 0x4086b0, ED 0x407850: _vox_image::Init_anim. Names a generic animation's files
 * and checks that its .rab is in the cluster. */
int vox_init_anim(VoxImage *v, uint32_t type);
/* Is the animation there? Looks it up the first time (the engine's
 * "if (anim_table[type] == -1) Init_anim(type)"). */
int vox_has(VoxImage *v, uint32_t type);
/* ICB 0x408800, ED 0x4079a0: _vox_image::Init_custom_animation. The custom animation
 * comes from the custom set when the character uses one, otherwise from
 * the weapon set; custom names the set (mega +884). */
void vox_init_custom(VoxImage *v, const char *anim, const char *custom, int use_custom);
/* ICB 0x408a70: copies the custom animation into its kept slot. */
void vox_keep_custom(VoxImage *v);
/* The animation's .raj (the resource manager's Res_open), or NULL. */
const uint8_t *vox_raj(const VoxImage *v, uint32_t type, uint32_t *size);
/* How many frames that file has; 0 if it is not there. */
uint32_t vox_frames(const VoxImage *v, uint32_t type);
/* A file of the outfit cluster by name, or NULL. */
const uint8_t *vox_file(const VoxImage *v, const char *name, uint32_t *size);
/* Frees the outfit clusters. */
void vox_outfits_free(VoxOutfits *o);

#endif
