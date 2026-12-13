/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * camera.h
 *
 * Cameras, as far as the logic sees them. Each floor of pxwgfloors names
 * the camera that shows it; floors with the same camera form one view.
 * The camera director picks the current camera from where the player
 * stands, and the logic asks whether an object is in that view: guards
 * off camera sleep, characters coming into view get "on_floor". The
 * pictures themselves are not drawn. See docs/engine/camera.md.
 */
#ifndef ICB_GAME_CAMERA_H
#define ICB_GAME_CAMERA_H

#include <stdint.h>

#include "../core/linked.h"

#define CAMERA_MAX       64
#define CAMERA_LINK_MAX  12
#define CAMERA_NONE      (-2)   /* a floor without a camera; no camera yet */
#define WALKAREA_MAX     32

/* A "walkarea": a polygon on the ground with its own camera, used instead
 * of the floor's camera while the player stands in it. */
typedef struct {
    const uint8_t *rec;        /* the record in the walkarea file */
    const char    *name;       /* +32: the camera's short name */
    int32_t        x, y, z;    /* +40: corner of the bounding box */
    int32_t        w, d;       /* +52: its size along x and z */
    uint32_t       points;     /* +60 */
    const char    *path;       /* after the points: the camera file path */
} Walkarea;

typedef struct {
    /* Built by ICB 0x40db80 from the floors (session +20484..). */
    uint32_t     count;
    const char  *path[CAMERA_MAX];    /* +20488 */
    const char  *name[CAMERA_MAX];    /* +20744 */
    int32_t      of_floor[48];        /* +21000: camera of each floor */
    /* +21192: per camera, floors shown with it as well
     * (fn_floor_and_floor_camera_linked). */
    uint32_t     link_count[48];
    int32_t      link[48][CAMERA_LINK_MAX];

    Linked       walk_file;
    uint32_t     walkarea_count;      /* +135664 */
    Walkarea     walkarea[WALKAREA_MAX];

    /* The director (ICB 0x40ded0). */
    int32_t      current;             /* +20204: the camera in view */
    int32_t      current_floor;       /* +20208: the floor that chose it */
    uint32_t     walkarea_in;         /* +20212 */
    float        saved[3];            /* +20216: where the player was */
    uint8_t      manual;              /* +135800: fn_switch_to_manual_camera */
    uint8_t      held;                /* +135801: by the player's own modes */
    uint8_t      in_walkarea;         /* +135802 */
    uint8_t      walkarea_settle;     /* +135803: 30 units to move first */
    uint8_t      floor_settle;        /* +135804: the same, after a walkarea */
    int32_t      player_floor;        /* ICB 0x4cc480, a global */
    const char  *shown_path;          /* what the renderer would load */
    const char  *shown_name;
    uint32_t     changes;
} Cameras;

struct Session;

/* ICB 0x40db80 */
void cameras_build(struct Session *s);
/* Loads the walkarea file (part of ICB 0x468e20); data may be NULL. */
void cameras_load_walkareas(Cameras *c, const uint8_t *data, uint32_t size);
/* ICB 0x40de10: no camera; the director picks one at the next frame. */
void cameras_reset(Cameras *c);
/* ICB 0x40ded0: returns 1 when the camera changed (the original then
 * runs another logic cycle at once). */
int  cameras_direct(struct Session *s);
/* Is the floor in the view of camera cam: its own floors and those
 * linked to it? */
int  cameras_shows_floor(const Cameras *c, int32_t cam, int32_t floor);
int32_t cameras_of_floor(const Cameras *c, int32_t floor);
/* ICB 0x40da90 */
int  cameras_link(Cameras *c, int32_t floor_a, int32_t floor_b);
/* ICB 0x40dd40: is the object in the current camera's view? */
int  cameras_object_in_view(struct Session *s, uint32_t id);

#endif
