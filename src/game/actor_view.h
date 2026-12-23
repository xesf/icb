/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * actor_view.h
 *
 * A character alone on the screen, doing an animation: in the character
 * profiles and on the controls page (the original's actor_view_pc.cpp,
 * ICB 0x406420 to 0x406a10, ED 0x405540 to 0x405b50). See
 * docs/engine/menus.md.
 */
#ifndef ICB_GAME_ACTOR_VIEW_H
#define ICB_GAME_ACTOR_VIEW_H

#include "vox.h"

typedef struct {
    int        open;
    VoxOutfits outfits;
    VoxImage   vox;
    char       set[24], anim[48];   /* 0x4cc454, 0x4cc440 */
    int32_t    offset[3];           /* 0x4cc260: moves it on the screen */
    int32_t    frame;               /* 0x4cc258 */
    int32_t    loops;               /* 0x4cc250: times more */
    int        back;                /* 0x4ab204: 2 forwards, 1 backwards */
    int32_t    strips;              /* 0x4cc45c */
    /* A lamp that goes round and up and down, and changes colour. */
    int32_t    angle, height, colour[3];
    uint8_t    rises, grows[3];
    uint8_t    outline, outline_colour[3];   /* 0x922320, 0x4b56c0: drawn as lines */
} ActorView;

/* 0x406420: 0 if there is no such character or outfit. */
int  actor_view_open(ActorView *v, int ed, const char *root, const char *character, const char *outfit,
                     const char *anim, const int32_t offset[3]);
void actor_view_close(ActorView *v);
/* 0x406550: another animation, of the set (NULL: "unarmed"). */
void actor_view_play(ActorView *v, const char *set, const char *anim, int forwards, int loops);
/* 0x406640: a frame on; 1 when the animation has ended (and it starts
 * again). */
int  actor_view_step(ActorView *v);
void actor_view_draw(const ActorView *v, uint32_t *screen);

#endif
