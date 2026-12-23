/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * session.c
 *
 * Object set-up and the per-cycle script logic of a game session, the
 * same in both games (addresses are ICB; see decomp/functions for ED).
 *
 * An object's logic has two levels. Level 0 runs its LogicContext script,
 * which only chooses; level 1 runs the chosen script. Each level keeps its
 * own resume position. When the level-1 script ends, the logic drops to
 * level 0 and the context chooses again. A context switches the level-1
 * script only when it chooses a different script, so a running script is
 * not restarted by being chosen again.
 */
#include "session.h"
#include "weather.h"
#include "footstep.h"
#include "look.h"
#include "motion.h"
#include "custom.h"
#include "../core/clu.h"
#include "../core/files.h"
#include "../core/hash.h"
#include "../core/random.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define ONE_CYCLE_LIMIT 1000

static void vm_error(void *ctx, const char *object, const char *message)
{
    Session *s = ctx;

    (void)s;
    fprintf(stderr, "script error in %s: %s\n", object, message);
}

static void world_error(void *user, const char *message)
{
    Session *s = user;

    if (s->count && s->logic[s->cur_id].off_floor_reported)
        return;
    if (s->count)
        s->logic[s->cur_id].off_floor_reported = 1;
    fprintf(stderr, "%s: %s\n", s->count ? object_name(&s->obj[s->cur_id]) : "session", message);
}

static void event_error(void *user, const char *message)
{
    (void)user;
    fprintf(stderr, "event manager: %s\n", message);
}

static int32_t vm_global_get(void *ctx, uint32_t hash)
{
    return globals_get(&((Session *)ctx)->game->globals, hash, NULL, 1);
}

static void vm_global_set(void *ctx, uint32_t hash, int32_t value)
{
    globals_set(&((Session *)ctx)->game->globals, hash, value);
}

/* The virtual_script token calls one of two opcode functions of the
 * session: ICB 0x441870 (variant 0) or 0x45b910 (variant 1). */
static void vm_virtual_script(void *ctx, uint32_t hash, int variant)
{
    Session *s = ctx;

    if (variant)
        session_start_player_interaction(s, hash);
    else
        session_context_chosen_logic(s, hash);
}

static void vm_on_call(void *ctx, int fn, int argc, const ScriptValue *params)
{
    Session *s = ctx;

    if (s->trace)
        s->trace(s, fn, argc, params);
}

static void vm_on_return(void *ctx, int fn, int rc, ScriptValue result, int has_result)
{
    Session *s = ctx;

    if (s->trace_return)
        s->trace_return(s, fn, rc, result, has_result);
}

static uint8_t *load(FILE *f, const Clu *clu, const char *name, uint32_t *size)
{
    const CluEntry *e = clu_find(clu, hash_string(name));
    uint8_t *buf;

    if (e == NULL || (buf = calloc(1, (size_t)e->size + 4)) == NULL)   /* 4: script_run looks for a header */
        return NULL;
    if (fseek(f, (long)e->offset, SEEK_SET) != 0 || fread(buf, 1, e->size, f) != e->size) {
        free(buf);
        return NULL;
    }
    *size = e->size;
    return buf;
}

/* Loads the objects and scripts of a session cluster (<session>.sex).
 * Returns 0 on success. */
