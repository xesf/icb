/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Conversations: request, invite, confirm, the replies each cycle, a
 * spoken line's length and skipping it, the scene's commands and the
 * menus of choices. */
#include "../src/game/session.h"
#include "../src/core/hash.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static Session s;
static GameState g;
static ObjectLogic logic[3];
static ScriptObject obj[3];
static uint8_t objects[0x3C + 3 * 16 + 4];
static int32_t P, G;   /* the player's and the guard's ids */

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24);
}

/* Each talker replies, then the conversation loop runs: one cycle. */
static void cycle(int player_too)
{
    s.cur_id = (uint32_t)G;
    speech_converse(&s);
    if (player_too) {
        s.cur_id = (uint32_t)P;
        speech_converse(&s);
    }
    speech_cycle(&s);
}

/* The player talks to the guard. */
static void start(void)
{
    int32_t r = -1;
    uint8_t depth;

    s.cur_id = (uint32_t)P;
    CHECK(speech_request(&s, "test", &r) == SCRIPT_FN_CONTINUE && r == 0 && s.speech.active == 1);
    CHECK(speech_add_talker(&s, "guard") == SCRIPT_FN_CONTINUE && s.speech.c.count == 1);
    CHECK(speech_issue_request(&s) == SCRIPT_FN_PAUSE);
    CHECK(logic[G].context_request == 1 && logic[G].conversation == 0);
    s.cur_id = (uint32_t)G;
    depth = logic[G].speech_state;
    CHECK(speech_check_invite(&s, &r) == SCRIPT_FN_CONTINUE && r == 1 && logic[G].speech_state == depth + 1);
    CHECK(speech_converse(&s) == SCRIPT_FN_REPEAT && s.speech.c.replies == 1);
    s.cur_id = (uint32_t)P;
    CHECK(speech_confirm(&s, &r) == SCRIPT_FN_CONTINUE && r == 1);
    CHECK(s.speech.c.state == SPEECH_SCRIPT && s.speech.c.count == 2 && s.speech.c.talker[1] == P);
}

