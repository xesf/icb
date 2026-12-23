/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * speech.c
 *
 * Conversations. Addresses are In Cold Blood's.
 */
#include "speech.h"
#include "animate.h"

#include <stdio.h>
#include <string.h>

#include "../core/hash.h"
#include "../core/random.h"
#include "motion.h"
#include "player_moves.h"
#include "raj.h"
#include "session.h"

uint8_t speech_default_colour[3] = { 255, 245, 100 };

/* Room for talkers: 3 in ICB, 4 in El Dorado (its conversation is 856
 * bytes). */
static uint32_t talkers_max(const Session *s)
{
    return s->game->el_dorado ? 4 : 3;
}

void speech_reset(Session *s)
{
    memset(&s->speech, 0, sizeof(s->speech));
    s->speech.c.speaker = -1;
    /* ICB 0x468e20 sets the default colour again for each session. */
    speech_default_colour[0] = 255;
    speech_default_colour[1] = 245;
    speech_default_colour[2] = 100;
}

static int is_player(const Session *s, int32_t id)
{
    return s->player_id >= 0 && id == s->player_id;
}

/* ICB 0x474320: End_conversation. Every talker leaves; the player goes
 * back to what it did before. */
void speech_end(Session *s)
{
    Speech *sp = &s->speech;
    uint32_t i;

    sp->active--;
    for (i = 0; i < sp->c.count && i < talkers_max(s); i++) {
        int32_t id = sp->c.talker[i];

        if (id < 0 || (uint32_t)id >= s->count) {
            fprintf(stderr, "End_conversation find illegal id %d - total = %u\n", id, sp->c.count);
            continue;
        }
        if (is_player(s, id) && s->logic[id].conversation != SPEECH_NO_CONVERSATION)
            s->player.state = s->player.previous;   /* ICB 0x457710 */
        s->logic[id].conversation = SPEECH_NO_CONVERSATION;
    }
    sp->keep_text = 0;
    sp->text_shown = 0;   /* "removing text bloc" */
    if (s->dice.up != DICE_UP)
        s->glow.actors_on = 1;
    sp->c.count = 0;
}

/* The player skips a line with interact, after 2 cycles of it. In Cold
 * Blood sees to it in fn_converse, El Dorado in ED 0x46d740. */
static void may_skip(Session *s)
{
    Speech *sp = &s->speech;
    Player *p = &s->player;

    if (++sp->line_cycles <= 2)
        return;
    if ((p->buttons & PLAYER_BUTTON_INTERACT) && !p->latch_interact && sp->c.state == SPEECH_LINE) {
        p->latch_interact = 1;
        sp->c.timer = 0;   /* the voice goes on until the next line */
    } else if (!(p->buttons & PLAYER_BUTTON_INTERACT)) {
        p->latch_interact = 0;
    }
}

void speech_cycle(Session *s)
{
    Speech *sp = &s->speech;
    Conversation *c = &sp->c;
    int32_t scenes;

    if (!sp->active || c->state == SPEECH_WAITING)
        return;
    if (s->game->el_dorado)
        player_read_controls(s);
    if (c->count > c->replies) {
        /* A talker left without a word (killed, or its script moved on). */
        speech_end(s);
        return;
    }
    if (s->game->el_dorado)
        may_skip(s);
    c->replies = 0;
    switch (c->state) {
    case SPEECH_SCRIPT:
        scenes = linked_find_hash(&s->objects, hash_string("scenes"));
        if (scenes < 0) {
            fprintf(stderr, "pxLinked_data_file::Fetch_item_by_name cannot find [scenes]\n");
            speech_end(s);
            return;
        }
        s->cur_id = (uint32_t)scenes;
        if (c->script == NULL ||
            script_run(&s->vm, &c->script, &s->obj[scenes], NULL, 0) == SCRIPT_FINISHED)
            speech_end(s);
        break;
    case SPEECH_SPEAKING:
    case SPEECH_LINE:
        c->state = SPEECH_LINE;
        if (c->timer) {
            c->timer--;
            break;
        }
        c->speaker = -1;
        c->state = SPEECH_SCRIPT;
        if (!sp->keep_text)
            sp->text_shown = 0;
        break;
    default:
        fprintf(stderr, "illegal instruction found in conversation\n");
    }
}

