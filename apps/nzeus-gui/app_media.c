/* app_media.c - the NZEUS Media app: a music player (WAV, MP3), videos (full
 * screen, MPlayer) and a door to the Images app.
 *
 * Music (the list Media opens on):
 *   A           play the song (or pause/continue the one playing)
 *   START       pause / continue          LEFT/RIGHT  10 seconds back / forward
 *   L1/R1       previous / next song      X           volume
 *   B           back (the music stops)
 * Songs: WAV and MP3 files in  music/  Music/  nzeus/music/  and the SD card's top folder.
 *
 * Videos (the "Videos" row): MP4, MKV, AVI, WebM and MOV files in a "videos"
 * folder (any capitals) or the top folder of: the Deck's folder, the SD card's
 * PC part (/sdcard, what a PC sees) and a USB stick; also nzeus/videos.
 *   A           play it full screen          B           back to the music
 * A video plays full screen: the Deck hands the screen to nzeus/bin/nzeus-video
 * (MPlayer, core/deck-modern) through hw_fullscreen_run and waits until it ends.
 * In the video: A pause, LEFT/RIGHT 10 s, L1/R1 1 minute, UP/DOWN volume,
 * X/Y the time, B or START stop (back to this list).
 * MPlayer is not part of the system image (about 80 MB to download, 320 MB on
 * the card): until it is installed, the list offers it from the App Store.
 * This console has no graphics chip: small videos (up to 640 x 480, e.g. MP4 /
 * H.264 at SD size) play best; bigger ones are shrunk and may stutter. */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <sys/stat.h>
#include "lvgl.h"
#include "apps.h"
#include "appstore.h"
#include "audio.h"
#include "fsops.h"
#include "home.h"
#include "hw.h"
#include "icons.h"
#include "nzlist.h"
#include "nzui.h"
#include "settings.h"
#include "theme.h"
#include "ui.h"

#define MAX_SONGS 128
#define MAX_VIDEOS 64
#define FIRST_SONG 2                      /* row 0 is "Pictures", row 1 "Videos" */
#define VIDEO_PACKAGE "mplayer"           /* the App Store's name for the video player */

/* Where the video player and its launcher are, the SD card's PC part, and how
 * a USB stick is found (the PC tests point these at fakes). */
const char *media_player_path = "/usr/bin/mplayer";
const char *media_video_launcher = NZ_DIR "/bin/nzeus-video";
const char *media_card_dir = "/sdcard";
int (*media_usb_mount)(char *out, size_t n) = fs_usb_mount_point;

enum { VIEW_MUSIC, VIEW_VIDEOS };
enum { PLAYER_READY, PLAYER_MISSING, PLAYER_CANT };   /* can a video be played here? */

static struct {
    lv_obj_t *icon, *title, *info, *bar, *time, *note, *hint_bar, *hints;
    NzList *list;
    char (*paths)[256];                   /* the songs found: borrowed while the app is open (32 KB) */
    int cap;                              /* how many fit (0 = no memory for the list) */
    int count, current;                   /* current: the song loaded (-1 none) */
    char (*videos)[256];                  /* the videos found (16 KB, made when the Videos list opens) */
    int vcap, vcount;
    int view;                             /* VIEW_MUSIC or VIEW_VIDEOS */
    int starting;                         /* the video about to start (index), -1 = none */
    lv_timer_t *timer, *start;
} M;
static char pending[256];                 /* app_media_open: a song to play when Media opens */
static char pending_video[256];           /* app_media_open_video: a video to play when Media opens */
static char last_result[120];             /* how the last video went (tests) */

static int path_cmp(const void *a, const void *b) { return strcmp((const char *)a, (const char *)b); }

