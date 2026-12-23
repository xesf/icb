/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * raster.h
 *
 * The polygon fillers of the original's graphics library (gfxlib.dll,
 * the same file in both games): flat and Gouraud-shaded polygons, plain
 * or textured, into a 32-bit screen and a 16-bit depth buffer. See
 * docs/engine/render.md.
 */
#ifndef ICB_GFX_RASTER_H
#define ICB_GFX_RASTER_H

#include <stdint.h>

#define TEXTURE_LEVELS 9

/* A registered texture: 256 colours and up to 9 mip levels of 8-bit
 * pixels, each half the size of the one before. */
typedef struct {
    uint32_t       palette[256];   /* 0x00RRGGBB */
    int            width, height;
    int            levels;
    int            holes;          /* El Dorado: the first colour is not drawn */
    const uint8_t *level[TEXTURE_LEVELS];
} RasterTexture;

/* A screen vertex: x and y in 16.16 pixels from the screen's top left,
 * u and v in 16.16 texels, colour 0x00RRGGBB (128 = 1.0 when textured). */
typedef struct {
    int32_t  x, y;
    int32_t  u, v;
    uint32_t colour;
} RasterVertex;

typedef struct {
    uint32_t *pixels;   /* 0x00RRGGBB; the top byte is a blend mode */
    uint16_t *depth;
    int       width, height;
} RasterTarget;

/* Reads a ".revtex" file (RTX, version 1); the palette comes from
 * palette_file when it is not NULL ("Set_palette"). Returns 0 on bad
 * data. */
int raster_texture(RasterTexture *t, const uint8_t *file, uint32_t size, const uint8_t *palette_file,
                   uint32_t palette_size);

/* ICB 0x437940, ED 0x47f270: what of a triangle is on the screen, into out
 * (room for RASTER_CLIPPED corners); returns how many corners, 0 when it
 * faces away. El Dorado (ed) works a new corner's place out more finely,
 * and its colour, which in In Cold Blood is that of the corner before. */
#define RASTER_CLIPPED 7
int raster_clip(const RasterVertex v[3], int width, int height, int ed, RasterVertex out[RASTER_CLIPPED]);
int raster_faces_away(const RasterVertex *v);

/* gfxlib 0x10002fe0: DrawGouraudTexturedPolygon, and with holes 0x10003b70:
 * DrawGouraudTexturedColourKeyedPolygon. */
void raster_gouraud_textured(const RasterTarget *dst, const RasterVertex *v, int n, const RasterTexture *t,
                             uint16_t z);
/* gfxlib 0x10002720: DrawGouraudUnTexturedPolygon. */
void raster_gouraud(const RasterTarget *dst, const RasterVertex *v, int n, uint16_t z);
/* gfxlib 0x10001000: DrawFlatUnTexturedPolygon, in the first vertex's
 * colour with its top byte (the blend mode). */
void raster_flat(const RasterTarget *dst, const RasterVertex *v, int n, uint16_t z);

/* ICB 0x435d70: a line between two points, its colour going from one's to
 * the other's. */
void raster_line(const RasterTarget *dst, const RasterVertex *a, const RasterVertex *b, uint16_t z);

#endif
