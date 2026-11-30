/* a2dp.c - sound to Bluetooth headphones and speakers ("A2DP").
 *
 * A2DP sends music over two classic Bluetooth data channels, both on PSM 25
 * ("AVDTP", the audio/video transport protocol):
 *   1. the SIGNALLING channel: short commands and answers to agree how the
 *      sound is sent: DISCOVER (which sound "endpoints" do you have?),
 *      GET_CAPABILITIES (what can it play?), SET_CONFIGURATION (play SBC,
 *      44.1 kHz, joint stereo, ...), OPEN (get ready), START (sound comes);
 *   2. the MEDIA channel, opened after OPEN: the sound itself, as RTP packets
 *      (a 12-byte header with a counter and a clock) full of SBC frames (sbc.c).
 * Either side may start: we call the headphones (we are then the "initiator"),
 * or they call us after being switched on. Both ways are handled here.
 *
 * Where the sound comes from: a "datagram" socket in /tmp (audio.sock) that
 * the NZEUS Deck (and the ALSA "feed" for games, see cmd_feed) send raw
 * 44.1 kHz 16-bit stereo to. Sending never waits: if no one listens, the
 * sound just goes to the speaker as before.
 *
 * While sound goes to the headphones, the console's speaker is switched off
 * (the sound driver's "headphones" setting); it comes back as soon as they
 * disconnect: the speaker is the fallback. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include "bt.h"

/* AVDTP message types (the low 2 bits of the first byte) */
#define MSG_CMD     0
#define MSG_GREJECT 1          /* "general reject": the other side does not know the command */
#define MSG_ACCEPT  2
#define MSG_REJECT  3
/* AVDTP commands ("signal identifiers") */
#define SIG_DISCOVER      0x01
#define SIG_GET_CAPS      0x02
#define SIG_SET_CONFIG    0x03
#define SIG_GET_CONFIG    0x04
#define SIG_RECONFIGURE   0x05
#define SIG_OPEN          0x06
#define SIG_START         0x07
#define SIG_CLOSE         0x08
#define SIG_SUSPEND       0x09
#define SIG_ABORT         0x0A
#define SIG_SECURITY      0x0B
#define SIG_GET_ALL_CAPS  0x0C
#define SIG_DELAY_REPORT  0x0D
/* "service categories" inside capabilities and configurations */
#define CAT_MEDIA_TRANSPORT 0x01
#define CAT_MEDIA_CODEC     0x07
#define CAT_DELAY_REPORTING 0x08
/* error codes in a "reject" */
#define ERR_BAD_ACP_SEID   0x12
#define ERR_SEP_IN_USE     0x13
#define ERR_BAD_CATEGORY   0x17
#define ERR_UNSUPPORTED_CFG 0x29
#define ERR_BAD_STATE      0x31

#define OUR_SEID     1         /* our one endpoint: a sound SOURCE, SBC */
#define WANT_BITPOOL 53        /* "high quality" (about 330 kbit/s at 44.1 kHz) */
#define PCM_MAX      22050     /* at most 0.5 s of sound waiting (then the oldest goes) */

/* the SBC choices in a capability / configuration (A2DP spec 4.3.2) */
#define SBC_44100   0x20
#define SBC_48000   0x10
#define SBC_STEREO  0x02
#define SBC_JOINT   0x01
#define SBC_BLK16   0x10
#define SBC_SUB8    0x04
#define SBC_LOUD    0x01

/* ------------------------------------------------------------------ */
/* small things: state file, speaker, volume                          */
/* ------------------------------------------------------------------ */

/* What the NZEUS Deck reads to show "Sound: <name> (playing)":
 * /tmp/nzeus-bt-audio.state, key=value lines. */
void a2dp_state(struct a2dp *a, const char *state, const char *why)
{
    char tmp[300], a_s[18];
    FILE *f;
    if (!strcmp(a->state, state) && !strcmp(a->why, why ? why : "")) return;   /* (no change) */
    snprintf(a->state, sizeof(a->state), "%s", state);
    snprintf(a->why, sizeof(a->why), "%s", why ? why : "");
    snprintf(tmp, sizeof(tmp), "%s.new", io_runfile("audio.state"));
    f = fopen(tmp, "w");
    if (!f) return;
    addr_str(&a->peer, a_s);
    fprintf(f, "state=%s\naddr=%s\nname=%s\npid=%d\nwhy=%s\n", state, a_s, a->name, (int)getpid(), a->why);
    fclose(f);
    rename(tmp, io_runfile("audio.state"));        /* (all at once: the Deck never reads half a file) */
    printf("audio: %s%s%s\n", state, a->why[0] ? " - " : "", a->why);
    fflush(stdout);
}

