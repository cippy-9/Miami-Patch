/* Custom radio for 01.003.001: VI-Patch's inject-mode radio (ZiZc3 and contributors; wheel label from lowbit's viradio).
 * A hidden station goes onto the wheel, the game's own wave player plays the samples our music player feeds it, the
 * station is shown as "Custom", and R2 / L2 (wheel) or L3 + D-pad skip songs.
 * Music: /data/vi-patch/radio/ (mp3 / flac / wav / ogg). Included by vi-lite.c. */
#include <dirent.h>
#include <arpa/inet.h>
#include "radio/radio_cave.h"
#include "radio/radio_player.h"

#define MUSIC_DIR "/data/vi-patch/radio"
#define RS_HASH   0xFD094486u                  /* the hidden station */
#define FX_REF    0x0020283Cu                  /* its mono effect (asset +0x2C): without it the station is stereo */
#define SONG_STG  0xe6e3e80u                   /* the player writes "Custom~n~title~n~artist" here */
#define OWN_NAME  "Thrillbilly Mud Club Radio"  /* the station's own name: all the room we have */
#define PED_PTR   0xdbf8000u                   /* player ped: a loaded save */
#define PAD_HELD  (0xdf7fcb0u + 0x30)          /* pad 1 held: L2 1, R2 2, L3 0x200, Right 0x2000, Left 0x8000 */

static struct {
    int state;                                 /* 0 waiting, 1 running, -1 failed for this game */
    int stable, playing, cap, muted;
    uint64_t game, obj, last_obj, station, asset, text;
    char label[32];
    uint32_t fl, ord, fx; int changed;         /* what unlocking changed, to put it back */
    uint16_t target;
    uint32_t pad_last; int lock;
} R;

static int h_rd(uint64_t a, void *v, size_t n) { return kernel_proc_copyout(g_pid_of_game, (intptr_t)a, v, n); }
static int h_wr(uint64_t a, const void *v, size_t n) {       /* game heap: write and read back */
    uint8_t chk[8];
    if (n > sizeof chk || kernel_proc_copyin(g_pid_of_game, (void *)v, (intptr_t)a, n) || h_rd(a, chk, n)) return -1;
    return memcmp(chk, v, n) ? -1 : 0;
}
static int udp_busy(int port) {
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in a; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int busy = bind(s, (struct sockaddr *)&a, sizeof a) != 0;
    close(s);
    return busy;
}
static void radio_cmd(const char *c) {
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in a; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons(9112);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sendto(s, c, strlen(c), 0, (struct sockaddr *)&a, sizeof a);
    close(s);
}
static int has_music(void) {
    DIR *d = opendir(MUSIC_DIR);
    if (!d) return 0;
    struct dirent *e; int yes = 0;
    while (!yes && (e = readdir(d))) {
        const char *x = strrchr(e->d_name, '.');
        yes = e->d_type == DT_DIR ? e->d_name[0] != '.' && strcmp(e->d_name, "covers") != 0 :
              x && (!strcasecmp(x, ".mp3") || !strcasecmp(x, ".flac") || !strcasecmp(x, ".wav") || !strcasecmp(x, ".ogg"));
    }
    closedir(d);
    return yes;
}
static void player_start(void) {                  /* its own process, through the ELF loader on port 9021 */
    if (udp_busy(9118)) return;                   /* already running (it holds this port) */
    int s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons(9021);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    size_t off = 0;
    if (s >= 0 && !connect(s, (struct sockaddr *)&a, sizeof a))
        while (off < sizeof RADIO_PLAYER) {
            ssize_t k = write(s, RADIO_PLAYER + off, sizeof RADIO_PLAYER - off);
            if (k <= 0) break;
            off += (size_t)k;
        }
    if (s >= 0) close(s);
    lg("Radio: music player %s (%zu of %zu bytes)", off == sizeof RADIO_PLAYER ? "sent to the loader" : "NOT started", off, sizeof RADIO_PLAYER);
    if (off != sizeof RADIO_PLAYER) notify("Custom radio: player not started (ELF loader on port 9021?)");
}

