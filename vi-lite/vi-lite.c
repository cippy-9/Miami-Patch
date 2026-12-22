/* vi-lite: a small set of GTA VI mods for 01.003.001 (PPSA01547 or PPSA38500, same executable).
 * Patches, menu, weather / time, FOV and dismemberment caves: VI-Patch by ZiZc3 (https://github.com/ZiZc3/VI-Patch).
 * 01.003.001 addresses for motion blur, depth of field, lens flare, intro logos and hidden settings: Akoi89's
 * PPSA01547.xml. Color filter method and Freecam: SoftCastleCode. No Dark Edges: OverkillLabs3. FOV projection filter:
 * Kemerd / VIctory-NVIDIA-RT (GPL-3.0). Custom radio: VI-Patch (ZiZc3 and contributors). */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <signal.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/user.h>
#include <ps5/kernel.h>
#include <ps5/klog.h>
#include <ps5/mdbg.h>
#include "cf.h"
#include "patches.h"
#include "menu.h"

#define VERSION "0.8"
#define DIR_    "/data/vi-lite"
#define LOCK_PORT 47992
#define NG (int)(sizeof GROUPS / sizeof GROUPS[0])

typedef struct { char pad[45]; char msg[3075]; } notify_t;
int sceKernelSendNotificationRequest(int, notify_t *, size_t, int);
int sceKernelGetAppInfo(pid_t pid, void *info);

static FILE *g_log;
static void lg(const char *fmt, ...) {
    char b[1024]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    if (g_log) { fprintf(g_log, "%s\n", b); fflush(g_log); }
    klog_printf("[vi-lite] %s\n", b);
}
static void notify(const char *fmt, ...) {
    notify_t n; va_list ap; memset(&n, 0, sizeof n);
    strcpy(n.msg, "VI-Lite: ");
    va_start(ap, fmt); vsnprintf(n.msg + strlen(n.msg), 2000, fmt, ap); va_end(ap);
    lg("NOTE %s", n.msg);
    sceKernelSendNotificationRequest(0, &n, sizeof n, 0);
}

#include "proc.h"
static pid_t g_pid_of_game;

/* ------------------------------------------------------------ config: /data/vi-lite/config.txt */
#define CFG DIR_ "/config.txt"
static int g_on[32], g_vivid, g_strength, g_menu, g_dm, g_fov, g_feat;
static int g_freecam;                  /* off unless asked for */
static int g_radio;                    /* only does something when there is music in /data/vi-patch/radio */
static int g_weather, g_time;          /* not kept: every launch starts with the game's own weather and clock */
static void load_config(void) {
    for (int i = 0; i < NG; i++) g_on[i] = 1;
    g_vivid = 1; g_strength = 10; g_menu = 1; g_dm = 0; g_fov = 0;
    g_weather = 0; g_time = 0; g_freecam = 0; g_radio = 1;
    FILE *f = fopen(CFG, "r");
    if (!f) {
        if ((f = fopen(CFG, "w"))) {
            fprintf(f, "# VI-Lite " VERSION ": 1 = on, 0 = off. Read again every time GTA VI starts.\n"
                       "# Vivid strength: 1..10 (10 = full).\n");
            for (int i = 0; i < NG; i++) fprintf(f, "%s=1\n", GROUPS[i].name);
            fprintf(f, "Vivid=1\nVivid strength=10\nDismemberment=0\nThird person FOV=0\nFreecam=0\nCustom radio=1\n");
            fclose(f);
        }
        return;
    }
    char b[256];
    while (fgets(b, sizeof b, f)) {
        char *eq = strchr(b, '=');
        if (b[0] == '#' || !eq) continue;
        *eq = 0;
        int v = atoi(eq + 1);
        if (!strcmp(b, "Vivid")) g_vivid = v != 0;
        else if (!strcmp(b, "Vivid strength")) g_strength = v < 0 ? 0 : v > 10 ? 10 : v;
        else if (!strcmp(b, "Menu")) g_menu = v != 0;
        else if (!strcmp(b, "Freecam")) g_freecam = v != 0;
        else if (!strcmp(b, "Custom radio")) g_radio = v != 0;
        else if (!strcmp(b, "Dismemberment")) g_dm = v < 0 ? 0 : v > 100 ? 100 : v;
        else if (!strcmp(b, "Third person FOV")) g_fov = v < 0 ? 0 : v > 10 ? 10 : v;
        else for (int i = 0; i < NG; i++) if (!strcmp(b, GROUPS[i].name)) g_on[i] = v != 0;
    }
    fclose(f);
}

