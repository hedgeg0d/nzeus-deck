#ifndef NZEUS_BTAUDIO_H
#define NZEUS_BTAUDIO_H
#include <stddef.h>
#include <stdint.h>

/* Sound to Bluetooth headphones and speakers (Settings > Sound > Output).
 *
 * The work is done by the audio service `nzeus-bt audio ADDR`
 * (core/deck-modern/bt/src/a2dp.c): it connects the headphones, switches the
 * speaker off while they play and back on when they go away. The Deck:
 *   - remembers the chosen output (settings "audio_out" + "audio_out_name")
 *     and keeps the service running while headphones are chosen;
 *   - sends a copy of its own sound (Media, voice messages) to the service
 *     (btaudio_copy, from hw_pcm_write);
 *   - writes an ALSA setting (/etc/asound.conf) so that full-screen programs
 *     (Retro Games...) send their sound there too, through `nzeus-bt feed`;
 *   - passes the volume on (the service applies it: the console's own
 *     volume only changes the speaker). */

extern const char *btaudio_state_path;    /* /tmp/nzeus-bt-audio.state (written by the service) */
extern const char *btaudio_sock_path;     /* /tmp/nzeus-bt-audio.sock  (the service reads sound here) */
extern const char *btaudio_volume_path;   /* /tmp/nzeus-bt-audio.volume */
extern const char *btaudio_asound_path;   /* /etc/asound.conf (tests use fake paths) */

void btaudio_init(void);                  /* at start: the saved output, the volume */
void btaudio_poll(void);                  /* often: reads the state, (re)starts the service */
void btaudio_close(void);                 /* the Deck closes: stop the service (the speaker plays again) */
/* choose the output: addr "" = the speaker; otherwise paired headphones */
int  btaudio_set_output(const char *addr, const char *name);
const char *btaudio_output(void);         /* the chosen headphones' address, "" = speaker */
const char *btaudio_output_name(void);
int  btaudio_active(void);                /* 1 = headphones are chosen (sound is 44.1 kHz then) */
int  btaudio_playing(void);               /* 1 = the sound goes to them right now */
const char *btaudio_state(void);          /* the service's state word: streaming, connecting, waiting... */
const char *btaudio_why(void);            /* why it waits ("" = nothing to say) */
void btaudio_set_volume(int percent);
void btaudio_copy(const int16_t *frames, size_t count);   /* stereo frames, 44.1 kHz */

#endif
