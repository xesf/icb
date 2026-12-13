/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Camera files: loading a small hand-made one, and the projections. */
#include "../src/game/session.h"
#include "../src/core/hash.h"
#include "../src/core/random.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static Session s;
static uint8_t file[0x64 + 204];

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24);
}

static void putf(uint8_t *p, float f)
{
    uint32_t u;

    memcpy(&u, &f, 4);
    put32(p, u);
}

/* A cluster with one set: a camera at x 100 looking along z, two props
 * and weather of kind 2. */
static void make_file(void)
{
    static const float axes[9] = { 1, 0, 0, 0, -1, 0, 0, 0, -1 };
    uint8_t *set = file + 0x64, *cam = set + 24, *props = set + 80, *bg = set + 168;
    int i;

    memcpy(file, "CLU", 4);
    put32(file + 4, 2);
    put32(file + 8, 0x64);
    put32(file + 12, 1);
    put32(file + 0x54 + 4, 204);
    put32(file + 0x54 + 8, 0x64);
    put32(file + 0x54 + 12, hash_string("p.rcvf"));
    memcpy(set, "mint", 4);
    put32(set + 4, 24);
    put32(set + 12, 80);
    put32(set + 20, 168);
    put32(cam, (uint32_t)-320);
    putf(cam + 4, 100.0f);
    for (i = 0; i < 9; i++)
        putf(cam + 16 + 4 * i, axes[i]);
    putf(cam + 52, -250.0f);
    memcpy(props, "Prop", 4);
    put32(props + 4, 3);
    put32(props + 12, 2);
    put32(props + 16, 24);
    put32(props + 20, 56);
    strcpy((char *)props + 24, "door_a");
    strcpy((char *)props + 56, "lamp");
    put32(bg, 7);
    put32(bg + 8, 12);
    put32(bg + 12, 2);
    put32(bg + 16, 300);
}

int main(void)
{
    const CameraSet *c = &s.cameras.set;
    FILE *f;
    float film[3];
    int i, next;

    make_file();
    f = fopen("camtest.cam", "wb");
    CHECK(f != NULL && fwrite(file, 1, sizeof(file), f) == sizeof(file));
    if (f)
        fclose(f);
    strcpy(s.dir, ".");

    /* What the generator gives after the weather's 257 x 6 draws. */
    msvc_srand(1);
    for (i = 0; i < 257 * 6; i++)
        msvc_rand();
    next = msvc_rand();
    msvc_srand(1);

    CHECK(camera_set_load(&s, "test\\pc\\camera", "CAMTEST") == 1);
    CHECK(c->loaded && c->focal == 1000 && c->facing == 0);
    CHECK(c->m[0] == 4096 && c->m[4] == 4096 && c->m[8] == 16384 && c->m[1] == 0 && c->m[6] == 0);
    CHECK(c->t[0] == -100 && c->t[1] == 0 && c->t[2] == 0);
    CHECK(c->prop_count == 2 && camera_set_has_prop(c, "lamp") && camera_set_has_prop(c, "door_a"));
    CHECK(!camera_set_has_prop(c, "door"));
    CHECK(c->weather.type == 2 && c->weather.count == 256);
    CHECK(msvc_rand() == next);

    /* 2000 right of the camera, 4000 ahead: 1000 * 2000 / 16000. */
    {
        float p[3] = { 2100.0f, 0.0f, 4000.0f };

        CHECK(camera_world_to_film(c, p, film) == 1);
        CHECK(film[0] == 125.0f && film[1] == 0.0f && film[2] == -4000.0f);
        p[0] = 6100.0f;   /* 375: off the right edge */
        CHECK(camera_world_to_film(c, p, film) == 0);
    }
    {
        static const int16_t upright[3] = { 0, 0, 0 };
        int32_t ahead[3] = { 100, 0, 4000 }, behind[3] = { 100, 0, -1000 }, far[3] = { 100, 0, 9000 };

        CHECK(camera_box_off_screen(c, ahead, upright) == 0);
        CHECK(camera_box_off_screen(c, behind, upright) == 1);
        CHECK(camera_box_off_screen(c, far, upright) == 1);   /* depth 8900 and more */
    }

    CHECK(camera_set_load(&s, "x", "missing") == 0 && !c->loaded);
    camera_set_free(&s.cameras.set);
    remove("camtest.cam");
    if (failures == 0)
        printf("camera: all passed\n");
    return failures != 0;
}