int session_open(Session *s, GameState *game, const char *cluster_path)
{
    FILE *f = file_open(cluster_path);
    Clu clu;
    ScriptHost host;
    uint32_t i, world_size[2] = { 0, 0 };

    memset(s, 0, sizeof(*s));
    s->glow.actors_on = s->glow.props_on = 1;
    s->glow.actor = s->glow.prop = -1;
    s->game = game;
    remora_reset(&s->remora);   /* ICB 0x45e9f0, from 0x468e20 */
    camera_set_free(&s->cameras.set);
    /* The camera files are in a folder named as the cluster. */
    snprintf(s->dir, sizeof(s->dir), "%s", cluster_path);
    {
        char *dot = strrchr(s->dir, '.');

        if (dot != NULL && strpbrk(dot, "/\\") == NULL)
            *dot = '\0';
    }
    /* The game folder: <root>/m/<mission>/<session>. */
    snprintf(s->root, sizeof(s->root), "%s", s->dir);
    for (i = 0; i < 3; i++) {
        char *slash = strrchr(s->root, '/');

        if (slash == NULL) {
            snprintf(s->root, sizeof(s->root), ".");
            break;
        }
        *slash = '\0';
    }
    if (f == NULL)
        return 1;
    if (clu_read(&clu, f) != CLU_OK) {
        fclose(f);
        return 2;
    }
    s->objects_data = load(f, &clu, "objects", &s->objects_size);
    s->scripts_data = load(f, &clu, "scripts", &s->scripts_size);
    {
        uint32_t size = 0;

        s->text_data = load(f, &clu, "text", &size);
        if (s->text_data == NULL || linked_parse(&s->text, s->text_data, size) != LINKED_OK)
            memset(&s->text, 0, sizeof(s->text));
    }
    speech_reset(s);
    {
        static const char *const world[10] = { "markers",         "pxwgfloors",  "pxwgfeatures",    "pxwgpropanims",
                                               "pxwgbarrierlist", "pxwgrouting", "pxwglineofsight", "walkarea",
                                               "m_sfxlist",       "s_sfxlist" };
        uint32_t wsize[10] = { 0 };

        for (i = 0; i < 10; i++)
            s->world_data[i] = load(f, &clu, world[i], &wsize[i]);
        s->floors.error = world_error;
        s->floors.user = s;
        /* ICB 0x469e20 sets these up before the objects. A session
         * without them still runs; its objects just have nowhere to be. */
        if (s->world_data[0])
            markers_load(&s->markers, s->world_data[0], wsize[0]);
        if (s->world_data[1])
            floors_init(&s->floors, s->world_data[1], wsize[1]);
        if (s->world_data[2] == NULL || linked_parse(&s->features, s->world_data[2], wsize[2]) != LINKED_OK)
            memset(&s->features, 0, sizeof(s->features));
        if (s->world_data[3] == NULL || linked_parse(&s->prop_anims, s->world_data[3], wsize[3]) != LINKED_OK)
            memset(&s->prop_anims, 0, sizeof(s->prop_anims));
        los_map_load(&s->los, s->world_data[6], wsize[6]);
        for (i = 0; i < 2; i++)
            if (s->world_data[8 + i] == NULL || linked_parse(&s->sfx[i], s->world_data[8 + i], wsize[8 + i]) != LINKED_OK)
                memset(&s->sfx[i], 0, sizeof(s->sfx[i]));
        /* ICB 0x468e20, the session's constructor: walkareas, no camera
         * yet, and the first-cycle flag. */
        cameras_load_walkareas(&s->cameras, s->world_data[7], wsize[7]);
        cameras_reset(&s->cameras);
        s->first_cycle = 1;
        world_size[0] = wsize[4];
        world_size[1] = wsize[5];
    }
    clu_free(&clu);
    fclose(f);
    if (s->objects_data == NULL || s->scripts_data == NULL ||
        linked_parse(&s->objects, s->objects_data, s->objects_size) != LINKED_OK ||
        linked_parse(&s->scripts, s->scripts_data, s->scripts_size) != LINKED_OK) {
        session_close(s);
        return 3;
    }
    s->count = s->objects.count;
    s->logic = calloc(s->count ? s->count : 1, sizeof(*s->logic));
    s->obj = calloc(s->count ? s->count : 1, sizeof(*s->obj));
    s->prop_state = calloc(s->count ? s->count : 1, sizeof(*s->prop_state));
    if (s->logic == NULL || s->obj == NULL || s->prop_state == NULL) {
        session_close(s);
        return 4;
    }
    /* ICB 0x40a520, after the floors: barriers. */
    barriers_init(&s->barriers, s->world_data[4], world_size[0], s->world_data[5], world_size[1], &s->objects,
                  &s->prop_anims);
    cameras_build(s);   /* ICB 0x40db80, after the markers */
    for (i = 0; i < s->count; i++) {
        s->obj[i].data = (uint8_t *)linked_item(&s->objects, i, &s->obj[i].size);
        s->logic[i].look_height = -1;
        s->logic[i].far_mode = 5;   /* ICB 0x441360; the rest starts at 0 */
        s->logic[i].conversation = SPEECH_NO_CONVERSATION;
        s->logic[i].interact_dist2 = 250000.0f;   /* ED 0x445a00: 500 squared */
    }

    /* ICB 0x469e20 (pre-initialise): fresh logic records, then the event
     * manager with every object running. */
    {
        const char *names[EVENT_MAX_OBJECTS];
        uint8_t running[EVENT_MAX_OBJECTS];
        uint32_t n = s->count < EVENT_MAX_OBJECTS ? s->count : EVENT_MAX_OBJECTS;

        for (i = 0; i < n; i++) {
            names[i] = object_name(&s->obj[i]);
            running[i] = s->logic[i].status != OBJ_STATUS_HELD;
        }
        game->events.error = event_error;
        game->events.user = s;
        sight_init(&s->sight, s->count);   /* ICB 0x4400a0, from 0x4216a0 */
        hearing_reset(&game->hearing, game->el_dorado);   /* ICB 0x4715a0 */
        events_init(&game->events, s->count, names, running);
    }

    memset(&host, 0, sizeof(host));
    host.fns = game->fns;
    host.fn_count = game->fn_count;
    host.ctx = s;
    host.global_get = vm_global_get;
    host.global_set = vm_global_set;
    host.virtual_script = vm_virtual_script;
    host.error = vm_error;
    host.on_call = vm_on_call;
    host.on_return = vm_on_return;
    script_vm_init(&s->vm, &host);
    s->vm.stop_runaway = 1;
    s->player_id = s->chi_id = s->player.target = -1;
    s->chi.mode = CHI_STOPPED;   /* ICB 0x468e20, ED 0x462c20 */
    return 0;
}

