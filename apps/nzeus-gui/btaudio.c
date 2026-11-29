/* btaudio.c - sound to Bluetooth headphones and speakers (see btaudio.h). */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include "bgjob.h"
#include "btaudio.h"
#include "nzeus_tick.h"
#include "settings.h"

#define BT_BIN NZ_DIR "/bin/nzeus-bt"
/* the first line of the ALSA setting we write: only a file with it is ever removed */
#define ASOUND_MARK "# NZEUS Deck: written by Settings > Sound > Output (Bluetooth headphones)."

const char *btaudio_state_path = "/tmp/nzeus-bt-audio.state";
const char *btaudio_sock_path = "/tmp/nzeus-bt-audio.sock";
const char *btaudio_volume_path = "/tmp/nzeus-bt-audio.volume";
#ifdef NZ_TESTING
const char *btaudio_asound_path = "/tmp/nzeus-test-asound.conf";   /* (never the PC's own /etc) */
#else
const char *btaudio_asound_path = "/etc/asound.conf";
#endif

static BgJob svc;                          /* the service, when this Deck started it */
static char out_addr[18], out_name[40];    /* the chosen output ("" = speaker) */
static char state[16], why[120];
static int svc_pid;                        /* the service's pid (from its state file) */
static uint32_t last_read, last_start;
static int started_once;
static int sock_fd = -1;                   /* where btaudio_copy sends from */

/* exactly AA:BB:CC:DD:EE:FF: safe to put into a command */
static int valid_addr(const char *s)
{
    if (!s || strlen(s) != 17) return 0;
    for (int i = 0; i < 17; i++) {
        char c = s[i];
        int hex = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f');
        if (i % 3 == 2 ? c != ':' : !hex) return 0;
    }
    return 1;
}

/* ---------- the ALSA setting for other programs ---------- */
/* While headphones are chosen, every program that plays through ALSA's
 * "default" device (Retro Games, aplay...) plays on the speaker as always
 * AND sends a copy through "nzeus-bt feed" to the audio service. The speaker
 * keeps the time; the service switches the speaker off while the headphones
 * play. If this file is ever left behind, programs still play normally. */
static void write_asound(void)
{
    char tmp[200];
    snprintf(tmp, sizeof tmp, "%s.new", btaudio_asound_path);
    FILE *f = fopen(tmp, "w");
    if (!f) return;                        /* (read-only root: then only the Deck's own sound goes) */
    fprintf(f, ASOUND_MARK "\n"
               "# Programs' sound goes to the speaker as always AND, through \"nzeus-bt feed\",\n"
               "# to the headphones. Choosing \"Speaker\" again removes this file.\n"
               "pcm.!default {\n"
               "    type plug\n"
               "    slave {\n"
               "        pcm \"nzeus_bt_tee\"\n"
               "        format S16_LE\n"
               "        rate 44100\n"
               "        channels 2\n"
               "    }\n"
               "}\n"
               "pcm.nzeus_bt_tee {\n"
               "    type file\n"
               "    slave.pcm \"hw:0,0\"\n"
               "    file \"|exec %s feed\"\n"
               "    format \"raw\"\n"
               "}\n"
               "ctl.!default {\n"
               "    type hw\n"
               "    card 0\n"
               "}\n", BT_BIN);
    if (fclose(f) == 0) rename(tmp, btaudio_asound_path);
    else remove(tmp);
}

static void remove_asound(void)
{
    char line[120] = "";
    FILE *f = fopen(btaudio_asound_path, "r");
    if (!f) return;
    if (!fgets(line, sizeof line, f)) line[0] = 0;
    fclose(f);
    if (!strncmp(line, ASOUND_MARK, strlen(ASOUND_MARK))) remove(btaudio_asound_path);   /* (only ours) */
}

/* ---------- the service ---------- */
static void read_state(void)
{
    char line[160];
    int pid = 0;
    state[0] = why[0] = 0;
    FILE *f = fopen(btaudio_state_path, "r");
    if (f) {
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            if (!strncmp(line, "state=", 6)) snprintf(state, sizeof state, "%.15s", line + 6);
            else if (!strncmp(line, "why=", 4)) snprintf(why, sizeof why, "%.119s", line + 4);
            else if (!strncmp(line, "pid=", 4)) pid = atoi(line + 4);
        }
        fclose(f);
    }
    /* a state file of a service that has died says nothing */
    if (pid > 0 && kill(pid, 0) != 0 && errno == ESRCH) { state[0] = why[0] = 0; pid = 0; }
    svc_pid = pid;
}