/* The speaker switch: the sound driver's "headphones" setting, the same one
 * Settings > Sound > Speaker uses (nzeus-gui/hw_modern.c). Reading it gives
 * "level=L plugged_level=P in=I ..."; writing L = speaker off, "off" = on. */
static const char *speaker_file(void)
{
    const char *f = getenv("NZBT_SPEAKER_FILE");
    return f ? f : "/sys/bus/platform/devices/1880a000.audio/headphones";
}

void a2dp_speaker(struct a2dp *a, int mute)
{
    char line[96];
    int level = 0, plugged = 0, in = 0;
    FILE *f;
    if (mute == a->speaker_muted) return;
    if (!mute) {
        /* back on - but only if WE switched it off (the user may have it off for wired headphones) */
        a->speaker_muted = 0;
        f = fopen(speaker_file(), "w");
        if (f) { fputs("off\n", f); fclose(f); }
        return;
    }
    f = fopen(speaker_file(), "r");
    if (!f) return;                                /* no switch on this system: nothing to do */
    if (!fgets(line, sizeof(line), f) || sscanf(line, "level=%d plugged_level=%d in=%d", &level, &plugged, &in) != 3) {
        fclose(f);
        return;
    }
    fclose(f);
    if (in) return;                                /* already off (by the user): leave it alone */
    f = fopen(speaker_file(), "w");
    if (!f) return;
    fputs(level ? "1\n" : "0\n", f);
    if (fclose(f) == 0) a->speaker_muted = 1;
}

/* the Deck's volume (0..100), written by the Deck to /tmp/nzeus-bt-audio.volume;
 * the same curve as the console's own volume: gain = (percent / 100)^2 */
static void read_volume(struct a2dp *a)
{
    FILE *f = fopen(io_runfile("audio.volume"), "r");
    int v = 70;
    if (f) { if (fscanf(f, "%d", &v) != 1) v = 70; fclose(f); }
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    a->gain = v * v * 32768 / 10000;               /* (32768 = 1.0) */
}

/* ------------------------------------------------------------------ */
/* the sound coming in                                                */
/* ------------------------------------------------------------------ */

/* The socket the Deck and the games' "feed" send sound to. Anyone may send
 * (games may not run as root): mode 0666. */
int a2dp_pcm_socket(void)
{
    struct sockaddr_un sa;
    int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0), size = 256 * 1024;
    if (fd < 0) return -1;
    memset(&sa, 0, sizeof(sa));
    sa.sun_family = AF_UNIX;
    snprintf(sa.sun_path, sizeof(sa.sun_path), "%s", io_runfile("audio.sock"));
    unlink(sa.sun_path);
    if (bind(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) { close(fd); return -1; }
    chmod(sa.sun_path, 0666);
    setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &size, sizeof(size));   /* (room for ~0.5 s) */
    return fd;
}

/* read everything that arrived; keep it only while sound goes out.
 * Returns how many stereo samples arrived. */
static int read_pcm(struct a2dp *a, int keep)
{
    static int16_t buf[4096];
    int got = 0;
    for (;;) {
        ssize_t n = recv(a->pcm, buf, sizeof(buf), MSG_DONTWAIT);
        int frames, i;
        if (n <= 0) break;
        got += (int)(n / 4);
        if (!keep) continue;
        frames = (int)(n / 4);
        if (frames > PCM_MAX) frames = PCM_MAX;
        if (a->npcm + frames > PCM_MAX) {          /* too much waiting: drop the oldest (keeps the delay short) */
            int drop = a->npcm + frames - PCM_MAX;
            memmove(a->pcmbuf, a->pcmbuf + 2 * drop, (size_t)(a->npcm - drop) * 4);
            a->npcm -= drop;
            a->dropped += drop;
        }
        for (i = 0; i < frames * 2; i++)           /* the volume */
            a->pcmbuf[a->npcm * 2 + i] = (int16_t)(((int32_t)buf[i] * a->gain) >> 15);
        a->npcm += frames;
    }
    return got;
}