void session_close(Session *s)
{
    uint32_t i;

    if (s->game)
        sound_stop_all(&s->game->sound);   /* ICB 0x4696f0 */
    camera_set_free(&s->cameras.set);
    free(s->objects_data);
    free(s->scripts_data);
    free(s->text_data);
    vox_outfits_free(&s->outfits);
    for (i = 0; i < 10; i++)
        free(s->world_data[i]);
    free(s->prop_state);
    free(s->logic);
    free(s->obj);
    memset(s, 0, sizeof(*s));
}

/* A script of the session by hash, or NULL. */
const uint8_t *session_script(const Session *s, uint32_t hash)
{
    int32_t i = linked_find_hash(&s->scripts, hash);

    return i < 0 ? NULL : linked_item(&s->scripts, (uint32_t)i, NULL);
}

static int run(Session *s, const uint8_t **pc, ScriptObject *obj)
{
    if (*pc == NULL)
        return SCRIPT_FINISHED;
    return script_run(&s->vm, pc, obj, NULL, 0);
}

/* ICB 0x441a00: Shut_down_object. The object stops running: its events
 * are dropped (not yet) and it is held from now on. */
void session_shut_down_object(Session *s, const char *why)
{
    events_shut_down_object(&s->game->events, s->cur_id);
    s->logic[s->cur_id].status = OBJ_STATUS_HELD;
    s->prop_state[s->cur_id] = 0;
    if (s->trace == NULL)
        fprintf(stderr, "object %s [%u] shut down %s\n", object_name(&s->obj[s->cur_id]), s->cur_id, why);
}

/* ICB 0x4417b0: Context_check, through fn_context_chosen_logic
 * (ICB 0x441890). Returns 2, which makes the caller stop its script. */