/* the station in the radio object's list; returns the number of stations */
static int station_find(uint64_t base, uint64_t *obj, uint64_t *st, uint64_t *as) {
    uint32_t count = 0; static uint64_t list[256];
    *obj = 0;
    if (h_rd(base + RADIO_OBJ, obj, 8) || !*obj || h_rd(*obj + 0x840, &count, 4) || !count || count > 256 ||
        h_rd(*obj + 0x40, list, 8ull * count)) return -1;
    for (uint32_t i = 0; i < count; i++) {
        uint64_t a = 0; uint32_t h = 0;
        if (list[i] && !h_rd(list[i] + 0x368, &a, 8) && a && !h_rd(a + 8, &h, 4) && h == RS_HASH) { *st = list[i]; *as = a; return (int)count; }
    }
    return -1;
}
/* onto the wheel: flags &= ~0x30, order after every wheel station, "list changed" */
static int station_unlock(void) {
    uint32_t count = 0, wheel = 0, maxo = 0, fl = 0, ord = 0, fx = 0; static uint64_t list[256]; uint8_t one = 1;
    if (h_rd(R.obj + 0x840, &count, 4) || h_rd(R.obj + 0x964, &wheel, 4) || !count || count > 256 || !wheel || wheel > 64 ||
        wheel > count || h_rd(R.obj + 0x40, list, 8ull * count)) { lg("Radio: station list not as expected (%u, wheel %u)", count, wheel); return -1; }
    for (uint32_t i = 0; i < wheel; i++) {
        uint64_t a = 0; uint32_t o = 0;
        if (list[i] && list[i] != R.station && !h_rd(list[i] + 0x368, &a, 8) && a && !h_rd(a + 0xC, &o, 4) && o > maxo && o < 1000000) maxo = o;
    }
    if (h_rd(R.asset + 1, &fl, 4) || h_rd(R.asset + 0xC, &ord, 4) || h_rd(R.asset + 0x2C, &fx, 4)) return -1;
    uint32_t nfl = fl & ~0x30u, nord = ord > maxo ? ord : maxo + 1000, nofx = 0xFFFFFFFFu;
    if (nfl != fl) { R.fl = fl; R.ord = ord; R.fx = fx; R.changed = 1; }
    int r = 0;
    if (nfl != fl) r |= h_wr(R.asset + 1, &nfl, 4);
    if (nord != ord) r |= h_wr(R.asset + 0xC, &nord, 4);
    if (fx == FX_REF) r |= h_wr(R.asset + 0x2C, &nofx, 4);
    r |= h_wr(R.obj + 0x978, &one, 1);
    lg("Radio: station on the wheel (%u stations, wheel %u, flags %08x -> %08x, order %u -> %u, rc %d)", count, wheel, fl, nfl, ord, nord, r);
    return r;
}
/* state first, then the cave, then the one pointer that leads to it */
static int audio_install(uint64_t base) {
    static const char *const libs[] = { "libSceLibcInternal.sprx", "libc.prx", "libSceLibcInternal.prx" };
    uint32_t h = 0; uint64_t mal = 0;
    for (int i = 0; i < 3 && !mal; i++)
        if (!kernel_dynlib_handle(g_pid_of_game, libs[i], &h) && h) {
            intptr_t m = kernel_dynlib_dlsym(g_pid_of_game, h, "malloc");
            if (m > 0) mal = (uint64_t)m;
        }
    if (!mal) { lg("Radio: malloc not found in the game"); return -1; }
    uint64_t slot = 0, cave = base + RI_CAVE;
    if (phys_rw(base + RI_VT, &slot, 8, 0) || (slot != base + RI_GENF && slot != cave)) { lg("Radio: wave player slot not as expected"); return -1; }
    static uint8_t cur[sizeof RI_CODE];
    if (phys_rw(base + RI_CAVE, cur, sizeof cur, 0)) return -1;
    if (memcmp(cur, RI_CODE, sizeof cur))
        for (size_t i = 0; i < sizeof cur; i++) if (cur[i]) { lg("Radio: audio cave area not free"); return -1; }
    uint32_t ver = 0, magic = 0x44415249u, target = 0xFFFF; float gain = 1.0f / 32768.0f;
    static const uint8_t zero[0x80];
    phys_rw(base + RI_ST + 0x2C, &ver, 4, 0);
    if (ver != magic) {                                   /* new game: clear state and bitmap (a ring once made stays) */
        if (put_mem(g_pid_of_game, base + RI_ST, zero, sizeof zero) || put_mem(g_pid_of_game, base + RI_BM, zero, sizeof zero) ||
            put_mem(g_pid_of_game, base + RI_ST + 0x20, &gain, 4)) return -1;
    }
    if (put_mem(g_pid_of_game, base + RI_ST, &mal, 8) || put_mem(g_pid_of_game, base + RI_ST + 0x18, &target, 4) ||
        put_mem(g_pid_of_game, base + RI_ST + 0x2C, &magic, 4)) return -1;
    if (put_mem(g_pid_of_game, base + RI_CAVE, RI_CODE, sizeof RI_CODE) || phys_rw(base + RI_CAVE, cur, sizeof cur, 0) ||
        memcmp(cur, RI_CODE, sizeof cur)) return -1;
    if (put_mem(g_pid_of_game, base + RI_VT, &cave, 8) || phys_rw(base + RI_VT, &slot, 8, 0) || slot != cave) return -1;
    return 0;
}
/* a code site: cave first, then the jump; only over bytes we know */
static int code_bytes(uint64_t va, const uint8_t *b, size_t n) {
    uint8_t chk[64];
    return n > sizeof chk || put_mem(g_pid_of_game, va, b, n) || phys_rw(va, chk, n, 0) || memcmp(chk, b, n) ? -1 : 0;
}
static int cave_free(uint64_t va, const uint8_t *a, const uint8_t *b, size_t n) {   /* empty, a or b */
    uint8_t cur[64];
    if (n > sizeof cur || phys_rw(va, cur, n, 0)) return 0;
    if (!memcmp(cur, a, n) || (b && !memcmp(cur, b, n))) return 1;
    for (size_t i = 0; i < n; i++) if (cur[i]) return 0;
    return 1;
}
/* the station's own song line stays empty under "Custom": "current track" answers NULL for this station
   (all 19 callers check for NULL, as in 01.002.001) */