/* ------------------------------------------------------------------ */
/* the signalling channel                                             */
/* ------------------------------------------------------------------ */
struct sess {
    struct a2dp *a;
    int sig, media;
    uint8_t label;                 /* our next "transaction label" (0..15) */
    int remote_seid;               /* the headphones' endpoint we use */
    int configured, opened, streaming;
    int peer_started;              /* (ACP: they said START themselves) */
    uint8_t cfg[4];                /* the agreed SBC bytes: freq|mode, blocks|subbands|alloc, min, max bitpool */
    int omtu;                      /* the biggest media packet the channel takes */
    struct sbc_enc enc;
    uint16_t seq;
    uint32_t ts;
    long long start_tried;         /* when we last asked START (sound arrived while not playing) */
};

static int send_sig(struct sess *s, uint8_t label, int type, int sig, const uint8_t *p, int n)
{
    uint8_t buf[64];
    if (n > (int)sizeof(buf) - 2) return -1;
    buf[0] = (uint8_t)(label << 4 | type);         /* (packet type 0 = "single": not split up) */
    buf[1] = (uint8_t)sig;
    if (n) memcpy(buf + 2, p, n);
    dbg("avdtp send type=%d sig=0x%02x label=%d len=%d", type, sig, label, n);
    return send(s->sig, buf, (size_t)n + 2, MSG_NOSIGNAL) == n + 2 ? 0 : -1;
}

/* our capabilities: SBC, 44.1 kHz, stereo or joint stereo, 16 blocks, 8 subbands, loudness */
static int our_caps(uint8_t *p)
{
    static const uint8_t caps[] = {
        CAT_MEDIA_TRANSPORT, 0,
        CAT_MEDIA_CODEC, 6, 0x00 /* audio */, 0x00 /* SBC */,
        SBC_44100 | SBC_STEREO | SBC_JOINT, SBC_BLK16 | SBC_SUB8 | SBC_LOUD, 2, WANT_BITPOOL,
    };
    memcpy(p, caps, sizeof(caps));
    return (int)sizeof(caps);
}

/* checks an SBC configuration the headphones chose for us; 0 = we can play it */
static int cfg_ok(const uint8_t *c)
{
    int f = c[0] & 0xF0, m = c[0] & 0x0F;
    return f == SBC_44100 && (m == SBC_STEREO || m == SBC_JOINT) && c[1] == (SBC_BLK16 | SBC_SUB8 | SBC_LOUD) &&
           c[2] >= 2 && c[3] >= c[2] && c[3] <= 250 ? 0 : -1;
}

/* finds the SBC part of a capability / configuration list: 0 + the 4 bytes */
static int find_sbc(const uint8_t *p, int n, uint8_t out[4], int *other)
{
    int i = 0, found = -1;
    if (other) *other = 0;
    while (i + 2 <= n) {
        int cat = p[i], len = p[i + 1];
        if (i + 2 + len > n) return -1;            /* damaged */
        if (cat == CAT_MEDIA_CODEC && len >= 6 && p[i + 2] >> 4 == 0 && p[i + 3] == 0x00) {
            memcpy(out, p + i + 4, 4);
            found = 0;
        } else if (cat != CAT_MEDIA_TRANSPORT && cat != CAT_MEDIA_CODEC && cat != CAT_DELAY_REPORTING && other) {
            *other = cat;
        }
        i += 2 + len;
    }
    return found;
}

static void start_streaming(struct sess *s)
{
    if (s->streaming) return;
    s->streaming = 1;
    sbc_enc_init(&s->enc, 44100, (s->cfg[0] & 0x0F) == SBC_JOINT, s->cfg[3]);
    s->a->npcm = 0;                                /* (old sound would only add delay) */
    a2dp_speaker(s->a, 1);
    a2dp_state(s->a, "streaming", NULL);
}

static void stop_streaming(struct sess *s, const char *state)
{
    if (s->streaming) a2dp_speaker(s->a, 0);       /* the speaker is the fallback */
    s->streaming = 0;
    a2dp_state(s->a, state, NULL);
}