int main(void)
{
    static const char *const names[3] = { "player", "guard", "scenes" };
    static const uint8_t running[3] = { 1, 1, 1 };
    static Mega me;
    SpeechMenu *m;
    IconList *l;
    int32_t r;
    int i;

    {
        uint32_t h[3], t;
        int j;

        for (i = 0; i < 3; i++)
            h[i] = hash_string(names[i]);
        for (i = 0; i < 3; i++)   /* the table is in hash order */
            for (j = i + 1; j < 3; j++)
                if (h[j] < h[i])
                    t = h[i], h[i] = h[j], h[j] = t;
        put32(objects + 0x34, 3);
        for (i = 0; i < 3; i++) {
            put32(objects + 0x3C + 16 * i + 4, 0x3C + 3 * 16);
            put32(objects + 0x3C + 16 * i + 8, 4);
            put32(objects + 0x3C + 16 * i + 12, h[i]);
        }
    }
    CHECK(linked_parse(&s.objects, objects, sizeof(objects)) == LINKED_OK);
    P = linked_find_hash(&s.objects, hash_string("player"));
    G = linked_find_hash(&s.objects, hash_string("guard"));
    CHECK(P >= 0 && G >= 0);
    s.game = &g;
    s.count = 3;
    s.logic = logic;
    s.obj = obj;
    events_init(&g.events, 3, names, running);
    s.player_id = P;
    logic[P].mega = &me;
    for (i = 0; i < 3; i++)
        logic[i].conversation = SPEECH_NO_CONVERSATION;
    speech_reset(&s);

    /* Not invited: no. */
    s.cur_id = (uint32_t)G;
    CHECK(speech_check_invite(&s, &r) == SCRIPT_FN_CONTINUE && r == 0);

    /* A whole conversation; its scene (none here) ends it at once. */
    start();
    s.player.state = PLAYER_RUNNING;
    s.player.previous = PLAYER_STOOD;
    cycle(1);
    CHECK(s.speech.active == 0 && s.speech.c.count == 0);
    CHECK(logic[P].conversation == SPEECH_NO_CONVERSATION && logic[G].conversation == SPEECH_NO_CONVERSATION);
    CHECK(s.player.state == PLAYER_STOOD);   /* back to before */
    s.cur_id = (uint32_t)G;
    CHECK(speech_converse(&s) == SCRIPT_FN_CONTINUE && logic[G].speech_state == 0);

    /* A second request waits while one goes on. */
    start();
    CHECK(speech_request(&s, "other", &r) == SCRIPT_FN_REPEAT);
    CHECK(speech_status(&s, &r) == SCRIPT_FN_CONTINUE && r == 1);
    /* A talker who stops replying ends it. */
    s.cur_id = (uint32_t)P;
    speech_converse(&s);
    speech_cycle(&s);
    CHECK(s.speech.active == 0);
    CHECK(speech_status(&s, &r) == SCRIPT_FN_CONTINUE && r == 0);

    /* Not every invited talker answered: refused. */
    s.cur_id = (uint32_t)P;
    CHECK(speech_request(&s, "test", &r) == SCRIPT_FN_CONTINUE);
    speech_add_talker(&s, "guard");
    speech_issue_request(&s);
    CHECK(speech_confirm(&s, &r) == SCRIPT_FN_CONTINUE && r == 0 && s.speech.active == 0);

    /* A line lasts SPEECH_LINE_CYCLES cycles, then the scene goes on. */
    start();
    s.cur_id = (uint32_t)linked_find_hash(&s.objects, hash_string("scenes"));
    CHECK(speech_speak(&s, "guard", "l-1") == SCRIPT_FN_PAUSE);
    CHECK(s.speech.text_shown && strcmp(s.speech.text, "text file out of date!") == 0);
    CHECK(s.speech.c.speaker == G && s.speech.colour[0] == 255 && s.speech.colour[1] == 245);
    for (i = 0; i < SPEECH_LINE_CYCLES; i++)
        cycle(1);
    CHECK(s.speech.c.state == SPEECH_LINE && s.speech.c.timer == 0 && s.speech.text_shown);
    cycle(1);
    CHECK(s.speech.c.state == SPEECH_SCRIPT && s.speech.c.speaker == -1 && !s.speech.text_shown);

    /* The player skips a line with interact, after 2 cycles. */
    me.speech_colour[0] = 7;
    s.cur_id = (uint32_t)linked_find_hash(&s.objects, hash_string("scenes"));
    speech_speak(&s, "player", "l-2");
    CHECK(s.speech.colour[0] == 7);
    cycle(1);
    s.player.buttons = PLAYER_BUTTON_INTERACT;
    cycle(1);
    CHECK(s.speech.c.timer > 0);
    cycle(1);
    CHECK(s.speech.c.timer == 0 && s.player.latch_interact);
    s.player.buttons = 0;
    s.player.latch_interact = 0;

    /* Commands: one slot per talker; carried out by its fn_converse. */
    s.cur_id = (uint32_t)linked_find_hash(&s.objects, hash_string("scenes"));
    CHECK(speech_command(&s, "guard", SPEECH_FACE, "player") == SCRIPT_FN_CONTINUE);
    CHECK(speech_command(&s, "guard", SPEECH_GENERIC_ANIM, "shrug") == SCRIPT_FN_CONTINUE);
    CHECK(speech_command(&s, "player", SPEECH_CUSTOM_ANIM, "wave") == SCRIPT_FN_PAUSE);
    CHECK(s.speech.c.command[0].id == G && s.speech.c.command[0].kind == SPEECH_GENERIC_ANIM);
    CHECK(s.speech.c.command[1].id == P && s.speech.c.command[1].active);
    CHECK(speech_commands_pending(&s) == SCRIPT_FN_REPEAT);
    s.cur_id = (uint32_t)G;
    speech_converse(&s);
    CHECK(!s.speech.c.command[0].active && s.speech.c.command[1].active);
    me.use_custom = 1;
    s.cur_id = (uint32_t)P;
    /* The custom animation loads, then plays (here it has no file). */
    speech_converse(&s);
    CHECK(speech_commands_pending(&s) == SCRIPT_FN_REPEAT && !me.use_custom);
    speech_converse(&s);
    CHECK(speech_commands_pending(&s) == SCRIPT_FN_CONTINUE && !me.use_custom);

    /* A menu of two choices and a special icon. */
    icons_init(&g.icons);
    speech_menu_new(&s);
    speech_menu_add(&s, "ask", 1);
    speech_menu_add(&s, "leave", 1);
    speech_menu_add(&s, "special", 0);
    m = &s.speech.menus[1];
    l = icons_list(&g.icons, "m01");
    CHECK(s.speech.menu == 1 && l->icons == 3 && speech_menu_choices(&s) == 2);
    CHECK(speech_menu_choose(&s) == SCRIPT_FN_REPEAT && m->shown);
    CHECK(g.menu.active && g.menu.list == l);
    /* The first icon, "ask"; the first cycle let the button go. */
    g.controls[PCTRL_INTERACT] = 1;
    CHECK(speech_menu_choose(&s) == SCRIPT_FN_CONTINUE && !m->shown);
    CHECK(speech_menu_chosen(&s, "leave") == 0);
    CHECK(speech_menu_chosen(&s, "ask") == 1 && l->icons == 2 && speech_menu_choices(&s) == 1);
    CHECK(strcmp(l->icon[0], "leave") == 0 && !g.menu.chosen);
    speech_menu_close(&s);
    CHECK(s.speech.menu == 0);

    if (failures == 0)
        printf("speech: all passed\n");
    return failures != 0;
}
