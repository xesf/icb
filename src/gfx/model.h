/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * model.h
 *
 * Characters: their meshes (.rap), the bone rotations of each animation
 * frame (.rab), and drawing them with the original's fixed-point
 * pipeline (4096 = 1). See docs/formats/rap.md, docs/formats/rab.md and
 * docs/engine/render.md.
 */
#ifndef ICB_GFX_MODEL_H
#define ICB_GFX_MODEL_H

#include <stdint.h>

#include "gfx/raster.h"

#define MODEL_BONES    64      /* "ERROR Too many bones %d max %d" */
#define MODEL_VERTICES 1024

/* A frame of a .rab, decoded (ICB 0x482590): a position and the bone a
 * held object hangs from (bones when none), then each bone's rotation,
 * three 10-bit angles (x << 20 | y << 10 | z, 1024 a turn). */
typedef struct {
    int16_t  x, y, z;
    uint16_t parent;
    /* El Dorado (schema 8): how much the body is squashed (below 0) or
     * stretched, 32 a whole height more, and the height of its middle. */
    int16_t  squash, middle;
    uint32_t rot[MODEL_BONES];
    uint8_t  bones;
} RabFrame;

/* The header of a .rap, schema 10 (In Cold Blood; the offsets given) or
 * 11 (El Dorado). */
#define RAP_TYPES 16   /* the eight types, then the same drawn on both sides */
typedef struct {
    const uint8_t *data;
    uint32_t       size;
    uint32_t       shift;          /* +12: coordinates are 1 << shift times finer */
    uint32_t       weight_shift;   /* +20 */
    uint32_t       plain, single, weighted;   /* +24, +28, +32: vertex records */
    uint32_t       single_at, weighted_at;    /* +84, +88 */
    uint32_t       plain_at;       /* 136, or 200 */
    uint32_t       poly_count[RAP_TYPES];  /* +36.. */
    uint32_t       poly_at[RAP_TYPES];     /* +92.. */
    uint32_t       shadow_count;   /* +68 */
    uint32_t       shadow_at;      /* +124 */
    /* Polygons that change (eyelids): their lists' types and counts at
     * strip_at, then the polygons of each of the frames. */
    uint32_t       strip_frames;   /* +70 */
    uint32_t       strip_lists;    /* +72 */
    uint32_t       strip_stride;   /* +76 */
    uint32_t       strip_at;       /* +126 */
    uint16_t       bones;          /* +80 */
    uint32_t       normals_at;     /* +128 */
    uint32_t       bones_at;       /* +132: per bone x, y, z, parent */
} Rap;

/* A matrix with its translation: the original's 52-byte record. */
typedef struct {
    int32_t m[9];
    int32_t t[3];
} Mat;

/* The camera's projection (CameraSet +4712..+4748). */
typedef struct {
    int16_t m[9];
    int32_t t[3];
    int32_t focal;
} Projection;

/* Where a character is drawn: the part of the original's 448-byte actor
 * record that drawing reads (built by ICB 0x474900). */
typedef struct {
    int32_t pos[3];     /* +72: position; y has the ORG marker's height added */
    int16_t m[9];       /* +52: the turn about y */
    int16_t angle[3];   /* +84: (0, pan, 0), 4096 a turn */
    int32_t org_y;      /* +104: the ORG marker's height */
} ActorPlace;

/* The lights, in the form the lighting code reads them (ICB 0x41aaa0):
 * up to three light directions (rows, world space, 4096 = 1), the colour
 * each gives (columns of colour, 4096 = 1) and the ambient colour (256 =
 * 1). */
typedef struct {
    int32_t dir[9];
    int32_t colour[9];
    int32_t ambient[3];
    /* Per light (ICB 0x9223f8, 0x922408): added to the normal's dot
     * product to wrap the light round (our name: wrap), and the most
     * light a face turned away still takes (our name: back). When any is
     * set the lighting is ICB 0x41ac60 instead of 0x41aaa0. */
    int32_t wrap[3];
    int32_t back[3];
} Lights;

/* A character's smoke (mega +1124, our name): 8 puffs from a point
 * in its space, each rising for a while from it (ICB 0x40d800). */
typedef struct {
    int16_t pos[3];    /* +0 */
    int16_t life[8];   /* +8: drawn while above 0, at brightness 2 * life */
    uint8_t dz[8];     /* +24: (signed) out from the point, ahead */
    uint8_t dy[8];     /* +32: (signed) up */
    uint8_t size[8];   /* +40: (signed) */
    uint8_t done[8];   /* +48: has had its turn */
    int16_t floor;     /* +56: a puff starts again below this life; -64 */
    uint8_t mode;      /* +58: 0 none, 1 steady (4 puffs), 2 one breath (8) */
    uint8_t finished;  /* +59 */
} Smoke;