/* Answers a command the headphones sent us (we are the "acceptor" here). */
static void handle_cmd(struct sess *s, const uint8_t *m, int n)
{
    uint8_t label = m[0] >> 4, sig = m[1] & 0x3F, r[32];
    int seid = n >= 3 ? m[2] >> 2 : 0, other = 0, k;
    dbg("avdtp command sig=0x%02x label=%d len=%d", sig, label, n);
    switch (sig) {
    case SIG_DISCOVER:                             /* our endpoint: number 1, in use?, audio, SOURCE */
        r[0] = (uint8_t)(OUR_SEID << 2 | (s->configured ? 2 : 0));
        r[1] = 0x00;
        send_sig(s, label, MSG_ACCEPT, sig, r, 2);
        return;
    case SIG_GET_CAPS:
    case SIG_GET_ALL_CAPS:
        if (seid != OUR_SEID) { r[0] = ERR_BAD_ACP_SEID; send_sig(s, label, MSG_REJECT, sig, r, 1); return; }
        send_sig(s, label, MSG_ACCEPT, sig, r, our_caps(r));
        return;
    case SIG_SET_CONFIG: {
        uint8_t c[4];
        if (n < 4 || seid != OUR_SEID) { r[0] = 0; r[1] = ERR_BAD_ACP_SEID; send_sig(s, label, MSG_REJECT, sig, r, 2); return; }
        if (s->configured) { r[0] = 0; r[1] = ERR_SEP_IN_USE; send_sig(s, label, MSG_REJECT, sig, r, 2); return; }
        if (find_sbc(m + 4, n - 4, c, &other) != 0 || cfg_ok(c) != 0 || other) {
            r[0] = other ? (uint8_t)other : CAT_MEDIA_CODEC;
            r[1] = other ? ERR_BAD_CATEGORY : ERR_UNSUPPORTED_CFG;
            send_sig(s, label, MSG_REJECT, sig, r, 2);
            return;
        }
        memcpy(s->cfg, c, 4);
        s->remote_seid = m[3] >> 2;
        s->configured = 1;
        send_sig(s, label, MSG_ACCEPT, sig, NULL, 0);
        return;
    }
    case SIG_GET_CONFIG:
        if (!s->configured || seid != OUR_SEID) { r[0] = ERR_BAD_STATE; send_sig(s, label, MSG_REJECT, sig, r, 1); return; }
        k = 0;
        r[k++] = CAT_MEDIA_TRANSPORT; r[k++] = 0;
        r[k++] = CAT_MEDIA_CODEC; r[k++] = 6; r[k++] = 0; r[k++] = 0;
        memcpy(r + k, s->cfg, 4); k += 4;
        send_sig(s, label, MSG_ACCEPT, sig, r, k);
        return;
    case SIG_OPEN:
        if (!s->configured || s->opened || seid != OUR_SEID) { r[0] = ERR_BAD_STATE; send_sig(s, label, MSG_REJECT, sig, r, 1); return; }
        s->opened = 1;                             /* now they open the media channel to us */
        send_sig(s, label, MSG_ACCEPT, sig, NULL, 0);
        return;
    case SIG_START:
        if (!s->opened || seid != OUR_SEID) { r[0] = (uint8_t)(seid << 2); r[1] = ERR_BAD_STATE; send_sig(s, label, MSG_REJECT, sig, r, 2); return; }
        send_sig(s, label, MSG_ACCEPT, sig, NULL, 0);
        s->peer_started = 1;
        if (s->media >= 0) start_streaming(s);
        return;
    case SIG_SUSPEND:                              /* paused (e.g. on the headphones): the speaker again */
        if (!s->opened || seid != OUR_SEID) { r[0] = (uint8_t)(seid << 2); r[1] = ERR_BAD_STATE; send_sig(s, label, MSG_REJECT, sig, r, 2); return; }
        send_sig(s, label, MSG_ACCEPT, sig, NULL, 0);
        s->peer_started = 0;
        stop_streaming(s, "paused");
        return;
    case SIG_CLOSE:
    case SIG_ABORT:                                /* end of this connection's sound: forget the setup */
        send_sig(s, label, MSG_ACCEPT, sig, NULL, 0);
        stop_streaming(s, "connected");
        if (s->media >= 0) { close(s->media); s->media = -1; }
        s->configured = s->opened = s->peer_started = 0;
        return;
    case SIG_DELAY_REPORT:                         /* how late the headphones play: thanks */
        send_sig(s, label, MSG_ACCEPT, sig, NULL, 0);
        return;
    case SIG_RECONFIGURE:
        r[0] = CAT_MEDIA_CODEC; r[1] = ERR_UNSUPPORTED_CFG;
        send_sig(s, label, MSG_REJECT, sig, r, 2);
        return;
    default:                                       /* (SECURITY_CONTROL and unknown ones) */
        send_sig(s, label, MSG_GREJECT, sig, NULL, 0);
        return;
    }
}