static void song_line_hide(uint64_t base) {
    uint8_t site[sizeof TRACK_ORIG];
    if (put_mem(g_pid_of_game, base + BLANK_ST, &R.station, 8) || phys_rw(base + TRACK_SITE, site, sizeof site, 0)) return;
    if (!memcmp(site, TRACK_BLANKJ, sizeof site)) return;
    if (memcmp(site, TRACK_ORIG, sizeof site) || !cave_free(base + BLANKC, BLANK_CODE, NULL, sizeof BLANK_CODE) ||
        code_bytes(base + BLANKC, BLANK_CODE, sizeof BLANK_CODE) || code_bytes(base + TRACK_SITE, TRACK_BLANKJ, sizeof site))
        lg("Radio: the station's own song line stays (site not as expected)");
}
/* catch the game's text object for the station name: one hook on the text lookup. It goes in once and stays, so no
   code is rewritten while the wheel is busy asking for texts. */
static void name_hook(uint64_t base) {
    uint8_t site[8];
    if (R.cap || phys_rw(base + NAMES_SITE, site, 8, 0)) return;
    const uint8_t *code = !memcmp(site, NAMES_MENUJ, 8) ? CAP_MENU : !memcmp(site, NAMES_ORIG, 8) ? CAP_PLAIN : NULL;
    static const uint8_t zero[8];
    R.cap = -1;
    if (!memcmp(site, NAMES_CAPJ, 8)) { R.cap = 1; return; }          /* left by an earlier run */
    if (!code || !cave_free(base + CAPC, CAP_MENU, CAP_PLAIN, sizeof CAP_MENU) || code_bytes(base + CAP_RES, zero, 8) ||
        code_bytes(base + CAPC, code, sizeof CAP_MENU) || code_bytes(base + NAMES_SITE, NAMES_CAPJ, 8)) {
        lg("Radio: name hook not installed: the station keeps its own name"); return;
    }
    R.cap = 1;
}
static void name_unhook(uint64_t base) {          /* back to what the site was: the menu's jump, or the game's bytes */
    uint8_t site[8], cave[sizeof CAP_MENU];
    if (phys_rw(base + NAMES_SITE, site, 8, 0) || memcmp(site, NAMES_CAPJ, 8) || phys_rw(base + CAPC, cave, sizeof cave, 0)) return;
    code_bytes(base + NAMES_SITE, !memcmp(cave, CAP_MENU, sizeof cave) ? NAMES_MENUJ : NAMES_ORIG, 8);
}
/* "Custom" + our song title on the wheel, written inside the game's own string (never longer than it, no pointer changes) */
static void label_tick(uint64_t base) {
    uint64_t obj = 0, str = 0; char cur[sizeof OWN_NAME] = { 0 }, t[sizeof OWN_NAME] = "Custom", song[96] = { 0 };
    if (R.cap != 1 || phys_rw(base + CAP_RES, &obj, 8, 0) || !obj || h_rd(obj + 8, &str, 8) || !str || h_rd(str, cur, sizeof cur)) return;
    int mine = str == R.text && !strncmp(cur, R.label, sizeof cur);
    if (!mine && memcmp(cur, OWN_NAME, sizeof OWN_NAME)) return;            /* not (or no longer) the station's name */
    phys_rw(base + SONG_STG, song, sizeof song - 1, 0);
    const char *title = strstr(song, "~n~");
    if (title) {
        title += 3;
        const char *end = strstr(title, "~n~");
        size_t room = sizeof t - 1 - 9, n = end ? (size_t)(end - title) : strlen(title);     /* 9: "Custom~n~" */
        if (n > room) { n = room; while (n && ((unsigned char)title[n] & 0xC0) == 0x80) n--; }   /* whole UTF-8 characters */
        while (n && (title[n - 1] == '~' || title[n - 1] == ' ' || title[n - 1] == '(')) n--;
        if (n) snprintf(t, sizeof t, "Custom~n~%.*s", (int)n, title);
    }
    if (mine && !strcmp(t, R.label)) return;
    if (kernel_proc_copyin(g_pid_of_game, t, (intptr_t)str, strlen(t) + 1)) return;
    if (str != R.text) lg("Radio: station shown as \"Custom\"");
    R.text = str; strcpy(R.label, t);
}
/* While Custom plays: D-pad Left held (the radio wheel) + R2 / L2, or L3 + D-pad Right / Left (console-checked bits) */
static void skip_tick(uint64_t base) {
    uint32_t h = 0; uint8_t on = 0; uint64_t cur = 0;
    if (R.game != g_cr3 || h_rd(base + PAD_HELD, &h, 4)) return;
    uint32_t was = R.pad_last; R.pad_last = h;
    if (R.lock) R.lock--;
    if (R.lock || h_rd(R.obj + 0xF68, &cur, 8) || cur != R.station || h_rd(R.obj + 0x1008, &on, 1) || on != 1) return;
    int l3 = h & 0x200, wheel = !l3 && (h & 0x8000);
    int next = l3 ? (h & 0x2000) && (was & 0x2200) != 0x2200 : wheel && (h & 2) && !(was & 2);
    int prev = l3 ? (h & 0x8000) && (was & 0x8200) != 0x8200 : wheel && (h & 1) && !(was & 1);
    if (next || prev) { radio_cmd(next ? "next" : "prev"); R.lock = 8; lg("Radio: %s song (pad %04x)", next ? "next" : "previous", h); }
}