/* ------------------------------------------------------------ patching */
static int hexb(const char *h, uint8_t *o, int max) {
    int n = 0; unsigned v;
    while (h[0] && h[1] && n < max && sscanf(h, "%2x", &v) == 1) { o[n++] = (uint8_t)v; h += 2; }
    return n;
}
enum { S_ORIG, S_DONE, S_OTHER, S_FAIL };
static int group_state(uint64_t base, const struct pgroup *g) {
    int orig = 0, done = 0;
    for (int i = 0; i < g->n; i++) {
        uint8_t cur[64], o[64], nw[64];
        const struct pline *l = &g->l[i];
        hexb(l->orig, o, sizeof o); hexb(l->new_, nw, sizeof nw);
        if (l->n > sizeof cur || phys_rw(base + l->rva, cur, l->n, 0)) return S_FAIL;
        if (!memcmp(cur, o, l->n)) orig++;
        else if (!memcmp(cur, nw, l->n)) done++;
    }
    return orig == g->n ? S_ORIG : done == g->n ? S_DONE : S_OTHER;
}
static int apply_group(uint64_t base, const struct pgroup *g) {
    for (int i = 0; i < g->n; i++) {           /* table order: caves first, then the jumps into them */
        uint8_t nw[64], chk[64];
        const struct pline *l = &g->l[i];
        hexb(l->new_, nw, sizeof nw);
        if (phys_rw(base + l->rva, nw, l->n, 1) || phys_rw(base + l->rva, chk, l->n, 0) || memcmp(chk, nw, l->n)) {
            lg("  %s: write at rva %x FAILED", g->name, l->rva);
            return -1;
        }
    }
    return 0;
}
static void save_config(void) {
    FILE *f = fopen(CFG, "w");
    if (!f) { lg("cannot write " CFG); return; }
    fprintf(f, "# VI-Lite " VERSION ": 1 = on, 0 = off. Also changed by the VI-PATCH tab in Settings.\n"
               "# Vivid strength: 0..10 (10 = full).\n");
    for (int i = 0; i < NG; i++) fprintf(f, "%s=%d\n", GROUPS[i].name, g_on[i]);
    fprintf(f, "Vivid=%d\nVivid strength=%d\nMenu=%d\n", g_vivid, g_strength, g_menu);
    fprintf(f, "Dismemberment=%d\nThird person FOV=%d\nFreecam=%d\nCustom radio=%d\n", g_dm, g_fov, g_freecam, g_radio);
    fclose(f);
}