static void scan_dir(const char *dir, int depth)
{
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && M.count < M.cap) {
        if (e->d_name[0] == '.') continue;
        char p[512];
        if (snprintf(p, sizeof p, "%s/%s", dir, e->d_name) >= (int)sizeof M.paths[0]) continue;
        struct stat st;
        if (stat(p, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) { if (depth > 0) scan_dir(p, depth - 1); continue; }
        if (fs_is_audio_file(e->d_name)) memcpy(M.paths[M.count++], p, strlen(p) + 1);
    }
    closedir(d);
}

static const char *base(const char *p) { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }

static void fmt_time(char *b, size_t n, double s)
{
    int t = (int)(s + 0.5);
    snprintf(b, n, "%d:%02d", t / 60, t % 60);
}

/* ---------- videos: finding them ---------- */

/* the videos in folder dir (and its folders, `depth` levels down) */
static void scan_videos_in(const char *dir, int depth)
{
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && M.vcount < M.vcap) {
        if (e->d_name[0] == '.') continue;
        char p[512];
        if (snprintf(p, sizeof p, "%s/%s", dir, e->d_name) >= (int)sizeof M.videos[0]) continue;
        struct stat st;
        if (stat(p, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) { if (depth > 0) scan_videos_in(p, depth - 1); continue; }
        if (S_ISREG(st.st_mode) && fs_is_video_file(e->d_name)) memcpy(M.videos[M.vcount++], p, strlen(p) + 1);
    }
    closedir(d);
}

/* a place's top folder: its videos, and the ones in its "videos" folder (any
 * capitals: on the card's FAT part videos/ and Videos/ are the same folder, so
 * it is looked at once) */
static void scan_video_root(const char *root)
{
    DIR *d = opendir(root);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && M.vcount < M.vcap) {
        if (e->d_name[0] == '.') continue;
        char p[512];
        if (snprintf(p, sizeof p, "%s/%s", root, e->d_name) >= (int)sizeof M.videos[0]) continue;
        struct stat st;
        if (stat(p, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) { if (!strcasecmp(e->d_name, "videos")) scan_videos_in(p, 2); continue; }
        if (S_ISREG(st.st_mode) && fs_is_video_file(e->d_name)) memcpy(M.videos[M.vcount++], p, strlen(p) + 1);
    }
    closedir(d);
}

/* all the places, A to Z */
static void scan_videos(void)
{
    char usb[256];
    M.vcount = 0;
    if (!M.videos) return;
    scan_video_root(NZ_SDCARD);                            /* the Deck's own folder */
    scan_video_root(NZ_DIR);                               /* nzeus/videos */
    scan_video_root(media_card_dir);                       /* the card's PC part */
    if (media_usb_mount && media_usb_mount(usb, sizeof usb)) scan_video_root(usb);   /* a USB stick */
    qsort(M.videos, M.vcount, sizeof M.videos[0], path_cmp);
}

/* where a video is, for its list row: "/videos", "SD card (PC)/videos", "USB drive/videos" */
static void place_of(const char *path, char *out, size_t n)
{
    char folder[256];
    snprintf(folder, sizeof folder, "%s", path);
    char *slash = strrchr(folder, '/');
    if (slash) *slash = 0;
    size_t card = strlen(media_card_dir);
    if (fs_path_contains(NZ_SDCARD, folder)) snprintf(out, n, "%s", folder[strlen(NZ_SDCARD)] ? folder + strlen(NZ_SDCARD) : "/");
    else if (!strncmp(folder, media_card_dir, card) && (!folder[card] || folder[card] == '/'))
        snprintf(out, n, "SD card (PC)%s", folder + card);
    else if (fs_is_usb(folder)) {
        const char *rest = strchr(folder + 7, '/');        /* (after "/media/NAME") */
        snprintf(out, n, "USB drive%s", rest ? rest : "");
    } else snprintf(out, n, "%s", folder);
}

/* can a video be played here? MPlayer installed, the launcher there, a
 * frontend that can hand over the screen */