/* switched off in the menu: everything back as far as possible (the station leaves the wheel) */
static void radio_off(uint64_t base) {
    uint64_t slot = 0, orig = base + RI_GENF, o2, st, as;
    uint8_t one = 1, site[sizeof TRACK_ORIG];
    if (R.state == 1) {
        radio_cmd("pause");
        if (!phys_rw(base + RI_VT, &slot, 8, 0) && slot == base + RI_CAVE) put_mem(g_pid_of_game, base + RI_VT, &orig, 8);
        char cur[sizeof OWN_NAME] = { 0 };
        if (R.text && !h_rd(R.text, cur, sizeof cur) && !strncmp(cur, R.label, sizeof cur))
            kernel_proc_copyin(g_pid_of_game, OWN_NAME, (intptr_t)R.text, sizeof OWN_NAME);
        if (!phys_rw(base + TRACK_SITE, site, sizeof site, 0) && !memcmp(site, TRACK_BLANKJ, sizeof site))
            code_bytes(base + TRACK_SITE, TRACK_ORIG, sizeof site);
        name_unhook(base);
        if (R.changed && station_find(base, &o2, &st, &as) > 0 && st == R.station) {
            h_wr(as + 1, &R.fl, 4); h_wr(as + 0xC, &R.ord, 4);
            if (R.fx == FX_REF) h_wr(as + 0x2C, &R.fx, 4);
            h_wr(o2 + 0x978, &one, 1);
        }
        lg("Radio: off");
    }
    R.state = 0; R.stable = 0; R.playing = 0; R.cap = 0; R.text = 0; R.changed = 0;
}