static void stop_service(void)
{
    if (bgjob_running(&svc)) bgjob_stop(&svc);   /* (SIGTERM: it switches the speaker back on) */
    else if (svc_pid > 0) kill(svc_pid, SIGTERM);
    svc_pid = 0;
    state[0] = why[0] = 0;
}

static void start_service(void)
{
    char cmd[200];
    if (!valid_addr(out_addr) || bgjob_running(&svc)) return;
    snprintf(cmd, sizeof cmd, "exec " BT_BIN " audio %s", out_addr);
    last_start = nzeus_tick_ms();
    started_once = 1;
    bgjob_start(&svc, cmd, "/tmp/nzeus-bt-audio.log");
}

void btaudio_close(void)
{
    read_state();
    if (out_addr[0]) stop_service();                /* (it starts again with the Deck) */
}

void btaudio_poll(void)
{
    uint32_t now = nzeus_tick_ms();
    if (bgjob_running(&svc)) bgjob_poll(&svc);      /* (collects it when it ended) */
    if (now - last_read < 1000 && last_read) return;
    last_read = now;
    read_state();
    /* headphones chosen but no service running (first start, or it ended): start it */
    if (out_addr[0] && !svc_pid && !bgjob_running(&svc) && (!started_once || now - last_start > 5000))
        start_service();
}

/* ---------- choosing the output ---------- */
int btaudio_set_output(const char *addr, const char *name)
{
    if (addr && addr[0] && !valid_addr(addr)) return -1;
    read_state();
    if (!addr || !addr[0]) {                        /* the speaker */
        stop_service();
        remove_asound();
        out_addr[0] = out_name[0] = 0;
    } else {
        if (strcmp(addr, out_addr)) stop_service(); /* (other headphones: a fresh service) */
        snprintf(out_addr, sizeof out_addr, "%s", addr);
        snprintf(out_name, sizeof out_name, "%s", name && name[0] ? name : addr);
        write_asound();
        if (!svc_pid) start_service();
    }
    settings_set("audio_out", out_addr);
    settings_set("audio_out_name", out_name);
    last_read = 0;                                  /* (read the state again at the next poll) */
    return 0;
}

void btaudio_init(void)
{
    const char *a = settings_get("audio_out", ""), *n = settings_get("audio_out_name", "");
    btaudio_set_volume(settings_get_int("volume", 70));
    if (valid_addr(a)) {
        snprintf(out_addr, sizeof out_addr, "%s", a);
        snprintf(out_name, sizeof out_name, "%s", n[0] ? n : a);
        write_asound();                             /* (the service starts at the first poll) */
    } else {
        out_addr[0] = out_name[0] = 0;
        remove_asound();                            /* (a setting left from before a crash) */
    }
    last_read = 0;
}

const char *btaudio_output(void) { return out_addr; }
const char *btaudio_output_name(void) { return out_name; }
int btaudio_active(void) { return out_addr[0] != 0; }
int btaudio_playing(void) { return out_addr[0] && !strcmp(state, "streaming"); }
const char *btaudio_state(void) { return state; }
const char *btaudio_why(void) { return why; }

void btaudio_set_volume(int percent)
{
    FILE *f = fopen(btaudio_volume_path, "w");
    if (!f) return;
    fprintf(f, "%d\n", percent < 0 ? 0 : percent > 100 ? 100 : percent);
    fclose(f);
}

/* A copy of the Deck's own sound for the service. Never waits: if nobody
 * listens (or it is busy), the copy is simply dropped - the speaker still
 * has the sound. Pieces of at most 1024 samples (the service reads 4 KB). */
void btaudio_copy(const int16_t *frames, size_t count)
{
    struct sockaddr_un sa;
    if (!out_addr[0] || !count) return;
    if (sock_fd < 0) {
        sock_fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (sock_fd < 0) return;
    }
    memset(&sa, 0, sizeof sa);
    sa.sun_family = AF_UNIX;
    snprintf(sa.sun_path, sizeof sa.sun_path, "%s", btaudio_sock_path);
    while (count > 0) {
        size_t n = count > 1024 ? 1024 : count;
        sendto(sock_fd, frames, n * 4, MSG_DONTWAIT | MSG_NOSIGNAL, (struct sockaddr *)&sa, sizeof sa);
        frames += n * 2;
        count -= n;
    }
}