/* ------------------------------------------------------------ the VI-PATCH tab */
#define NROW (int)(sizeof MENU_ROWS / sizeof MENU_ROWS[0])
#define NCODE (int)(sizeof MENU_CODE / sizeof MENU_CODE[0])
/* write game memory; a page not touched yet is faulted in by the debug copy */
static int put_mem(pid_t pid, uint64_t va, const void *b, size_t n) {
    if (!phys_rw(va, (void *)b, n, 1)) return 0;
    return mdbg_copyin(pid, b, (intptr_t)va, n);
}
/* read, letting the debug copy fault in a page the game has not touched yet */
static int get_mem(uint64_t va, void *b, size_t n) {
    if (!phys_rw(va, b, n, 0)) return 0;
    return mdbg_copyout(g_pid_of_game, (intptr_t)va, b, n);
}
static int menu_code_state(uint64_t base) {    /* 0 = not loaded or not ours, 1 = ready */
    uint8_t cur[160];
    for (int i = 0; i < NCODE; i++) {
        const struct mcode *c = &MENU_CODE[i];
        if (c->n > sizeof cur || get_mem(base + c->rva, cur, c->n)) return 0;
        if (memcmp(cur, c->orig, c->n) && memcmp(cur, c->new_, c->n)) return 0;
    }
    return 1;
}
/* data first, then the code caves, then the hooks into them; nothing is written unless every site is as expected */
static int menu_install(pid_t pid, uint64_t base) {
    static uint8_t cur[MENU_LEN];
    if (base != 0x400000) { lg("Menu: eboot base is not 0x400000: no menu"); return 0; }   /* the data holds addresses */
    if (!menu_code_state(base)) { lg("Menu: code sites not as expected: no menu"); return 0; }
    if (!phys_rw(base + MENU_AREA, cur, MENU_LEN, 0)) {
        int zero = 1;
        for (unsigned i = 0; i < MENU_LEN; i++) if (cur[i]) { zero = 0; break; }
        uint8_t hook[8];                      /* the string hook already in = an earlier run's data: leave it */
        if (phys_rw(base + MENU_CODE[4].rva, hook, MENU_CODE[4].n, 0)) return 0;
        if (!memcmp(hook, MENU_CODE[4].new_, MENU_CODE[4].n)) { lg("Menu: already in the game"); return 1; }
        if (!zero) { lg("Menu: data area in use: no menu"); return 0; }
    }
    if (put_mem(pid, base + MENU_AREA, MENU_DATA, MENU_LEN)) { lg("Menu: data write failed"); return 0; }
    for (int i = 0; i < NCODE; i++) {
        const struct mcode *c = &MENU_CODE[i];
        uint8_t chk[160];
        if (put_mem(pid, base + c->rva, c->new_, c->n) || phys_rw(base + c->rva, chk, c->n, 0) ||
            memcmp(chk, c->new_, c->n)) { lg("Menu: code write at rva %x failed", c->rva); return 0; }
    }
    lg("Menu: VI-PATCH tab installed");
    return 1;
}
static int group_index(const char *name) {
    for (int i = 0; i < NG; i++) if (!strcmp(GROUPS[i].name, name)) return i;
    return -1;
}
/* put one patch group in (on) or back to the original bytes (off) */
static int group_set(uint64_t base, const struct pgroup *g, int on) {
    if (on) return group_state(base, g) == S_ORIG ? apply_group(base, g) : group_state(base, g) == S_DONE ? 0 : -1;
    if (group_state(base, g) == S_ORIG) return 0;
    if (group_state(base, g) != S_DONE) return -1;
    for (int i = g->n - 1; i >= 0; i--) {      /* the jumps first, then the caves */
        uint8_t o[64];
        hexb(g->l[i].orig, o, sizeof o);
        if (phys_rw(base + g->l[i].rva, o, g->l[i].n, 1)) return -1;
    }
    return 0;
}
/* Dismemberment (0..100 %) and third person FOV (0..10 steps of 5 %) */
static int dm_set(uint64_t base, int v) {
    float f = (float)v / 100.0f;
    if (!(g_feat & 2)) return -1;
    if (v && put_mem(g_pid_of_game, base + DM_CH, &f, 4)) return -1;          /* the chance first, then the jump */
    if (group_set(base, &DM_HOOKS, v != 0)) return -1;
    return v ? 0 : put_mem(g_pid_of_game, base + DM_CH, &f, 4);
}
static int fov_set(uint64_t base, int v) {
    uint32_t pct = v ? 100u + 5u * (uint32_t)v : 0;
    if (!(g_feat & 1)) return -1;
    return put_mem(g_pid_of_game, base + S_FOV, &pct, 4);
}
static int cave_put(pid_t pid, uint64_t base, const struct mcode *c) {
    uint8_t cur[1024];
    if (c->n > sizeof cur || get_mem(base + c->rva, cur, c->n)) return -1;
    if (!memcmp(cur, c->new_, c->n)) return 0;
    if (memcmp(cur, c->orig, c->n)) return -1;
    if (put_mem(pid, base + c->rva, c->new_, c->n) || phys_rw(base + c->rva, cur, c->n, 0)) return -1;
    return memcmp(cur, c->new_, c->n) ? -1 : 0;
}
/* Freecam (SoftCastleCode's code cave): R3 + D-pad Left in the game. Its state starts at FC_S (our bss): on, held
   buttons, hook counters, ..., number of switches at +0x68. */