int session_context_chosen_logic(Session *s, uint32_t script_hash)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    const uint8_t *script = session_script(s, script_hash);

    if (L->chosen != script) {
        L->pc[1] = script;
        L->chosen = script;
        L->level = 1;
        L->looping = 0;
        L->loop_counter = 0;
    }
    return 2;
}

/* ICB 0x45c210: fn_start_player_interaction. The interacting character's
 * logic runs the chosen script of the object it uses, always from the
 * start. The target id is set by whoever began the interaction (ICB
 * 0x45c2a0, not yet reversed). */
int session_start_player_interaction(Session *s, uint32_t script_hash)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    const uint8_t *script = session_script(s, script_hash);

    if (L->mega)
        L->mega->interacting = 1;
    L->pc[1] = script;
    L->chosen = script;
    L->level = 1;
    L->looping = 0;
    return 2;
}

void session_run_interact(Session *s, uint32_t id)
{
    const uint8_t *script = object_script_count(&s->obj[id]) > OBJ_SCRIPT_INTERACT_CONTEXT
                                ? session_script(s, object_script_hash(&s->obj[id], OBJ_SCRIPT_INTERACT_CONTEXT))
                                : NULL;
    Mega *m = s->logic[s->cur_id].mega;

    if (script == NULL) {
        fprintf(stderr, "Object [%s] has no interact script\n", object_name(&s->obj[id]));
        return;
    }
    if (m)
        m->interact_target = id;
    run(s, &script, &s->obj[id]);
}

static const uint8_t *named_script(Session *s, uint32_t id, const char *name)
{
    int32_t i = object_script_find(&s->obj[id], hash_string(name));

    return i < 0 ? NULL : session_script(s, object_script_hash(&s->obj[id], (uint32_t)i));
}

int session_start_interaction(Session *s, const char *script, uint32_t id)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    const uint8_t *pc = named_script(s, id, script);

    if (pc == NULL || L->mega == NULL)
        return 0;
    L->mega->interact_target = id;
    L->mega->interacting = 1;
    L->pc[1] = pc;
    L->chosen = pc;
    L->level = 1;
    L->looping = 0;
    return 1;
}

int session_call_socket(Session *s, uint32_t id, const char *script, int32_t *result)
{
    const uint8_t *pc = named_script(s, id, script);

    *result = 0;
    if (pc == NULL)
        return 0;
    s->socket_id = (int32_t)id;
    script_run(&s->vm, &pc, &s->obj[id], result, 0);
    return 1;
}

/* The LogicContext script of the current object, from the start. */
static const uint8_t *logic_context(Session *s)
{
    const ScriptObject *obj = &s->obj[s->cur_id];

    return session_script(s, object_script_hash(obj, OBJ_SCRIPT_LOGIC_CONTEXT));
}

/* ICB 0x46a980: before the logic runs, an object with something new for
 * it (a request, an event, a sound it heard) re-runs its context, so it
 * can switch script at once. Objects in a conversation (speech states 1
 * and 2) are left alone. */
static void pre_logic(Session *s)
{
    ObjectLogic *L = &s->logic[s->cur_id];

    if (L->speech_state == 1 || L->speech_state == 2)
        return;
    if (L->speech_state == 3) {
        /* Leaving a conversation drops what was posted meanwhile. */
        events_clear_all(&s->game->events, s->cur_id);
        L->speech_state = 0;
        return;
    }
    if (L->context_request || events_has_pending(&s->game->events, s->cur_id) ||
        hearing_heard_something(&s->game->hearing, (int32_t)s->cur_id)) {
        if (L->image_type == 1 && L->mega && L->mega->interacting)
            return;
        L->pc[0] = logic_context(s);
        run(s, &L->pc[0], &s->obj[s->cur_id]);
        L->context_request = 0;
    }
}