/* ICB 0x472c40: fn_get_speech_status. 1 while a conversation is under
 * way, or while the player is in the remora. (The original also closes
 * the player's icon menu.) El Dorado (0x46c5d0) has no remora. */
int speech_status(Session *s, int32_t *result)
{
    *result = (int32_t)s->speech.active;
    if (!s->game->el_dorado && s->player.state == PLAYER_REMORA)
        *result = 1;
    return SCRIPT_FN_CONTINUE;
}

/* A player who begins to talk puts the icon menu away, and in El Dorado
 * the map. */
static void put_away(Session *s, int32_t id)
{
    if (!is_player(s, id))
        return;
    if (s->game->el_dorado && s->player.state == ED_PLAYER_MAP)
        s->map = MAP_OFF;
    icon_menu_close(&s->game->menu);
}

/* --- gestures (El Dorado) --------------------------------------------
 * A talker who stood when the conversation began gestures while it has
 * nothing to do: after 12 to 71 cycles it goes from standing into one of
 * its mood's three "idle" animations, stays there 12 to 71 cycles, and
 * plays it backwards. In Cold Blood's characters do not. */
#define ED_FIRST_GESTURE 71   /* 0x4b0058: neutral, happy, sad, upset, puzzled, angry; 3 each */
enum { IDLE_BEGIN, IDLE_STAND, IDLE_INTO, IDLE_STAY, IDLE_BACK };

/* A request or an invitation: only someone standing gestures. */
static void idle_begin(Session *s, int32_t id)
{
    ObjectLogic *L = &s->logic[id];

    if (!s->game->el_dorado || L->mega == NULL)
        return;
    L->mega->idle = L->anim == anim_slots(1)->stand;
    if (L->mega->idle)
        L->mega->idle_step = IDLE_BEGIN;
}

/* ED 0x46ce10 (part) */
void speech_idle_start(Session *s, int32_t id)
{
    Mega *m = s->logic[id].mega;

    if (m) {
        m->idle = 1;
        m->idle_step = IDLE_BEGIN;
    }
}

/* ED 0x46d2d0: 1 when it stands; else it is told to hurry back, and 0. */
int speech_idle_settle(Session *s, int32_t id)
{
    Mega *m = s->logic[id].mega;

    if (m == NULL || m->idle_step == IDLE_BEGIN || m->idle_step == IDLE_STAND)
        return 1;
    if (m->idle_wait > 0)
        m->idle_wait = 0;
    return 0;
}

static void idle_wait(Mega *m)
{
    m->idle_wait = msvc_rand() % 60 + 12;
}

/* ED 0x46cf00: a cycle of the current character's gestures. */
static void idle_cycle(Session *s)
{
    ObjectLogic *L = &s->logic[s->cur_id];
    Mega *m = L->mega;
    uint32_t size = 0, frames, was = L->anim_step;
    int32_t mood = m->mood >= 0 && m->mood < 6 ? m->mood : 0, anim;

    switch (m->idle_step) {
    case IDLE_BEGIN:
        idle_wait(m);
        m->idle_pick = msvc_rand() % 3;
        m->idle_step = IDLE_STAND;
        break;
    case IDLE_STAND:
        if (m->idle_wait) {
            m->idle_wait--;
            break;
        }
        anim = ED_FIRST_GESTURE + 3 * mood + m->idle_pick;
        if (!vox_has(&m->vox, (uint32_t)anim)) {
            m->idle_pick = msvc_rand() % 3;   /* it has not got that one */
            break;
        }
        L->anim = anim;
        L->anim_step = 0;
        m->idle_step = IDLE_INTO;
        break;
    case IDLE_INTO:
        frames = raj_frames(vox_raj(&m->vox, (uint32_t)L->anim, &size), size);
        if (frames < 2 || was >= frames - 2) {
            m->idle_step = IDLE_STAY;
            idle_wait(m);
            break;
        }
        motion_frame_retry(s, s->cur_id, (uint32_t)L->anim, 0, 1);
        if (L->anim_step == was)
            L->anim_step++;
        break;
    case IDLE_STAY:
        if (m->idle_wait) {
            m->idle_wait--;
            break;
        }
        frames = raj_frames(vox_raj(&m->vox, (uint32_t)L->anim, &size), size);
        L->anim_step = frames >= 2 ? frames - 2 : 0;
        m->idle_step = IDLE_BACK;
        break;
    case IDLE_BACK:
        if (was) {
            motion_reverse_retry(s, s->cur_id, (uint32_t)L->anim, 0, 1);
            if (L->anim_step == was)
                L->anim_step--;
            break;
        }
        m->idle_step = IDLE_STAND;
        idle_wait(m);
        m->idle_pick = msvc_rand() % 3;
        L->anim = anim_slots(1)->stand;
        L->anim_step = 0;
        break;
    }
}