static int freecam_set(uint64_t base, int v) {
    uint32_t zero = 0;
    if (!(g_feat & 8)) return -1;
    if (group_set(base, &FC_HOOKS, v)) return -1;
    return v ? 0 : put_mem(g_pid_of_game, base + FC_S, &zero, 4);       /* switched off: not flying next time */
}
static void freecam_tick(uint64_t base) {
    static uint32_t toggles; static uint64_t game; static int ticks;
    uint32_t s[4], t = 0;                                               /* on, held, pad hits, camera hits */
    if (!(g_feat & 8) || !g_freecam) return;
    if (game != g_cr3) { game = g_cr3; toggles = 0; ticks = 0; }
    if (phys_rw(base + FC_S, s, sizeof s, 0) || phys_rw(base + FC_S + 0x68, &t, 4, 0)) return;
    if (++ticks == 100) lg("Freecam hooks after 10 s: pad %u, camera %u", s[2], s[3]);
    if (t != toggles) { toggles = t; notify("Freecam %s", s[0] ? "on (R3 + D-pad Left: back)" : "off"); }
}

/* the caves go in at every launch (nothing jumps there yet); the FOV jumps do nothing until a value is set */
static void feat_install(pid_t pid, uint64_t base) {
    g_feat = 0;
    if (!cave_put(pid, base, &FEAT_CAVES[0]) && !cave_put(pid, base, &FEAT_CAVES[1]) &&
        group_state(base, &FOV_HOOKS) <= S_DONE) {
        g_feat |= 1;
        if (fov_set(base, g_fov) || group_set(base, &FOV_HOOKS, 1)) g_feat &= ~1;
    }
    if (!cave_put(pid, base, &FEAT_CAVES[2]) && group_state(base, &DM_HOOKS) <= S_DONE) {
        g_feat |= 2;
        if (dm_set(base, g_dm)) g_feat &= ~2;
    }
    uint32_t zero = 0;                        /* no request may be waiting when the jump goes in */
    if (!cave_put(pid, base, &FEAT_CAVES[3]) && group_state(base, &WX_HOOKS) <= S_DONE &&
        !put_mem(pid, base + RQ_WEATHER, &zero, 4) && !put_mem(pid, base + RQ_TIME, &zero, 4) &&
        !group_set(base, &WX_HOOKS, 1)) g_feat |= 4;
    static const uint8_t blank[0x80];
    if (!cave_put(pid, base, &FEAT_CAVES[4]) && group_state(base, &FC_HOOKS) <= S_DONE) {
        g_feat |= 8;
        if (group_state(base, &FC_HOOKS) == S_ORIG && put_mem(pid, base + FC_S, blank, sizeof blank)) g_feat &= ~8;
        else if (g_freecam && freecam_set(base, 1)) g_feat &= ~8;
    }
    lg("Freecam: %s (%s)", g_feat & 8 ? "ready" : "NOT available", g_freecam ? "on" : "off");
    lg("Weather and time: %s", g_feat & 4 ? "ready" : "NOT available");
    lg("Third person FOV: %s (value %d)", g_feat & 1 ? "ready" : "NOT available", g_fov);
    lg("Dismemberment: %s (value %d%%)", g_feat & 2 ? "ready" : "NOT available", g_dm);
}

#include "radio.h"

/* Weather (0 = game, 1..17) and Time of Day (0 = off, 1..24 = hour). The game's own thread does the work: we leave a
   request and the cave picks it up (VI-Patch's method). */
static const char *WXN[17] = { "am_sunny", "am_clear", "am_scattered_clouds", "am_clouds", "am_overcast", "am_haze",
    "am_misty", "am_fog", "am_drizzle", "am_shower", "am_rain", "am_heavyrain", "am_thunder_storm",
    "am_tropical_storm", "am_hurricane", "hail", "sandstorm" };