/* ICB 0x46aad0: One_logic_cycle. */
static void one_logic_cycle(Session *s)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    int r, n = 0;

    do {
        ScriptObject *obj = &s->obj[s->cur_id];

        /* A character using an object runs that object's script, on that
         * object's variables. */
        if (L->image_type == 1 && L->mega && L->mega->interacting && L->mega->interact_target < s->count)
            obj = &s->obj[L->mega->interact_target];
        r = run(s, &L->pc[L->level], obj);
        if (r == SCRIPT_FINISHED) {
            if (L->level) {
                L->level--;
                if (L->image_type == 1 && L->mega) {
                    L->mega->interact_target = 0;
                    L->mega->interacting = 0;
                    L->looping = L->saved_looping;
                }
            }
            if (L->level == 0) {
                L->chosen = NULL;
                L->pc[0] = logic_context(s);
                run(s, &L->pc[0], &s->obj[s->cur_id]);
                if (L->level == 0) {
                    session_shut_down_object(s, "by One_logic_cycle - logic context failed to choose");
                    r = SCRIPT_PAUSED;
                }
            }
        }
        if (++n == ONE_CYCLE_LIMIT) {
            /* The original reports "in an infinite loop" and goes on. */
            fprintf(stderr, "object %s is in an infinite logic loop\n", object_name(&s->obj[s->cur_id]));
            break;
        }
    } while (r != SCRIPT_PAUSED);
}

/* ICB 0x469890: Initialise_objects. Runs player::globals once per game,
 * then each object's InitScript and optional <name>::local_init, and
 * points the logic at LogicContext. */
void session_init_objects(Session *s)
{
    uint32_t i;
    const uint8_t *pc;

    s->initialising = 1;
    if (!s->game->player_globals_done) {
        int32_t player = linked_find_hash(&s->objects, hash_string("player"));

        pc = session_script(s, hash_string("player::globals"));
        if (player >= 0 && pc != NULL) {
            s->cur_id = (uint32_t)player;
            run(s, &pc, &s->obj[player]);
        }
        s->game->player_globals_done = 1;
    }
    for (i = 0; i < s->count; i++) {
        ObjectLogic *L = &s->logic[i];
        ScriptObject *obj = &s->obj[i];

        s->cur_id = i;
        pc = session_script(s, object_script_hash(obj, OBJ_SCRIPT_INIT));
        if (pc == NULL) {
            session_shut_down_object(s, "by initialise - no init script");
            continue;
        }
        run(s, &pc, obj);
        {
            char name[300];

            snprintf(name, sizeof(name), "%s::local_init", object_name(obj));
            pc = session_script(s, hash_string(name));
            if (pc != NULL)
                run(s, &pc, obj);
        }
        L->level = 0;
        L->pc[0] = logic_context(s);
    }
    /* The end of ICB 0x469890: the list of running characters, then the
     * player. (The original also preloads the player's animations.) */
    s->mega_list_count = 0;
    for (i = 0; i < s->count; i++)
        if (s->logic[i].image_type == 1 && s->logic[i].status != OBJ_STATUS_HELD) {
            if (s->mega_list_count == MEGA_MAX) {
                fprintf(stderr, "more than %d characters\n", MEGA_MAX);
                break;
            }
            s->mega_list[s->mega_list_count++] = (uint8_t)i;
        }
    {
        int32_t p = linked_find_hash(&s->objects, hash_string("player"));

        /* Without one (El Dorado) the player is whoever a script named
         * with fn_set_as_player. */
        if (p >= 0 && s->logic[p].status != OBJ_STATUS_HELD) {
            s->player_id = p;   /* ICB 0x45b0a0 */
            s->player_live = 1;
            player_reset(&s->player);
            /* The original prepares the current character's barriers
             * (taken here to be the player's), then forgets the
             * player's routing box so that its first move looks again. */
            if (s->logic[p].mega) {
                motion_prepare_barriers(s, (uint32_t)p, 1);
                s->logic[p].mega->route.parent = NULL;
            }
        }
    }
    /* No camera yet: every object counts as in view, as the original's
     * ICB 0x469840 makes doors when it wakes them all. Objects in view
     * never go to sleep. */
    for (i = 0; i < s->count; i++)
        s->logic[i].on_camera = 1;
    s->initialising = 0;
}