/* A bone the engine turns on top of the animation (20 bytes in the
 * original): its angles go to a target, at most speed a cycle, 4096 a
 * turn. */
typedef struct {
    int16_t bone;    /* +0: -1 none */
    int16_t speed;   /* +2 */
    int16_t at[3];   /* +4: x, y, z now, added to the animation's */
    int16_t to[3];   /* +12 */
} BoneTurn;

/* Neck, jaw, look and El Dorado's eyebrows, right and left; In Cold Blood's
 * player has a fourth, a hit's recoil. */
#define MODEL_TURNS 5

#define MODEL_STRIP_STILL (-1)   /* the strip's first frame, in black */

/* A primitive waiting in the ordering table. */
typedef struct {
    uint8_t              flat;       /* one colour, the first corner's (0x420aa0) */
    uint8_t              textured;
    uint8_t              lines;      /* only its edges */
    uint8_t              cull;       /* tested at drawing (ICB 0x435280) */
    uint8_t              part;       /* which triangle of a quad */
    uint16_t             z;          /* +6: written to the depth buffer */
    uint32_t             bucket;
    uint32_t             order;
    RasterVertex         v[3];
    const RasterTexture *texture;
} Prim;

#define PRIM_MAX 16384

typedef struct {
    Prim     prim[PRIM_MAX];
    uint32_t count;
    /* The menus' viewer can draw a mesh as lines, in one colour, lit
     * (ICB 0x922320, 0x4b56c0): set before model_draw. */
    uint8_t  fine_clip;     /* clips as El Dorado does (raster_clip) */
    uint8_t  outline;
    uint8_t  outline_colour[3];
    /* The nearest and farthest depth of a frame (/ 4), and how much coarser
     * than that the buckets of the next are. */
    int32_t  nearest, farthest;
    uint8_t  coarse;
} PrimList;

int  rab_frame(const uint8_t *rab, uint32_t size, uint32_t frame, RabFrame *out);
/* The number of frames of a .rab, or 0. */
uint32_t rab_frames(const uint8_t *rab, uint32_t size);
int  rap_read(Rap *r, const uint8_t *data, uint32_t size);

/* ICB 0x474900 (part): a character's place from its position, its pan
 * and the pan of the frame's ORG marker (both in turns). */
void model_place(ActorPlace *a, const float pos[3], int32_t org_y, float pan, float anim_pan);

/* ICB 0x402a10 and 0x405350: puts a character's polygons into the list,
 * and those of what it holds (held, NULL if nothing). strip_frame counts
 * the cycles, for the polygons that change, or MODEL_STRIP_STILL. */
void model_draw(PrimList *out, const Rap *mesh, const Rap *held, const RabFrame *frame, const BoneTurn turn[MODEL_TURNS], const ActorPlace *a,
                const Projection *p, const Lights *lights, const RasterTexture *texture, int32_t strip_frame);

/* ICB 0x46ead0: puts a character's shadow into the list: the shadow
 * mesh (mesh_shadow.rap) on the bones of its mesh, cast along light
 * (4096 = 1) onto the plane y = floor_y, in colour (0xTTRRGGBB, the top
 * byte the blend mode). */
void model_shadow(PrimList *out, const Rap *mesh, const Rap *shadow, const RabFrame *frame, const BoneTurn turn[MODEL_TURNS],
                  const ActorPlace *a, const Projection *p, const int32_t light[3], uint32_t colour, int32_t floor_y);

/* ICB 0x4022b0: the muzzle flash at at (the character's space). */
void model_flash(PrimList *out, const ActorPlace *a, const Projection *p, const int16_t at[3]);
/* ICB 0x401e00: a spent case at at, of brightness 0..200. */
void model_case(PrimList *out, const ActorPlace *a, const Projection *p, const int16_t at[3], uint32_t brightness);

/* ICB 0x401ba0: the smoke's puffs, each with jitter (8 values,
 * -2..2) on its corners. */
void model_smoke(PrimList *out, const ActorPlace *a, const Projection *p, const Smoke *smoke, const int32_t jitter[8]);

/* ICB 0x435200, ED 0x47ca10: starts a frame. Its buckets are as coarse as the
 * depths of the frame before need them, which in El Dorado is soon. */
void prims_begin(PrimList *l, int ed);
/* ICB 0x4351a0: draws the list, far to near, and empties it. */
void prims_draw(PrimList *l, const RasterTarget *dst);

#endif