static uint32_t joaat_l(const char *s) {
    uint32_t h = 0;
    for (; *s; s++) { h += (uint8_t)*s; h += h << 10; h ^= h >> 6; }
    h += h << 3; h ^= h >> 11; return h + (h << 15);
}
/* the game's index of weather v (1..17), looked up by name in its weather table */
static int wx_index(uint64_t base, int v) {
    uint32_t n = 0, x = 0, h = joaat_l(WXN[v - 1]); uint64_t arr = 0;
    if (phys_rw(base + WX_TABLE, &n, 4, 0) || phys_rw(base + WX_TABLE + 0x38, &arr, 8, 0) || !arr || !n || n >= 1024) return -1;
    for (uint32_t i = 0; i < n; i++) if (!phys_rw(arr + (uint64_t)i * 0x38, &x, 4, 0) && x == h) return (int)i;
    return -1;
}
static void request(uint64_t base, uint32_t rva, uint32_t v) { put_mem(g_pid_of_game, base + rva, &v, 4); }
static void world_tick(uint64_t base) {
    static int last_w, last_t, wait, asked;
    static uint64_t game;
    if (!(g_feat & 4)) return;
    if (game != g_cr3) { game = g_cr3; last_w = last_t = wait = asked = 0; }
    if (asked && !--asked) {                                  /* one second after a request: did the game take it? */
        uint32_t a = 0, b = 0;
        phys_rw(base + RQ_WEATHER, &a, 4, 0); phys_rw(base + RQ_TIME, &b, 4, 0);
        lg(a || b ? "Weather/time: request NOT taken yet (%u %u)" : "Weather/time: request taken", a, b);
    }
    if (wait) wait--;
    if (!g_weather) {
        if (last_w) { request(base, RQ_WEATHER, 0xFFFFFFFFu); lg("Weather: back to the game"); asked = 10; }
    } else {
        int idx = wx_index(base, g_weather); uint32_t now = 0;
        phys_rw(base + WX_NOW, &now, 4, 0);
        /* new value, or a mission changed it: ask again, at most every 2 s */
        if (idx >= 0 && (g_weather != last_w || (now != (uint32_t)idx && !wait))) {
            request(base, RQ_WEATHER, (uint32_t)idx + 1); wait = 20;
            if (g_weather != last_w) { lg("Weather %d: %s (type %d)", g_weather, WXN[g_weather - 1], idx); asked = 10; }
        }
    }
    last_w = g_weather;
    if (g_time && g_time != last_t) {
        request(base, RQ_TIME, (uint32_t)(g_time % 24) + 1); asked = 10;
        lg("Time %02d:00", g_time % 24);
    }
    last_t = g_time;
}

/* every 100 ms: show the current state in the rows once, then follow what the player changes */
static int row_int(const struct mrow *r) {
    return r->kind == ROW_STRENGTH || r->kind == ROW_DM || r->kind == ROW_FOV || r->kind == ROW_WEATHER || r->kind == ROW_TIME;
}
static int row_value(const struct mrow *r, uint32_t v) {
    return !row_int(r) ? v != 0 : v > (uint32_t)r->max ? r->max : (int)v;
}
static void menu_tick(uint64_t base, int *last, int *synced) {
    uint64_t reg = 0;
    if (phys_rw(base + MENU_AREA + 0x18, &reg, 8, 0) || !reg) return;   /* the game has not registered the rows yet */
    static int settle;
    if (!*synced && ++settle < 30) return;      /* 3 s after registering, so its defaults cannot overwrite ours */
    if (*synced) {                              /* a player changes one row at a time: several at once = the game reset them */
        int changed = 0;
        for (int i = 0; i < NROW; i++) {
            uint32_t v = 0;
            if (phys_rw(base + MENU_ROWS[i].val_rva, &v, row_int(&MENU_ROWS[i]) ? 4 : 1, 0)) continue;
            changed += row_value(&MENU_ROWS[i], v) != last[i];
        }
        if (changed >= 3) { lg("Menu: %d rows changed at once: putting our values back", changed); *synced = 0; }
    }
    for (int i = 0; i < NROW; i++) {
        const struct mrow *r = &MENU_ROWS[i];
        uint32_t key = 0, v = 0;
        size_t n = row_int(r) ? 4 : 1;
        if (phys_rw(base + r->title_rva, &key, 4, 0) || key != r->key) continue;
        int gi = r->group ? group_index(r->group) : -1;
        int have = r->kind == ROW_VIVID ? g_vivid : r->kind == ROW_STRENGTH ? g_strength :
                   r->kind == ROW_DM ? g_dm : r->kind == ROW_FOV ? g_fov :
                   r->kind == ROW_WEATHER ? g_weather : r->kind == ROW_TIME ? g_time : r->kind == ROW_FREECAM ? g_freecam :
                   r->kind == ROW_RADIO ? g_radio :
                   gi >= 0 && g_on[gi];
        if (!*synced) {
            v = (uint32_t)have;
            if (!phys_rw(base + r->val_rva, &v, n, 1)) last[i] = have;
            continue;
        }
        if (phys_rw(base + r->val_rva, &v, n, 0)) continue;
        int want = row_value(r, v);
        if (want == last[i]) continue;
        last[i] = want;
        if (r->kind == ROW_VIVID) { g_vivid = want; notify("Vivid %s", want ? "on" : "off"); }
        else if (r->kind == ROW_STRENGTH) { g_strength = want; lg("Vivid strength %d", want); }
        else if (r->kind == ROW_DM) {
            if (dm_set(base, want)) { notify("Dismemberment: could not set"); continue; }
            g_dm = want; lg("Dismemberment %d%%", want);
        }
        else if (r->kind == ROW_FOV) {
            if (fov_set(base, want)) { notify("Third person FOV: could not set"); continue; }
            g_fov = want; lg("Third person FOV %d%%", 100 + 5 * want);
        }
        else if (r->kind == ROW_WEATHER) g_weather = want;       /* world_tick asks the game */
        else if (r->kind == ROW_TIME) g_time = want;
        else if (r->kind == ROW_FREECAM) {
            if (freecam_set(base, want)) { notify("Freecam: could not switch"); continue; }
            g_freecam = want; notify("Freecam %s", want ? "ready: R3 + D-pad Left" : "disabled");
        }
        else if (r->kind == ROW_RADIO) { g_radio = want; notify("Custom radio %s", want ? "on" : "off"); }
        else if (gi >= 0 && r->kind == ROW_START) { g_on[gi] = want; notify("%s %s (next start)", r->group, want ? "on" : "off"); }
        else if (gi >= 0) {
            if (group_set(base, &GROUPS[gi], want)) { notify("%s: could not switch", r->group); continue; }
            g_on[gi] = want;
            notify("%s %s", r->group, want ? "on" : "off");
        }
        save_config();
    }
    if (!*synced) { *synced = 1; lg("Menu: rows registered, current values shown"); }
}