/* The object part of ICB 0x469fa0 (Process_game_session): every running
 * object in script mode gets its pre-logic and one logic cycle. The other
 * modes, and the character, sound and conversation updates around the
 * loop, are not reversed yet. */
/* ICB 0x46aef0: is the current character on a floor of the player's
 * view? When it comes into view it gets "on_floor" from the player. The
 * view is the camera in use, plus the floors linked to the player's
 * floor's camera. The player itself is skipped. */
static void check_on_floor(Session *s)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    Mega *m = L->mega;
    int in;

    if (s->player_id < 0 || (int32_t)s->cur_id == s->player_id)
        return;
    in = cameras_of_floor(&s->cameras, L->floor) == s->cameras.current ||
         cameras_shows_floor(&s->cameras, cameras_of_floor(&s->cameras, s->logic[s->player_id].floor), L->floor);
    if (!m->on_camera_floor && in)
        events_post_to_object(&s->game->events, "on_floor", (int32_t)s->cur_id, s->player_id);
    m->on_camera_floor = (uint8_t)in;
}

/* How far the current character is from the player in height. */
static double player_height_gap(const Session *s)
{
    const ObjectLogic *L = &s->logic[s->cur_id];

    if (s->player_id < 0 || s->logic[s->player_id].mega == NULL)
        return 0.0;   /* the original logs "no live player" */
    return fabs(L->mega->y - s->logic[s->player_id].mega->y);
}

/* ICB 0x40d8c0: the puffs rise. A steady trail's drift ahead by
 * 0..3 and down by 0..1 and grow by 2, losing 4 of their life; a
 * breath's go 2 ahead and 6 up and grow by 4, losing 2. A puff whose
 * life falls to the floor starts again at 32, unless the breath is
 * finished. A breath is finished when all 8 have started; when all have
 * started again since, it stops. The original clears the "started"
 * marks of puffs 0 and 4..7 only, then. */
static void smoke_cycle(Smoke *k)
{
    int i, started = 0;

    if (!k->mode)
        return;
    for (i = 0; i < 8; i++) {
        if (k->mode == 1) {
            k->dz[i] = (uint8_t)(k->dz[i] + msvc_rand() % 4);
            k->dy[i] = (uint8_t)(k->dy[i] - msvc_rand() % 2);
            k->size[i] = (uint8_t)(k->size[i] + 2);
            k->life[i] = (int16_t)(k->life[i] - 4);
        } else {
            k->dz[i] = (uint8_t)(k->dz[i] + 2);
            k->dy[i] = (uint8_t)(k->dy[i] + 6);
            k->size[i] = (uint8_t)(k->size[i] + 4);
            k->life[i] = (int16_t)(k->life[i] - 2);
        }
        if (k->life[i] <= k->floor) {
            if (!k->finished || k->mode != 2) {
                k->dz[i] = k->dy[i] = 0;
                k->size[i] = k->mode == 1 ? 2 : 4;
                k->life[i] = 32;
            }
            k->done[i] = 1;
        }
        if (k->done[i])
            started++;
    }
    if (k->mode == 2 && started == 8) {
        if (k->finished) {
            k->mode = 0;
        } else {
            k->finished = 1;
            k->done[0] = 0;
            for (i = 4; i < 8; i++)
                k->done[i] = 0;
        }
    }
}

/* ICB 0x40c8d0: the current character's spent case moves out 4 (then
 * less) and falls, dimming; the first time it drops below its floor it
 * bounces with the sound "tinkle" (the object's "tinkle_sfx" variable,
 * or "cartridge_tinkle"), the second time it is gone. */