/* Reads one signalling message: commands are answered at once; an answer is
 * returned in m (with its length). 1 = got an answer, 0 = nothing yet, -1 = channel closed. */
static int read_sig(struct sess *s, uint8_t *m, int *n, int timeout_ms)
{
    struct pollfd p = { s->sig, POLLIN, 0 };
    int r = poll(&p, 1, timeout_ms), len;
    if (r <= 0) return r < 0 && errno != EINTR ? -1 : 0;
    if (p.revents & (POLLERR | POLLHUP | POLLNVAL) && !(p.revents & POLLIN)) return -1;
    len = (int)recv(s->sig, m, 512, 0);
    if (len <= 0) return -1;
    if (len < 2 || (m[0] >> 2 & 3) != 0) return 0;  /* too short / split message (we never need those): ignore */
    if ((m[0] & 3) == MSG_CMD) { handle_cmd(s, m, len); return 0; }
    *n = len;
    return 1;
}

/* Sends a command and waits for its answer. Returns 0 = accepted (answer
 * in rsp/rlen), >0 = rejected with that error code, -1 = no answer / gone. */
static int request(struct sess *s, int sig, const uint8_t *p, int n, uint8_t *rsp, int *rlen)
{
    static uint8_t m[512];
    uint8_t label = s->label;
    long long end = now_ms() + 5000;
    int len = 0;
    s->label = (uint8_t)((s->label + 1) & 15);
    if (send_sig(s, label, MSG_CMD, sig, p, n) < 0) return -1;
    while (now_ms() < end && !*s->a->stop) {
        int r = read_sig(s, m, &len, (int)(end - now_ms()));
        if (r < 0) return -1;
        if (r == 0 || m[0] >> 4 != label || (m[1] & 0x3F) != sig) continue;   /* (not the answer to this one) */
        if ((m[0] & 3) == MSG_ACCEPT) {
            if (rsp) { memcpy(rsp, m + 2, (size_t)(len - 2)); *rlen = len - 2; }
            return 0;
        }
        if ((m[0] & 3) == MSG_GREJECT) return 0x19;   /* "not supported" */
        return len >= 3 ? m[len - 1] : 1;          /* (the error code is the last byte) */
    }
    return -1;
}

/* the media channel's biggest packet: the stream's frames must fit in it */
static void media_ready(struct sess *s)
{
    s->omtu = io_l2cap_omtu(s->media);
    if (s->omtu < 100) s->omtu = 672;
    dbg("media channel open, mtu %d", s->omtu);
}