static void patch_game(pid_t pid, uint64_t base) {
    int ok = 0, skipped = 0;
    if (g_menu) {                               /* first: the game registers its settings rows early */
        for (int t = 0; t < 3000 && !menu_code_state(base); t++) {
            usleep(5000);
            if (proc_cr3(g_pid_of_game) != g_cr3) return;
        }
        menu_install(pid, base);
    }
    /* wait until the code is loaded: every enabled group original or already patched (max 60 s) */
    for (int t = 0; t < 3000; t++) {
        int ready = 1;
        for (int i = 0; i < NG; i++) if (g_on[i] && group_state(base, &GROUPS[i]) > S_DONE) ready = 0;
        if (ready) break;
        usleep(20000);
        if (proc_cr3(g_pid_of_game) != g_cr3) return;
    }
    for (int i = 0; i < NG; i++) {
        if (!g_on[i]) { lg("%s: off", GROUPS[i].name); continue; }
        int s = group_state(base, &GROUPS[i]);
        if (s == S_DONE) { lg("%s: already in place", GROUPS[i].name); ok++; }
        else if (s != S_ORIG) { lg("%s: SKIPPED (bytes are not 01.003.001 originals, state %d)", GROUPS[i].name, s); skipped++; }
        else if (apply_group(base, &GROUPS[i])) skipped++;
        else { lg("%s: applied", GROUPS[i].name); ok++; }
    }
    feat_install(pid, base);
    if (skipped) notify("%d patches applied, %d skipped (see " DIR_ "/payload.log)", ok, skipped);
    else notify("%d patches applied", ok);
}

/* ------------------------------------------------------------ Vivid: our own grading on an empty game modifier */
/* The Vivid list of this fork, on SoftCastleCode's color filter method, for 01.003.001, where the variable numbers from the grading block upwards are
   5 higher: 984 -> 989 photo grading on, 1003 -> 1008 saturation, 1007 -> 1012 contrast, 795 -> 800 exposure tweak. */
static const struct cf_prm VIVID[] = { {989, 1.0f, 1.0f}, {1008, 1.35f, 0}, {1012, 1.15f, 0}, {800, 0.2f, 0} };
static int cf_prd(void *c, uint64_t va, void *b, size_t n) { (void)c; return phys_rw(va, b, n, 0); }
static int cf_pwr(void *c, uint64_t va, const void *b, size_t n) { (void)c; return phys_rw(va, (void *)b, n, 1); }