/* ICB 0x472d30: fn_request_speech(scene), op 48. Waits while another
 * conversation goes on or the player is in the remora; in In Cold Blood
 * others wait while the player has an icon menu open. */
int speech_request(Session *s, const char *scene, int32_t *result)
{
    Speech *sp = &s->speech;
    Conversation *c = &sp->c;
    char name[300];
    uint32_t i;

    if (sp->active || (!s->game->el_dorado && s->player.state == PLAYER_REMORA))
        return SCRIPT_FN_REPEAT;
    put_away(s, (int32_t)s->cur_id);
    if (!s->game->el_dorado && s->game->menu.active)
        return SCRIPT_FN_REPEAT;
    idle_begin(s, (int32_t)s->cur_id);
    c->state = SPEECH_WAITING;
    sp->active++;
    snprintf(name, sizeof(name), "scenes::%s", scene);
    c->script = session_script(s, hash_string(name));
    if (c->script == NULL)
        fprintf(stderr, "object %u tried to use non existent scene script %s\n", s->cur_id, name);
    c->count = 0;
    c->replies = 0;
    for (i = 0; i < SPEECH_COMMANDS; i++)
        c->command[i].active = 0;
    sp->menu = 0;
    *result = 0;
    snprintf(sp->scene, sizeof(sp->scene), "%s", scene);
    if (!s->game->el_dorado && is_player(s, (int32_t)s->cur_id)) {
        s->logic[s->cur_id].anim = anim_slots(s->game->el_dorado)->stand;
        s->logic[s->cur_id].anim_step = 0;
    }
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x472f40: fn_add_talker(name). */
int speech_add_talker(Session *s, const char *name)
{
    Conversation *c = &s->speech.c;
    int32_t id = linked_find_hash(&s->objects, hash_string(name));

    if (id < 0) {
        fprintf(stderr, "tried to add non existent object [%s] to conversation\n", name);
        return SCRIPT_FN_CONTINUE;
    }
    put_away(s, id);
    if (c->count >= talkers_max(s)) {
        fprintf(stderr, "fn_add_talker [%s] too many talkers\n", name);
        return SCRIPT_FN_CONTINUE;   /* the original writes past the list */
    }
    c->talker[c->count++] = id;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x473040: fn_issue_speech_request. Each talker re-runs its
 * context next, where it finds the invitation. */
int speech_issue_request(Session *s)
{
    Conversation *c = &s->speech.c;
    uint32_t i;

    for (i = 0; i < c->count; i++) {
        s->logic[c->talker[i]].context_request = 1;
        s->logic[c->talker[i]].conversation = 0;
        idle_begin(s, c->talker[i]);
    }
    return SCRIPT_FN_PAUSE;
}

/* ICB 0x473240: fn_check_speech_invite. Accepts unless invited by no one,
 * or standing off the floor heights (on stairs, say). */
int speech_check_invite(Session *s, int32_t *result)
{
    ObjectLogic *L = &s->logic[s->cur_id];

    if (L->conversation == SPEECH_NO_CONVERSATION) {
        *result = 0;
    } else if (L->mega == NULL || floors_is_height(&s->floors, L->mega->y)) {
        L->speech_state++;
        *result = 1;
    } else {
        L->conversation = SPEECH_NO_CONVERSATION;
        *result = 0;
    }
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x473110: fn_confirm_requests. Did every invited talker answer?
 * Then the requester joins and the scene starts. */
int speech_confirm(Session *s, int32_t *result)
{
    Speech *sp = &s->speech;
    Conversation *c = &sp->c;

    if (c->count != c->replies) {
        /* " conversation not fully subscribed" */
        speech_end(s);
        *result = 0;
        return SCRIPT_FN_CONTINUE;
    }
    c->state = SPEECH_SCRIPT;
    if (c->count < talkers_max(s))
        c->talker[c->count] = (int32_t)s->cur_id;
    else
        fprintf(stderr, "fn_confirm_requests too many talkers\n");
    c->count++;
    s->logic[s->cur_id].conversation = 0;
    s->logic[s->cur_id].speech_state++;
    sp->keep_text = 0;
    if (s->dice.up != DICE_UP)
        s->glow.actors_on = 0;
    *result = 1;
    if (s->game->el_dorado)
        return SCRIPT_FN_CONTINUE;
    /* ICB 0x42ade0: fades the music. While it still plays the script asks
     * again next cycle; there is then a talker more than there were
     * replies, and the conversation ends. */
    sound_fade_music(s);
    return s->game->music_bytes || sound_music_playing(&s->game->sound) ? SCRIPT_FN_REPEAT : SCRIPT_FN_CONTINUE;
}

/* What a talker is told to do (in ICB 0x473310): turn to face someone,
 * or play an animation; done when the turn or the animation ends. A
 * custom one also stops the custom set (ICB 0x441750). */
static void run_command(Session *s, SpeechCommand *cmd)
{
    Mega *m = s->logic[s->cur_id].mega;

    switch (cmd->kind) {
    case SPEECH_FACE:
        if (!animate_face_id(s, cmd->target))
            cmd->active = 0;
        break;
    case SPEECH_GENERIC_ANIM:
        if (animate_play_generic_anim(s, cmd->anim) == SCRIPT_FN_CONTINUE)
            cmd->active = 0;
        break;
    case SPEECH_CUSTOM_ANIM:
    case SPEECH_REVERSE_CUSTOM_ANIM:
        if ((cmd->kind == SPEECH_CUSTOM_ANIM ? animate_easy_play_custom_anim(s, cmd->anim)
                                             : animate_reverse_custom_anim(s, cmd->anim)) == SCRIPT_FN_CONTINUE) {
            if (m)
                m->use_custom = 0;
            cmd->active = 0;
        }
        break;
    default:
        fprintf(stderr, "illegal speech com instruction\n");
        break;
    }
}

/* ICB 0x473310: fn_converse, op 53. Each talker calls it every cycle
 * while the conversation lasts; it carries out the scene's commands for
 * the talker. The player can skip a line with interact after 2 cycles. */
int speech_converse(Session *s)
{
    Speech *sp = &s->speech;
    ObjectLogic *L = &s->logic[s->cur_id];
    uint32_t i;

    if (L->conversation == SPEECH_NO_CONVERSATION) {
        if (s->game->el_dorado && !speech_idle_settle(s, (int32_t)s->cur_id)) {
            idle_cycle(s);   /* " coming out of conversation pose!" */
            return SCRIPT_FN_REPEAT;
        }
        L->speech_state--;
        return SCRIPT_FN_CONTINUE;
    }
    if (s->game->el_dorado && L->mega && L->mega->idle)
        idle_cycle(s);
    sp->c.replies++;
    if (!s->game->el_dorado && is_player(s, (int32_t)s->cur_id))
        may_skip(s);
    for (i = 0; i < SPEECH_COMMANDS; i++)
        if (sp->c.command[i].active == 1 && sp->c.command[i].id == (int32_t)s->cur_id) {
            /* It stops gesturing first. It goes on after the command only
             * if that took a single cycle: the original remembers whether
             * it did (mega +1271) afresh each cycle. */
            if (s->game->el_dorado && L->mega) {
                uint8_t idle = L->mega->idle;

                if (idle && !speech_idle_settle(s, (int32_t)s->cur_id))
                    break;
                L->mega->idle = 0;
                run_command(s, &sp->c.command[i]);
                if (!sp->c.command[i].active) {
                    L->mega->idle = idle;
                    L->mega->idle_step = IDLE_BEGIN;
                }
                break;
            }
            run_command(s, &sp->c.command[i]);
            break;
        }
    return SCRIPT_FN_REPEAT;
}

/* ICB 0x4737e0: fn_speak(who, line), op 47. The line's text is in the
 * session's "text" file; it lasts as long as its recording. */
int speech_speak(Session *s, const char *who, const char *line)
{
    Speech *sp = &s->speech;
    int32_t id = linked_find_hash(&s->objects, hash_string(who));
    const char *text = NULL;
    const Mega *m;

    if (sp->text_shown)
        fprintf(stderr, "fn_speak - text block already exists!\n");
    if (id < 0)
        fprintf(stderr, "unable to find object [%s]\n", who);
    if (s->text.count)
        text = (const char *)linked_find_name(&s->text, line);
    if (s->game->el_dorado) {
        /* ED 0x46d940: else a text of the game; a star is not shown. */
        if (text == NULL && s->text.count && s->game->hud && s->game->hud->text.count)
            text = (const char *)linked_find_name(&s->game->hud->text, line);
        if (text == NULL)
            text = "text line not found in local or global";
        else if (*text == '\0')
            text = "null terminated ascii!";
        text += *text == '*';
    } else if (text == NULL || *text == '\0') {
        text = "text file out of date!";
    }
    sp->text_shown = 1;
    sp->text = text;
    m = id >= 0 ? s->logic[id].mega : NULL;
    if (m == NULL && s->game->el_dorado && (!strcmp(who, "vo_tulio") || !strcmp(who, "vo_miguel"))) {
        /* El Dorado's voice-overs speak in the colour of their character. */
        int32_t c = linked_find_hash(&s->objects, hash_string(who + 3));

        m = c >= 0 ? s->logic[c].mega : NULL;
    }
    if (m)
        memcpy(sp->colour, m->speech_colour, 3);
    else
        memcpy(sp->colour, speech_default_colour, 3);
    sp->text_placed = 0;
    if (id >= 0 && s->cameras.set.loaded && (s->logic[id].mega || s->logic[id].position_set)) {
        const ObjectLogic *L = &s->logic[id];
        float at[3], film[3];

        at[0] = L->mega ? L->mega->x : L->prop_x;
        at[1] = L->mega ? L->mega->y + 200.0f : L->prop_y;
        at[2] = L->mega ? L->mega->z : L->prop_z;
        camera_world_to_film(&s->cameras.set, at, film);
        sp->text_placed = 1;
        sp->text_x = (int32_t)(film[0] + 320.0f);
        sp->text_y = (int32_t)(240.0f - film[1]);
    }
    sp->c.timer = sound_speak(s, hash_string(line));
    sp->c.speaker = id;
    sp->line_cycles = 0;
    sp->c.state = SPEECH_SPEAKING;
    if (s->speech_line)
        s->speech_line(s, id, line, text);
    return SCRIPT_FN_PAUSE;
}

/* The slot for a talker's command: its own if it has one active, or the
 * first free one after the active ones. */
static int command_slot(const Conversation *c, int32_t id)
{
    int i = 0;

    if (c->command[0].active == 1)
        do {
            if (c->command[i].id == id)
                break;
        } while (++i < SPEECH_COMMANDS && c->command[i].active == 1);
    return i;
}

/* ICB 0x473e40 (face, op 54), 0x473f20 (generic animation, op 55),
 * 0x474160 (custom animation, op 222), 0x474220 (reverse custom
 * animation, op 364). */
int speech_command(Session *s, const char *who, int kind, const char *what)
{
    Conversation *c = &s->speech.c;
    int32_t id = linked_find_hash(&s->objects, hash_string(who));
    SpeechCommand *cmd;
    int i = command_slot(c, id);

    if (i == SPEECH_COMMANDS) {
        fprintf(stderr, "too many speech commands\n");
        return SCRIPT_FN_CONTINUE;   /* the original writes past them */
    }
    cmd = &c->command[i];
    cmd->active = 1;
    cmd->id = id;
    cmd->kind = kind;
    if (kind == SPEECH_FACE)
        cmd->target = linked_find_hash(&s->objects, hash_string(what));
    else
        snprintf(cmd->anim, sizeof(cmd->anim), "%s", what);
    return kind == SPEECH_CUSTOM_ANIM ? SCRIPT_FN_PAUSE : SCRIPT_FN_CONTINUE;
}

/* ICB 0x474480: op 56. Holds the scene until every command is done. */
int speech_commands_pending(Session *s)
{
    uint32_t i;

    for (i = 0; i < SPEECH_COMMANDS; i++)
        if (s->speech.c.command[i].active == 1)
            return SCRIPT_FN_REPEAT;
    return SCRIPT_FN_CONTINUE;
}

/* --- menus of choices ------------------------------------------------ */

static SpeechMenu *menu(Session *s)
{
    return &s->speech.menus[s->speech.menu < SPEECH_MENUS ? s->speech.menu : SPEECH_MENUS - 1];
}

/* ICB 0x4744b0: op 145. A new, empty menu ("m%02d") one level deeper. */
void speech_menu_new(Session *s)
{
    if (++s->speech.menu >= SPEECH_MENUS)
        fprintf(stderr, "too many menus MAX %d\n", SPEECH_MENUS);
    memset(menu(s), 0, sizeof(SpeechMenu));
    snprintf(menu(s)->list, sizeof(menu(s)->list), "m%02u",
             s->speech.menu < SPEECH_MENUS ? s->speech.menu % 100 : SPEECH_MENUS - 1);
    icons_reset(&s->game->icons, menu(s)->list);
}

/* ICB 0x474530: op 144. */
void speech_menu_close(Session *s)
{
    s->speech.menu--;
}

/* ICB 0x474550 (op 135, a choice) and 0x474590 (op 146, a special icon
 * that is not counted as a choice). */
void speech_menu_add(Session *s, const char *icon, int counts)
{
    icons_add(&s->game->icons, menu(s)->list, icon);
    if (counts)
        menu(s)->choices++;
}

/* ICB 0x4745d0: op 134. Opens the menu and waits for the player's
 * choice. */
int speech_menu_choose(Session *s)
{
    SpeechMenu *m = menu(s);

    player_read_controls(s);
    if (!m->shown) {
        icon_menu_open(s, m->list, 0, 0);
        m->shown = 1;
        s->player.by_screen = 0;
    }
    icon_menu_cycle(s);
    if (!s->game->menu.chosen)
        return SCRIPT_FN_REPEAT;
    m->shown = 0;
    s->player.latch_interact = 1;
    return SCRIPT_FN_CONTINUE;
}

/* ICB 0x4746a0: op 133. Was this icon the choice? It is then taken off
 * the menu. */
int speech_menu_chosen(Session *s, const char *icon)
{
    if (!icon_menu_chose(&s->game->menu, icon))
        return 0;
    menu(s)->choices--;
    icons_remove(&s->game->icons, menu(s)->list, icon);
    s->game->menu.chosen = 0;
    return 1;
}

/* ICB 0x474740: op 143. */
int32_t speech_menu_choices(Session *s)
{
    return menu(s)->choices;
}

/* ICB 0x474780: op 148. */
void speech_menu_clear(Session *s)
{
    SpeechMenu *m = menu(s);

    if (m->choices)
        icons_destroy(&s->game->icons, m->list);
    m->choices = 0;
}