static void case_cycle(Session *s)
{
    Mega *m = s->logic[s->cur_id].mega;

    if (!m->case_flying)
        return;
    m->case_vy = (int16_t)(m->case_vy - 8);
    m->case_pos[0] = (int16_t)(m->case_pos[0] + m->case_vx);
    m->case_pos[1] = (int16_t)(m->case_pos[1] + m->case_vy);
    if (m->case_bright)
        m->case_bright = (uint8_t)(m->case_bright - 8);
    if (m->case_pos[1] >= -m->case_floor)
        return;
    if (m->case_bounces >= 1) {
        m->case_flying = 0;
        return;
    }
    m->case_pos[1] = (int16_t)-m->case_floor;
    m->case_vy = (int16_t)(m->case_vy / -2);
    m->case_vx = (int16_t)(m->case_vx / 2);
    m->case_bounces++;
    {
        const ScriptObject *obj = &s->obj[s->cur_id];
        int32_t i = object_var_find(obj, "tinkle_sfx");
        const char *sfx = "cartridge_tinkle";

        if (i >= 0) {
            int32_t at = object_var_get(obj, i);

            if (at >= 0 && (uint32_t)at < obj->size && memchr(obj->data + at, 0, obj->size - (uint32_t)at))
                sfx = (const char *)obj->data + at;
        }
        sound_from_object(s, (int32_t)s->cur_id, 0, sfx, "tinkle", NULL, 0, 127);
    }
}

/* ICB 0x46aff0, ED 0x464a60: a character in view that waits (its script
 * counts cycles) standing, out of a conversation, does its "idle" script
 * every 25 cycles, on top of the script it is in. */
static void idle(Session *s)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    const uint8_t *pc;
    Mega *m = L->mega;
    int ed = s->game->el_dorado;

    if ((ed && (int32_t)s->cur_id == s->player_id) || !L->loop_counter || L->anim != (ed ? 6 : 4) ||
        L->conversation != SPEECH_NO_CONVERSATION)
        return;
    if ((ed ? m->weapon == 1 : m->weapon == 2 || m->weapon == 3) || !cameras_object_in_view(s, s->cur_id))
        return;
    m->stood_still++;
    if (m->stood_still <= 24 || L->level != 1)
        return;
    m->stood_still = 0;
    if ((pc = named_script(s, s->cur_id, "idle")) == NULL)
        return;
    L->pc[2] = pc;
    L->level = 2;
    L->saved_looping = L->looping;
    L->looping = 0;
    m->use_custom = 0;
}

/* After its logic, or instead of it while asleep, a running character
 * moves (not yet), finds its floor, checks whether it is in view, and
 * goes to sleep if it is held off camera. Part of ICB 0x469fa0. The
 * original also loads its next animations here (0x408f10); ours are
 * all in memory. */
static void mega_update(Session *s)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    Mega *m = L->mega;

    if (L->image_type != 1 || L->status == OBJ_STATUS_HELD || m == NULL)
        return;
    if (L->mode == LOGIC_MODE_SCRIPT && L->turning)
        route_turn(s);   /* ICB 0x468b80 */
    if (L->mode == LOGIC_MODE_SCRIPT)
        idle(s);
    if (L->mode == LOGIC_MODE_SCRIPT)
        footstep_cycle(s);
    /* ICB 0x442280 (part): in script mode and in view, its own lamp
     * burns a cycle, its spent case flies on and its turned bones move. */
    if (L->mode == LOGIC_MODE_SCRIPT && cameras_object_in_view(s, s->cur_id)) {
        if (m->lamp_cycles > 0)
            m->lamp_cycles--;
        smoke_cycle(&m->smoke);
        case_cycle(s);
        look_cycle(s);
    }
    floors_update(&s->floors, &L->floor, m->x, m->floor_y_set ? m->floor_y : m->y, m->z);
    if (!s->first_cycle)
        check_on_floor(s);
    if (L->far_mode == 2 && !m->on_camera_floor)
        L->mode = LOGIC_MODE_OFF_CAMERA_HOLD;
    if (L->far_mode == 4 && !m->on_camera_floor && (double)m->slice_hold < player_height_gap(s))
        L->mode = LOGIC_MODE_SLICE_HOLD;
}