/* We called the headphones: find their sound endpoint, set it up, start. */
static int initiate(struct sess *s, char *why, int whyn)
{
    static uint8_t rsp[512], caps[512];
    uint8_t p[32];
    int rlen = 0, i, st, best = -1, clen = 0;
    uint8_t c[4] = { 0 };

    st = request(s, SIG_DISCOVER, NULL, 0, rsp, &rlen);
    if (st) { snprintf(why, whyn, "the device did not answer (discover %d)", st); return -1; }
    for (i = 0; i + 1 < rlen && best < 0; i += 2) {
        int seid = rsp[i] >> 2, in_use = rsp[i] >> 1 & 1, media = rsp[i + 1] >> 4, sink = rsp[i + 1] >> 3 & 1;
        uint8_t q = (uint8_t)(seid << 2), sbc[4];
        if (in_use || media != 0 || !sink) continue;   /* we want: a free audio SINK (= it plays sound) */
        if (request(s, SIG_GET_CAPS, &q, 1, caps, &clen) != 0) continue;
        if (find_sbc(caps, clen, sbc, NULL) != 0) continue;
        best = seid;
        memcpy(c, sbc, 4);
    }
    if (best < 0) { snprintf(why, whyn, "the device has no free music (SBC) player"); return -1; }
    /* choose: 44.1 kHz, joint stereo (else stereo), 16 blocks, 8 subbands, loudness */
    if (!(c[0] & SBC_44100)) { snprintf(why, whyn, "the device does not play 44.1 kHz"); return -1; }
    if (!(c[0] & (SBC_JOINT | SBC_STEREO))) { snprintf(why, whyn, "the device plays mono only"); return -1; }
    if (!(c[1] & SBC_BLK16) || !(c[1] & SBC_SUB8) || !(c[1] & SBC_LOUD)) { snprintf(why, whyn, "the device's SBC settings are unusual"); return -1; }
    s->cfg[0] = SBC_44100 | (c[0] & SBC_JOINT ? SBC_JOINT : SBC_STEREO);
    s->cfg[1] = SBC_BLK16 | SBC_SUB8 | SBC_LOUD;
    s->cfg[2] = c[2] < 2 ? 2 : c[2];
    s->cfg[3] = c[3] < WANT_BITPOOL ? c[3] : WANT_BITPOOL;
    if (s->cfg[3] < s->cfg[2]) s->cfg[3] = s->cfg[2];
    p[0] = (uint8_t)(best << 2);
    p[1] = OUR_SEID << 2;
    p[2] = CAT_MEDIA_TRANSPORT; p[3] = 0;
    p[4] = CAT_MEDIA_CODEC; p[5] = 6; p[6] = 0x00; p[7] = 0x00;
    memcpy(p + 8, s->cfg, 4);
    st = request(s, SIG_SET_CONFIG, p, 12, rsp, &rlen);
    if (st) { snprintf(why, whyn, "the device refused the sound settings (error 0x%02x)", st); return -1; }
    s->remote_seid = best;
    s->configured = 1;
    p[0] = (uint8_t)(best << 2);
    st = request(s, SIG_OPEN, p, 1, rsp, &rlen);
    if (st) { snprintf(why, whyn, "the device refused to open the sound channel (error 0x%02x)", st); return -1; }
    s->opened = 1;
    s->media = io_l2cap_connect(&s->a->peer, ADDR_BREDR, PSM_AVDTP, 0, BT_SEC_MEDIUM, 10000);
    if (s->media < 0) { snprintf(why, whyn, "the sound channel did not open: %s", strerror(errno)); return -1; }
    media_ready(s);
    st = request(s, SIG_START, p, 1, rsp, &rlen);
    if (st) { snprintf(why, whyn, "the device refused to start (error 0x%02x)", st); return -1; }
    start_streaming(s);
    return 0;
}

/* ------------------------------------------------------------------ */
/* sending the sound                                                  */
/* ------------------------------------------------------------------ */
/* As many SBC frames as fit into one packet (at most 15: the header has 4
 * bits for the count), once that much sound is waiting. */
static void send_media(struct sess *s)
{
    static uint8_t pkt[2048];
    int flen = sbc_frame_len(&s->enc), per, i, len;
    per = (s->omtu - 13) / flen;
    if (per > 15) per = 15;
    if (per < 1) per = 1;
    if ((int)sizeof(pkt) < 13 + per * flen) per = (int)(sizeof(pkt) - 13) / flen;
    while (s->a->npcm >= per * SBC_FRAME_SAMPLES) {
        /* RTP header: version 2, payload type 96, counter, clock (in samples), source 1 */
        pkt[0] = 0x80; pkt[1] = 0x60;
        put_be16(pkt + 2, s->seq);
        pkt[4] = (uint8_t)(s->ts >> 24); pkt[5] = (uint8_t)(s->ts >> 16); pkt[6] = (uint8_t)(s->ts >> 8); pkt[7] = (uint8_t)s->ts;
        pkt[8] = 0; pkt[9] = 0; pkt[10] = 0; pkt[11] = 1;
        pkt[12] = (uint8_t)per;                    /* SBC header: not split, `per` frames */
        len = 13;
        for (i = 0; i < per; i++)
            len += sbc_encode(&s->enc, s->a->pcmbuf + i * SBC_FRAME_SAMPLES * 2, pkt + len);
        s->a->npcm -= per * SBC_FRAME_SAMPLES;
        memmove(s->a->pcmbuf, s->a->pcmbuf + per * SBC_FRAME_SAMPLES * 2, (size_t)s->a->npcm * 4);
        s->seq++;
        s->ts += (uint32_t)(per * SBC_FRAME_SAMPLES);
        /* never wait for the radio: a packet that does not fit now is dropped
         * (a tiny gap is better than sound that gets later and later) */
        if (send(s->media, pkt, (size_t)len, MSG_DONTWAIT | MSG_NOSIGNAL) != len) s->a->lost++;
        else s->a->sent++;
    }
}