static int player_state(void)
{
    if (!hw_fullscreen_run || access(media_video_launcher, X_OK) != 0) return PLAYER_CANT;
    if (access(media_player_path, X_OK) != 0) return PLAYER_MISSING;
    return PLAYER_READY;
}

/* the first video's row (row 0 offers the player while it is not installed) */
static int first_video(void) { return player_state() == PLAYER_MISSING ? 1 : 0; }

/* ---------- the card at the top ---------- */

/* the "now playing" card */
static void show_now(void)
{
    char a[16], b[16], t[48];
    if (M.view == VIEW_VIDEOS) {
        lv_img_set_src(M.icon, icon_get(ICON_MEDIA, 48));
        lv_obj_add_flag(M.bar, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(M.note, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text_fmt(M.time, "%d video%s", M.vcount, M.vcount == 1 ? "" : "s");
        if (M.starting >= 0) return;                       /* ("Starting ..." stays) */
        lv_label_set_text(M.title, "Videos");
        int ps = player_state();
        if (ps == PLAYER_CANT)
            lv_label_set_text(M.info, "This Deck can't play videos (nzeus-video missing: update NZEUS Deck)");
        else if (ps == PLAYER_MISSING)
            nz_button_text(M.info, "First get the video player: {accept} on the first row (App Store)");
        else if (!M.vcount)
            lv_label_set_text(M.info, "Copy videos to a  videos  folder on the SD card or a USB stick");
        else
            nz_button_text(M.info, "Pick a video and press {accept}: it plays full screen");
        return;
    }
    lv_img_set_src(M.icon, icon_get(ICON_MUSIC, 48));
    lv_obj_clear_flag(M.bar, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(M.note, LV_OBJ_FLAG_HIDDEN);
    if (M.current < 0 || !audio_loaded()) {
        lv_label_set_text(M.title, "Nothing playing");
        nz_button_text(M.info, M.count ? "Pick a song and press {accept}" : "Put WAV or MP3 files in the  music  folder");
        lv_bar_set_value(M.bar, 0, LV_ANIM_OFF);
        lv_label_set_text(M.time, "");
        return;
    }
    int rate, ch;
    audio_info(&rate, &ch);
    lv_label_set_text(M.title, base(M.paths[M.current]));
    lv_label_set_text_fmt(M.info, "%s   %s   %d Hz %s", audio_playing() ? LV_SYMBOL_PLAY " playing" : LV_SYMBOL_PAUSE " paused",
                          strstr(M.paths[M.current], ".mp3") || strstr(M.paths[M.current], ".MP3") ? "MP3" : "WAV",
                          rate, ch == 2 ? "stereo" : "mono");
    double pos = audio_position(), len = audio_length();
    lv_bar_set_value(M.bar, len > 0 ? (int)(1000 * pos / len) : 0, LV_ANIM_OFF);
    fmt_time(a, sizeof a, pos);
    fmt_time(b, sizeof b, len);
    snprintf(t, sizeof t, "%s / %s", a, b);
    lv_label_set_text(M.time, t);
}

/* the button help at the bottom, for the list shown */
static void show_hints(void)
{
    static const char *const music[] = { "A", "Play", "START", "Pause", "< >", "10 s", "L1/R1", "Song", "X", "Volume" };
    static const char *const videos[] = { "A", "Play full screen", "X", "Volume", "B", "Music" };
    if (M.hints) lv_obj_del(M.hints);
    M.hints = M.view == VIEW_VIDEOS ? nz_hints(M.hint_bar, videos, 3) : nz_hints(M.hint_bar, music, 5);
    lv_obj_center(M.hints);
}

/* ---------- music ---------- */

static void play_song(int i)
{
    char err[96];
    if (i < 0 || i >= M.count) return;
    if (audio_open(M.paths[i], err, sizeof err) != 0) { ui_toast(err); M.current = -1; show_now(); return; }
    M.current = i;
    audio_play(1);
    if (M.view == VIEW_MUSIC) nzlist_select(M.list, i + FIRST_SONG);
    show_now();
}

/* the music list: Pictures, Videos, then the songs */
static void fill_music(void)
{
    nzlist_clear(M.list);
    nzlist_add(M.list, ICON_IMAGE, "Pictures", "opens the Images app", NULL);
    nzlist_add(M.list, ICON_MEDIA, "Videos", "your videos, full screen", NULL);
    for (int i = 0; i < M.count; i++) {
        char folder[256], size[32] = "";
        snprintf(folder, sizeof folder, "%s", M.paths[i]);
        char *slash = strrchr(folder, '/');
        if (slash) *slash = 0;
        struct stat st;
        if (stat(M.paths[i], &st) == 0) fs_size_label((unsigned long long)st.st_size, size, sizeof size);
        const char *shown = fs_path_contains(NZ_SDCARD, folder) ? folder + strlen(NZ_SDCARD) : folder;
        nzlist_add(M.list, ICON_FILE_AUDIO, base(M.paths[i]), shown[0] ? shown : "/", size);
    }
}

/* ---------- videos: the list and playing one ---------- */

/* the videos list (found again each time: a USB stick may have come) */
static void fill_videos(void)
{
    nzlist_clear(M.list);
    if (!M.videos) {
        M.videos = calloc(MAX_VIDEOS, sizeof *M.videos);
        M.vcap = M.videos ? MAX_VIDEOS : 0;
        if (!M.videos) ui_toast("Not enough memory to list the videos");
    }
    scan_videos();
    if (player_state() == PLAYER_MISSING)
        nzlist_add(M.list, ICON_STORE, "Get the video player", "MPlayer from the App Store, about 80 MB to download", NULL);
    for (int i = 0; i < M.vcount; i++) {
        char place[300], size[32] = "";
        struct stat st;
        if (stat(M.videos[i], &st) == 0) fs_size_label((unsigned long long)st.st_size, size, sizeof size);
        place_of(M.videos[i], place, sizeof place);
        nzlist_add(M.list, ICON_MEDIA, base(M.videos[i]), place, size);
    }
    nzlist_select(M.list, 0);
}

static void show_view(int view)
{
    M.view = view;
    M.starting = -1;
    if (view == VIEW_VIDEOS) fill_videos();
    else {
        fill_music();
        nzlist_select(M.list, M.current >= 0 ? M.current + FIRST_SONG : (M.count ? FIRST_SONG : 0));
    }
    show_hints();
    show_now();
}

static void get_player_answer(int yes, void *ctx)
{
    (void)ctx;
    if (yes) app_appstore_open_program(VIDEO_PACKAGE);
}

/* the player has ended: say how it went (exit codes: core/deck-modern/nzeus-video) */
static void video_done(int rc)
{
    const char *msg = NULL;
    if (rc == 0) {
        snprintf(last_result, sizeof last_result, "ok");
        int v = hw_get_volume();                          /* (UP/DOWN in the video changed the card's volume) */
        if (v >= 0) settings_set_int("volume", v);
    } else if (rc == 3) msg = "The video player is not installed";
    else if (rc == 4) msg = "Could not play this video (a format MPlayer can't read?)";
    else if (rc == 5) msg = "This video is not there any more";
    else msg = "The video player could not start";
    if (msg) { snprintf(last_result, sizeof last_result, "error: %s", msg); ui_toast(msg); }
    M.starting = -1;
    if (rc == 3 || rc == 5) {                              /* MPlayer or the file gone: the list again */
        int sel = nzlist_selected(M.list);
        fill_videos();
        if (sel < nzlist_count(M.list)) nzlist_select(M.list, sel);
    }
    show_now();
}

/* (a moment after "Starting ..." was drawn) the video, full screen until it ends */
static void start_now(lv_timer_t *t)
{
    (void)t;
    M.start = NULL;                                        /* (a one-shot timer: LVGL deletes it) */
    int i = M.starting;
    if (i < 0 || i >= M.vcount || !hw_fullscreen_run) { video_done(-1); return; }
    const char *argv[] = { media_video_launcher, M.videos[i], NULL };
    video_done(hw_fullscreen_run(argv));                   /* (the Deck waits; the video has the screen) */
}

static void play_video(int i)
{
    if (i < 0 || i >= M.vcount || M.start) return;
    int ps = player_state();
    if (ps == PLAYER_CANT) { ui_toast("This Deck can't play videos (update NZEUS Deck)"); return; }
    if (ps == PLAYER_MISSING) {
        nz_confirm("The video player (MPlayer) is not installed yet.\n"
                   "Get it from the App Store? About 80 MB to download.", get_player_answer, NULL);
        return;
    }
    audio_close();                                         /* one speaker: the music stops */
    M.current = -1;
    M.starting = i;
    lv_label_set_text_fmt(M.title, "Starting %s ...", base(M.videos[i]));
    lv_label_set_text(M.info, "A few seconds. Small videos (up to 640 x 480) play best");
    /* (150 ms: this card is drawn first; MPlayer then takes a few seconds to
     * start, and the card stays on the screen meanwhile) */
    M.start = lv_timer_create(start_now, 150, NULL);
    lv_timer_set_repeat_count(M.start, 1);
}

/* ---------- the app ---------- */

static void row_activated(int row, void *ctx)
{
    (void)ctx;
    if (M.view == VIEW_VIDEOS) {
        if (row == 0 && player_state() == PLAYER_MISSING) { app_appstore_open_program(VIDEO_PACKAGE); return; }
        play_video(row - first_video());
        return;
    }
    if (row == 0) { apps_open(APP_IMAGES); return; }       /* "Pictures" */
    if (row == 1) { show_view(VIEW_VIDEOS); return; }      /* "Videos" */
    int i = row - FIRST_SONG;
    if (i == M.current && audio_loaded()) { audio_play(!audio_playing()); show_now(); }
    else play_song(i);
}

static void volume_chosen(int choice, void *ctx)
{
    (void)ctx;
    if (choice < 0) return;
    int v = 20 * (choice + 1);
    settings_set_int("volume", v);
    if (hw_set_volume(v) != 0) ui_toast("Volume: no sound device here");
}

static void tick_timer(lv_timer_t *t)
{
    (void)t;
    /* another app took the speaker (a WhatsApp voice message): our song is over,
     * and when that sound ends it must not start our next song */
    if (M.current >= 0 && audio_loaded() && strcmp(audio_path(), M.paths[M.current])) M.current = -1;
    if (audio_finished() && M.current >= 0) {             /* the song ended: the next one */
        if (M.current + 1 < M.count) play_song(M.current + 1);
        else { audio_close(); M.current = -1; }
    }
    if (M.view == VIEW_MUSIC) show_now();
}

/* Media was opened on a video (Files): play it, even outside the video folders */
static void open_pending_video(void)
{
    show_view(VIEW_VIDEOS);
    int found = -1;
    for (int i = 0; i < M.vcount; i++) if (!strcmp(M.videos[i], pending_video)) { found = i; break; }
    if (found < 0 && M.videos && M.vcount < M.vcap) {
        memcpy(M.videos[M.vcount], pending_video, sizeof M.videos[0]);
        found = M.vcount++;
        nzlist_add(M.list, ICON_MEDIA, base(pending_video), "", NULL);
    }
    pending_video[0] = 0;
    if (found >= 0) {
        nzlist_select(M.list, found + first_video());
        show_now();
        play_video(found);
    }
}

static void create(NzApp *a, lv_obj_t *root)
{
    (void)a;
    memset(&M, 0, sizeof M);
    M.current = -1;
    M.starting = -1;
    M.paths = calloc(MAX_SONGS, sizeof *M.paths);
    M.cap = M.paths ? MAX_SONGS : 0;
    if (!M.paths) ui_toast("Not enough memory to list the songs");
    th_add(root, TS_SCREEN);
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);

    lv_obj_t *card = th_box(root, TS_PANEL);               /* now playing */
    lv_obj_set_size(card, LV_PCT(100), 96);
    lv_obj_set_style_radius(card, 0, 0);
    lv_obj_set_style_border_side(card, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_shadow_width(card, 0, 0);
    M.icon = lv_img_create(card);
    lv_img_set_src(M.icon, icon_get(ICON_MUSIC, 48));
    th_add(M.icon, TS_ICON);
    lv_obj_align(M.icon, LV_ALIGN_LEFT_MID, 14, -6);
    M.title = th_label(card, "", TS_HEADING);
    lv_label_set_long_mode(M.title, LV_LABEL_LONG_DOT);
    lv_obj_set_width(M.title, LV_PCT(80));
    lv_obj_align(M.title, LV_ALIGN_TOP_LEFT, 76, 8);
    M.info = th_label(card, "", TS_SMALL);
    lv_label_set_long_mode(M.info, LV_LABEL_LONG_DOT);
    lv_obj_set_width(M.info, LV_PCT(84));
    lv_obj_align(M.info, LV_ALIGN_TOP_LEFT, 76, 38);
    M.bar = lv_bar_create(card);
    lv_bar_set_range(M.bar, 0, 1000);
    lv_obj_set_size(M.bar, LV_PCT(66), 6);
    lv_obj_align(M.bar, LV_ALIGN_BOTTOM_LEFT, 76, -14);
    th_add(M.bar, TS_BTN);
    th_add_to(M.bar, TS_BTN_ACCENT, LV_PART_INDICATOR);
    /* (the Videos list: what the buttons do in a video, where the bar is) */
    M.note = th_label(card, "In a video:  A pause   < > 10 s   ^ v volume   B stop", TS_SMALL);
    lv_obj_align(M.note, LV_ALIGN_BOTTOM_LEFT, 76, -8);
    lv_obj_add_flag(M.note, LV_OBJ_FLAG_HIDDEN);
    M.time = th_label(card, "", TS_SMALL);
    lv_obj_align(M.time, LV_ALIGN_BOTTOM_RIGHT, -12, -8);

    M.list = nzlist_create(root, 0);
    lv_obj_set_width(nzlist_obj(M.list), LV_PCT(100));
    lv_obj_set_flex_grow(nzlist_obj(M.list), 1);
    nzlist_on_activate(M.list, row_activated, NULL);
    scan_dir(NZ_SDCARD, 0);
    scan_dir(NZ_SDCARD "/music", 2);
    scan_dir(NZ_SDCARD "/Music", 2);
    scan_dir(NZ_DIR "/music", 2);
    qsort(M.paths, M.count, sizeof M.paths[0], path_cmp);

    M.hint_bar = th_box(root, TS_BAR);
    lv_obj_set_size(M.hint_bar, LV_PCT(100), 26);
    show_view(VIEW_MUSIC);

    if (pending[0]) {                                      /* opened on a file (Files app) */
        for (int i = 0; i < M.count; i++) if (!strcmp(M.paths[i], pending)) { play_song(i); break; }
        if (M.current < 0 && M.count < M.cap) {        /* a file outside the music folders */
            memcpy(M.paths[M.count], pending, sizeof M.paths[0]);
            nzlist_add(M.list, ICON_FILE_AUDIO, base(pending), "", NULL);
            play_song(M.count++);
        }
        pending[0] = 0;
    }
    if (pending_video[0]) open_pending_video();            /* opened on a video (Files app) */
    show_now();
    M.timer = lv_timer_create(tick_timer, 250, NULL);
}

static int key(NzApp *a, int k)
{
    (void)a;
    if (M.start) return 1;                                 /* (a video is starting: wait) */
    if (k == NZ_KEY_X) {
        static const char *const vols[] = { "20 %", "40 %", "60 %", "80 %", "100 %" };
        nz_menu("Volume", vols, 5, volume_chosen, NULL);
        return 1;
    }
    if (M.view == VIEW_VIDEOS) {
        if (k == NZ_KEY_B) {                               /* back to the music, on the Videos row */
            show_view(VIEW_MUSIC);
            nzlist_select(M.list, 1);
            return 1;
        }
        if (k == NZ_KEY_START || k == NZ_KEY_LEFT || k == NZ_KEY_RIGHT) return 1;
        return nzlist_key(M.list, k);
    }
    switch (k) {
    case NZ_KEY_START: if (audio_loaded()) { audio_play(!audio_playing()); show_now(); } return 1;
    case NZ_KEY_LEFT:  if (audio_loaded()) { audio_seek(audio_position() - 10); show_now(); } return 1;
    case NZ_KEY_RIGHT: if (audio_loaded()) { audio_seek(audio_position() + 10); show_now(); } return 1;
    case NZ_KEY_L:     if (M.current > 0) play_song(M.current - 1); return 1;
    case NZ_KEY_R:     if (M.current + 1 < M.count) play_song(M.current + 1); return 1;
    default: return nzlist_key(M.list, k);
    }
}

static void destroy(NzApp *a)
{
    (void)a;
    audio_close();                                         /* closing Media stops the music */
    if (M.timer) lv_timer_del(M.timer);
    if (M.start) lv_timer_del(M.start);
    nzlist_free(M.list);
    free(M.paths);                                         /* the lists' memory goes back */
    free(M.videos);
    memset(&M, 0, sizeof M);
}

/* Play one file (the Files app calls this). */
int app_media_open(const char *path)
{
    snprintf(pending, sizeof pending, "%s", path);
    NzApp *a = apps_get(APP_MEDIA);
    if (a && a->root) apps_close(a);
    return apps_open(APP_MEDIA);
}

/* Play one video full screen (the Files app calls this). */
int app_media_open_video(const char *path)
{
    snprintf(pending_video, sizeof pending_video, "%s", path);
    NzApp *a = apps_get(APP_MEDIA);
    if (a && a->root) apps_close(a);
    return apps_open(APP_MEDIA);
}

/* Media's Videos list (the App Store opens it after installing the player) */
int app_media_open_videos(void)
{
    if (!apps_open(APP_MEDIA) || !M.list) return 0;      /* (already open: it comes to the front) */
    show_view(VIEW_VIDEOS);
    return 1;
}

/* for tests */
int app_media_song_count(void) { return M.count; }
int app_media_video_count(void) { return M.vcount; }
int app_media_in_videos(void) { return M.list && M.view == VIEW_VIDEOS; }
int app_media_video_starting(void) { return M.start != NULL; }
int app_media_selected(void) { return M.list ? nzlist_selected(M.list) : -1; }
const char *app_media_video_result(void) { return last_result; }
const char *app_media_info(void) { return M.info ? lv_label_get_text(M.info) : ""; }
const char *app_media_title(void) { return M.title ? lv_label_get_text(M.title) : ""; }
const char *app_media_row(int i)          /* row i: "title | sub" ("" = no row) */
{
    static char t[600];
    lv_obj_t *a = M.list ? nzlist_title_obj(M.list, i) : NULL, *b = M.list ? nzlist_sub_obj(M.list, i) : NULL;
    snprintf(t, sizeof t, "%s | %s", a ? lv_label_get_text(a) : "", b ? lv_label_get_text(b) : "");
    return a ? t : "";
}

NzApp app_media = {
    .id = APP_MEDIA, .title = "Media", .icon = ICON_MEDIA,
    .create = create, .key = key, .destroy = destroy,
};