/* A sleeping character wakes: its pending events go, then its logic. */
static void wake(Session *s)
{
    s->logic[s->cur_id].mode = LOGIC_MODE_SCRIPT;
    events_clear_all(&s->game->events, s->cur_id);
    hearing_clear_heard(&s->game->hearing, (int32_t)s->cur_id);
}

/* ICB 0x469fa0, ED 0x463aa0. */
void session_cycle(Session *s)
{
    uint32_t i;

    sight_cycle(s);   /* ICB 0x440250, first in the cycle */
    hearing_cycle(&s->game->hearing);   /* ICB 0x4716a0 */
    speech_cycle(s);                    /* ICB 0x473640 */
    route_new_cycle(s);                 /* ICB 0x468de0 */
    events_cycle(&s->game->events);
    icon_menu_new_cycle(s);
    for (i = 0; i < s->count; i++) {
        ObjectLogic *L = &s->logic[i];

        if (L->status == OBJ_STATUS_HELD || L->asleep)
            continue;
        s->cur_id = i;
        switch (L->mode) {
        case LOGIC_MODE_SCRIPT:
            pre_logic(s);
            one_logic_cycle(s);
            mega_update(s);
            break;
        case LOGIC_MODE_SLICE_HOLD:
            if (L->mega == NULL)
                break;
            /* Both can happen in one cycle, and the logic then runs twice. */
            if (L->mega->on_camera_floor) {
                wake(s);
                one_logic_cycle(s);
            }
            if ((double)L->mega->slice_hold > player_height_gap(s)) {
                wake(s);
                one_logic_cycle(s);
            }
            mega_update(s);
            break;
        case LOGIC_MODE_OFF_CAMERA_HOLD:
        case LOGIC_MODE_HOLD_4:
            if (L->mega && L->mega->on_camera_floor) {
                wake(s);
                one_logic_cycle(s);
            } else if (s->first_cycle) {
                one_logic_cycle(s);   /* nobody sleeps in the first cycle */
            }
            mega_update(s);
            break;
        case LOGIC_MODE_SIMPLE_ANIMATOR:
        case LOGIC_MODE_BUTTON_DOOR:
        case LOGIC_MODE_AUTO_DOOR:
            custom_logic(s);
            break;
        }
    }
    s->first_cycle = 0;
    s->cycle++;
}

/* ICB 0x431420: the player on a conveyor's area, at its height, moves
 * with it. Once a frame, after the logic. */
static void conveyors_cycle(Session *s)
{
    Mega *m;
    int i;

    if (s->player_id < 0 || (m = s->logic[s->player_id].mega) == NULL)
        return;
    for (i = 0; i < 10; i++) {
        if (s->conveyor[i].used != 1)
            continue;
        if (m->x > s->conveyor[i].x0 && m->y == s->conveyor[i].y && m->x < s->conveyor[i].x1 &&
            m->z > s->conveyor[i].z0 && m->z < s->conveyor[i].z1) {
            m->x += s->conveyor[i].dx;
            m->z += s->conveyor[i].dz;
        }
    }
}

void session_frame(Session *s)
{
    const uint32_t elapsed = hash_string("missionelapsedtime");

    sound_cycle(s);   /* ICB 0x4433b0 */
    player_new_frame(&s->player);
    session_cycle(s);
    if (cameras_direct(s))
        session_cycle(s);
    conveyors_cycle(s);
    globals_set(&s->game->globals, elapsed, globals_get(&s->game->globals, elapsed, "missionelapsedtime", 0) + 1);
    if (!s->remora.up && s->map != MAP_UP) {   /* they are drawn instead of the scene */
        stage_update(s);
        weather_move(s);
    }
    hud_move(s);
    sound_advance(&s->game->sound, FRAME_MS);
}