/* the params buffer is unused space after the game's bss: take it only if it is empty or already ours */
static int host_buf_free(uint64_t base) {
    struct cf_prm b[sizeof VIVID / sizeof VIVID[0]];
    if (phys_rw(base + CF_HOST_BUF, b, sizeof b, 0)) { lg("Vivid: buffer not readable"); return 0; }
    /* ours: this list, or one an earlier version left in a game that is still running (all start with a "grading on") */
    if ((b[0].var == 989 || b[0].var == 984) && b[0].a == 1.0f) return 1;
    for (size_t i = 0; i < sizeof b; i++) if (((uint8_t *)b)[i]) { lg("Vivid: buffer in use, filter off"); return 0; }
    return 1;
}

static void game_loop(uint64_t base) {
    struct cf_mem m = { cf_prd, cf_pwr, NULL, base };
    struct cf_state st = { CF_OFF, -1, -1 };
    int32_t host = -1; uint64_t obj = 0;
    int last_n = -1, stable = 0, said = 0;
    int last[sizeof MENU_ROWS / sizeof MENU_ROWS[0]] = { 0 }, synced = 0;
    for (int tick = 0;; tick++) {
        usleep(50000);
        if (R.state == 1) skip_tick(base);              /* buttons: every 50 ms, a quick tap is not missed */
        usleep(50000);
        if (proc_cr3(g_pid_of_game) != g_cr3) return;   /* game gone: never walk its freed page tables */
        if (g_menu) menu_tick(base, last, &synced);
        world_tick(base);
        freecam_tick(base);
        radio_tick(base, g_radio);
        if (!(tick % 10)) {                             /* once a second: modifier table stable, then the host */
            int n = cf_mods_count(&m);
            if (n <= 0 || n != last_n) { last_n = n; stable = 0; host = -1; continue; }
            if (++stable >= 3 && host < 0 && host_buf_free(base) && !cf_host_find(&m, &host, &obj)) {
                if (cf_host_set(&m, obj, VIVID, sizeof VIVID / sizeof VIVID[0])) { lg("Vivid: host not writable"); host = -1; }
                else { lg("Vivid: on modifier %d of %d", host, n); cf_adopt(&m, &st, (int32_t[]){ -1, host }, 2); }
            }
        }
        if (host < 0) continue;
        int ev = cf_step(&m, &st, g_vivid ? host : -1, (float)g_strength / 10.0f);
        if (ev == CF_EV_WROTE && !said) { said = 1; notify("Vivid on"); }
        else if (ev == CF_EV_YIELD) lg("Vivid: the game uses the slot (modifier %d), stepping aside", st.game_idx);
        else if (ev == CF_EV_RESUME) lg("Vivid: slot free again");
    }
}

int main(void) {
    struct sockaddr_in sa; int lock = socket(AF_INET, SOCK_DGRAM, 0);
    memset(&sa, 0, sizeof sa); sa.sin_family = AF_INET; sa.sin_port = htons(LOCK_PORT);
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (lock < 0 || bind(lock, (struct sockaddr *)&sa, sizeof sa)) { notify("already running"); return 1; }
    syscall(SYS_thr_set_name, -1, "vi-lite.elf");
    mkdir(DIR_, 0777);
    g_log = fopen(DIR_ "/payload.log", "w");
    lg("VI-Lite %s fw %08x", VERSION, kernel_get_fw_version());

    pid_t pid = find_gta();
    if (pid < 0) notify("ready. Start GTA VI now.");
    for (;;) {
        while ((pid = find_gta()) < 0) usleep(100000);
        load_config();
        uint64_t base = 0;
        for (int i = 0; i < 4000 && !(base = eboot_base(pid)); i++) usleep(5000);
        for (int i = 0; i < 1000 && !(g_cr3 = proc_cr3(pid)); i++) usleep(10000);
        lg("GTA pid %d base 0x%llx", pid, (unsigned long long)base);
        g_pid_of_game = pid;
        if (base && g_cr3) { patch_game(pid, base); game_loop(base); }
        else notify("could not reach the game");
        if (R.state == 1) { radio_cmd("pause"); R.state = 0; }
        lg("waiting for the next launch");
        while (find_gta() == pid) usleep(500000);
    }
}