/* every 100 ms */
static void radio_tick(uint64_t base, int wanted) {
    static int tick;
    tick++;
    if (R.game != g_cr3) { memset(&R, 0, sizeof R); R.game = g_cr3; R.target = 0xFFFF; }
    if (!wanted) { if (R.state) radio_off(base); return; }
    if (R.state < 0) return;
    if (R.state == 0) {                           /* wait for a loaded save and a radio list unchanged for 5 s */
        if (tick % 10) return;
        uint64_t obj = 0, st = 0, as = 0, ped = 0;
        int n = station_find(base, &obj, &st, &as);
        h_rd(base + PED_PTR, &ped, 8);
        R.stable = n > 0 && ped && obj == R.last_obj ? R.stable + 1 : 0;
        R.last_obj = obj;
        if (R.stable < 5) return;
        if (!has_music()) { lg("Radio: no music in " MUSIC_DIR ": station not added"); R.state = -1; return; }
        R.obj = obj; R.station = st; R.asset = as;
        if (audio_install(base) || station_unlock()) { notify("Custom radio: could not set up (see payload.log)"); R.state = -1; return; }
        name_hook(base);
        song_line_hide(base);
        player_start();
        R.state = 1;
        notify("Custom radio ready");
        return;
    }
    skip_tick(base);                              /* also called 50 ms later by game_loop */
    label_tick(base);
    if (tick % 5) return;
    uint64_t obj = 0, st = 0, as = 0; uint32_t fl = 0, ver = 0, v;
    if (station_find(base, &obj, &st, &as) > 0 && (obj != R.obj || st != R.station || (!h_rd(as + 1, &fl, 4) && (fl & 0x30)))) {
        R.obj = obj; R.station = st; R.asset = as; R.changed = 0;
        lg("Radio: the game rebuilt its radio list: setting the station up again");
        station_unlock();
        song_line_hide(base);
    }
    if (!phys_rw(base + RI_ST + 0x2C, &ver, 4, 0) && ver != 0x44415249u) { lg("Radio: audio state cleared: written again"); audio_install(base); R.target = 0xFFFF; }
    uint16_t id = 0xFFFF;
    if (!h_rd(R.station + 8, &id, 2) && id != 0xFFFF && id != R.target) { R.target = id; v = id; put_mem(g_pid_of_game, base + RI_ST + 0x18, &v, 4); }
    int up = udp_busy(9118);
    if (up && R.playing < 1) R.playing = 1;       /* give a player that just started a moment */
    else if (up && R.playing == 1) { radio_cmd("resume"); R.playing = 2; lg("Radio: player resume"); }
    else if (!up) R.playing = 0;
}
