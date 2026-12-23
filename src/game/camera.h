/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * camera.h
 *
 * Cameras, as far as the logic sees them. Each floor of pxwgfloors names
 * the camera that shows it; floors with the same camera form one view.
 * The camera director picks the current camera from where the player
 * stands, and the logic asks whether an object is in that view: guards
 * off camera sleep, characters coming into view get "on_floor". Each
 * camera has a file (<camera>.cam) with its projection and the props it
 * shows; the logic uses those for "is it on screen?" and to wake props.
 * The props' pictures are drawn by gfx/props.c. See docs/engine/camera.md.
 */
#ifndef ICB_GAME_CAMERA_H
#define ICB_GAME_CAMERA_H

#include <stdint.h>

#include "../core/linked.h"

#define CAMERA_MAX       64
#define CAMERA_LINK_MAX  12
#define CAMERA_NONE      (-2)   /* a floor without a camera; no camera yet */
#define WALKAREA_MAX     32

#define CAMERA_SCREEN_W  320   /* half the screen, in pixels */
#define CAMERA_SCREEN_H  240
#define CAMERA_NEAR      100   /* ICB 0x4b5304: film depth (z / 4) */
#define CAMERA_FAR       8000  /* ICB 0x4b5308 */
#define WEATHER_PARTICLES 257

/* The background's weather (ICB 0x46d000), started when the camera file
 * loads; see weather.h. Its random numbers matter to the logic: script
 * random numbers come from the same generator. */
typedef struct {
    int32_t flash;             /* +4672: cycles left of a flash of lightning */
    int32_t type;              /* +4676: 0 none, 1 rain, 2 snow */
    int32_t wind[3];           /* +4680: what every particle moves by */
    int32_t count;             /* +4692: particles drawn, 256 at most */
    int32_t lightning;         /* +4696: there is some */
    /* In a box 640 x 480 x 512 round the middle of the screen. */
    int16_t x[WEATHER_PARTICLES], y[WEATHER_PARTICLES], z[WEATHER_PARTICLES];
    int8_t  dx[WEATHER_PARTICLES], dy[WEATHER_PARTICLES], dz[WEATHER_PARTICLES];
} Weather;

/* The camera file in use: session +125340 in ICB. The file is a cluster
 * holding one "set" item, "p.rcvf". The set starts with "mint" ("pint" in
 * some El Dorado files), then offsets from the set's start:
 *   +4  the camera: u32, float position[3], float axes[9], float zoom
 *   +8  "RLP": the lights
 *   +12 "Prop", version 3: the props drawn into this camera's picture
 *   +16 "Layr": the picture's depth layers
 *   +20 the background, version 7: +4 the picture, +8 the weather
 * See docs/formats/cam.md. */
typedef struct {
    uint8_t       *file;
    const uint8_t *set;
    uint32_t       set_size;
    char           path[1024];     /* +524 (260 there): the file the set came from */
    uint8_t        loaded;         /* +4700 (session +130040) */
    /* +4712: world to camera, 4096 = 1. The rows are the camera's x, y
     * (pointing down the screen, so negated) and z axes; the z row is
     * four times larger, so depths are in quarter units. */
    int16_t        m[9];
    int32_t        t[3];           /* +4732: the camera's position, rotated */
    int32_t        facing;         /* +4744: its pan, 4096 a turn */
    uint16_t       focal;          /* +4748: four times the file's zoom */
    const uint8_t *picture;        /* the background picture (backdrop.md) */
    uint32_t       picture_size;
    const uint8_t *props;          /* the "Prop" section */
    uint32_t       props_size;     /* from there to the end of the set */
    uint32_t       prop_count;
    Weather        weather;
} CameraSet;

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
    uint8_t      in_walkarea;         /* +135802 */
    uint8_t      walkarea_settle;     /* +135803: 30 units to move first */
    uint8_t      floor_settle;        /* +135804: the same, after a walkarea */
    int32_t      player_floor;        /* ICB 0x4cc480, a global */
    const char  *shown_path;          /* what the renderer would load */
    const char  *shown_name;
    uint32_t     changes;
    CameraSet    set;                 /* +125340: the shown camera's file */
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

/* ICB 0x469780: loads the camera's file and finds which props it shows.
 * Returns 0 if the file cannot be read (the original stops there). */
int  camera_set_load(struct Session *s, const char *path, const char *name);
/* Reads a camera file into an empty CameraSet (camera_set_free first). */
int  camera_set_read(CameraSet *c, const char *path);
void camera_set_free(CameraSet *c);
/* ICB 0x46ba20: does the camera's picture show the prop? */
int  camera_set_has_prop(const CameraSet *c, const char *name);
/* Shows a camera file ("set\pc\camera") as if camera `current` were in
 * view, until cameras_reset. */
void cameras_show_manual(struct Session *s, const char *camera, int32_t current);
/* ICB 0x4697b0: props in view wake; props held by fn_set_camera_hold
 * sleep out of it. */
void camera_update_props(struct Session *s);
/* ICB 0x46ac30, ED 0x464720: the state a prop is drawn in, by its name:
 * the object's prop state, or 0 for a name with no object. ctx is the
 * Session (the signature of PropStateFn, gfx/props.h). */
uint32_t camera_prop_state(void *ctx, const char *name);
/* ICB 0x446470 (the PSX GTE's world to film): out = screen x, y and
 * depth (negative in front). Returns 1 if x and y are on the screen. */
int  camera_world_to_film(const CameraSet *c, const float pos[3], float out[3]);
/* ICB 0x401000: is a 200 unit box standing at pos, turned by the three
 * angles (4096 a turn), wholly off the screen or out of depth? */
int  camera_box_off_screen(const CameraSet *c, const int32_t pos[3], const int16_t angle[3]);

#endif