/* ------------------------------------------------------------------ */
/* one connection                                                     */
/* ------------------------------------------------------------------ */
int a2dp_session(struct a2dp *a, int sig, int initiator)
{
    static struct sess s;
    static uint8_t m[512];
    char why[120] = "";
    long long next_volume = 0;
    int len;
    memset(&s, 0, sizeof(s));
    s.a = a;
    s.sig = sig;
    s.media = -1;
    a->npcm = 0;
    a2dp_state(a, "connected", NULL);
    if (initiator && initiate(&s, why, sizeof(why)) != 0) {
        printf("audio: %s\n", why);
        stop_streaming(&s, "waiting");
        a2dp_state(a, "waiting", why);
        if (s.media >= 0) close(s.media);
        close(sig);
        return -1;
    }
    while (!*a->stop) {
        struct pollfd p[4];
        int np = 0, r;
        p[np].fd = s.sig; p[np].events = POLLIN; p[np].revents = 0; np++;
        p[np].fd = a->pcm; p[np].events = POLLIN; p[np].revents = 0; np++;
        p[np].fd = a->lfd; p[np].events = POLLIN; p[np].revents = 0; np++;   /* (their media channel; -1 = none) */
        p[np].fd = s.media; p[np].events = 0; p[np].revents = 0; np++;      /* (only "closed" is wanted) */
        r = poll(p, np, 200);
        if (now_ms() >= next_volume) { read_volume(a); next_volume = now_ms() + 1000; }
        if (r < 0 && errno != EINTR) break;
        if (p[0].revents) {
            int got = read_sig(&s, m, &len, 0);
            if (got < 0) { strcpy(why, "the device disconnected"); break; }
        }
        if (p[3].revents & (POLLERR | POLLHUP | POLLNVAL)) {          /* the media channel closed */
            close(s.media);
            s.media = -1;
            stop_streaming(&s, "connected");
        }
        if (p[2].revents & POLLIN) {               /* a call on PSM 25: their media channel? */
            bdaddr_t peer;
            int fd = io_l2cap_accept(a->lfd, &peer);
            if (fd >= 0) {
                if (s.opened && s.media < 0 && addr_eq(&peer, &a->peer)) {
                    s.media = fd;
                    media_ready(&s);
                    if (s.peer_started) start_streaming(&s);
                } else close(fd);                  /* (someone else, or not expected now) */
            }
        }
        /* Sound arrives, the channel is open but not playing (they called us
         * and did not say START, or they paused): we say START - we are the source */
        if (read_pcm(a, s.streaming) > 0 && !s.streaming && s.opened && s.media >= 0 && now_ms() - s.start_tried > 2000) {
            uint8_t q = (uint8_t)(s.remote_seid << 2), rsp[16];
            int rl = 0;
            s.start_tried = now_ms();
            if (request(&s, SIG_START, &q, 1, rsp, &rl) == 0) start_streaming(&s);
        }
        if (s.streaming && s.media >= 0) send_media(&s);
    }
    stop_streaming(&s, *a->stop ? "stopped" : "waiting");
    if (why[0]) a2dp_state(a, a->state, why);
    printf("audio: %d packets sent, %d not sent (radio busy), %ld samples dropped\n", a->sent, a->lost, a->dropped);
    if (s.media >= 0) close(s.media);
    close(sig);
    return 0;
}

/* ------------------------------------------------------------------ */
/* "nzeus-bt feed": sound from a program's ALSA output to the service  */
/* ------------------------------------------------------------------ */
/* The ALSA setting the Deck writes while headphones are chosen pipes every
 * program's sound through this (as well as to the speaker); it passes it on
 * to the audio service, or drops it if no service listens. It must never
 * make the program wait, so it always keeps reading. */
int cmd_feed(void)
{
    static uint8_t buf[4096];
    struct sockaddr_un sa;
    int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0), have = 0;
    memset(&sa, 0, sizeof(sa));
    sa.sun_family = AF_UNIX;
    snprintf(sa.sun_path, sizeof(sa.sun_path), "%s", io_runfile("audio.sock"));
    for (;;) {
        ssize_t n = read(0, buf + have, sizeof(buf) - (size_t)have);
        int whole;
        if (n <= 0) break;
        have += (int)n;
        whole = have & ~3;                         /* whole stereo samples only (4 bytes each) */
        if (fd >= 0 && whole)
            sendto(fd, buf, (size_t)whole, MSG_DONTWAIT | MSG_NOSIGNAL, (struct sockaddr *)&sa, sizeof(sa));
        memmove(buf, buf + whole, (size_t)(have - whole));
        have -= whole;
    }
    if (fd >= 0) close(fd);
    return 0;
}
