/* sbc.c - the SBC sound encoder: turns 16-bit stereo sound into the
 * compressed frames every Bluetooth headphone understands ("SBC" = the one
 * codec the A2DP profile makes compulsory).
 *
 * How SBC works, in short (Bluetooth A2DP specification, chapter 12):
 *   1. a filter bank splits each 8 new samples of a channel into 8 "subbands"
 *      (low notes ... high notes);
 *   2. 16 of those rounds make one frame (128 samples per channel);
 *   3. each subband gets a "scale factor" (how loud it is) and a number of
 *      bits (louder / more audible subbands get more), shared out from the
 *      "bitpool" (more bitpool = better sound, more radio time);
 *   4. every sample is stored with its subband's number of bits.
 * The headphones do the same steps backwards.
 *
 * Whole numbers only (no float per sample): fast and exact on the console.
 * Fixed settings: 8 subbands, 16 blocks, "loudness" bit sharing, stereo or
 * joint stereo, 44.1 or 48 kHz. Checked on the PC against Debian's own SBC
 * decoder (libsbc): tests/test_flows.py decodes our frames with it. */
#include <string.h>
#include "bt.h"

/* The analysis window C[0..79] (the spec's table for 8 subbands), as whole
 * numbers: round(C * 2^31). The spec's table is the smooth "prototype"
 * filter p[n] with the sign flipped in the 2nd and 4th group of 16
 * (C[n] = p[n] * (-1)^(n/16)); p is symmetric around n = 40. */
static const int32_t win8[80] = {
              0,      336243,      737138,     1191038,     1769354,     2447970,     3170548,     3830504,
        4320362,     4517704,     4283254,     3471542,     1937362,     -383982,    -3542770,    -7510125,
       12153672,    17243030,    22459338,    27374475,    31466061,    34154783,    34834004,    32896036,
       27782384,    19021498,     6279423,   -10556558,   -31440036,   -56070530,   -83913220,  -114218864,
      146026618,   178208410,   209541558,   238793071,   264708601,   286183152,   302265850,   312222319,
      315583606,   312222319,   302265850,   286183152,   264708601,   238793071,   209541558,   178208410,
     -146026618,  -114218864,   -83913220,   -56070530,   -31440036,   -10556558,     6279423,    19021498,
       27782384,    32896036,    34834004,    34154783,    31466061,    27374475,    22459338,    17243030,
      -12153672,    -7510125,    -3542770,     -383982,     1937362,     3471542,     4283254,     4517704,
        4320362,     3830504,     3170548,     2447970,     1769354,     1191038,      737138,      336243,
};

/* the matrix cos((i + 0.5) * (k - 4) * pi / 8) for i = 0..7, k = 0..15, times 2^14 */
static const int16_t cos8[8][16] = {
    {  11585,  13623,  15137,  16069,  16384,  16069,  15137,  13623,  11585,   9102,   6270,   3196,      0,  -3196,  -6270,  -9102 },
    { -11585,  -3196,   6270,  13623,  16384,  13623,   6270,  -3196, -11585, -16069, -15137,  -9102,      0,   9102,  15137,  16069 },
    { -11585, -16069,  -6270,   9102,  16384,   9102,  -6270, -16069, -11585,   3196,  15137,  13623,      0, -13623, -15137,  -3196 },
    {  11585,  -9102, -15137,   3196,  16384,   3196, -15137,  -9102,  11585,  13623,  -6270, -16069,      0,  16069,   6270, -13623 },
    {  11585,   9102, -15137,  -3196,  16384,  -3196, -15137,   9102,  11585, -13623,  -6270,  16069,      0, -16069,   6270,  13623 },
    { -11585,  16069,  -6270,  -9102,  16384,  -9102,  -6270,  16069, -11585,  -3196,  15137, -13623,      0,  13623, -15137,   3196 },
    { -11585,   3196,   6270, -13623,  16384, -13623,   6270,   3196, -11585,  16069, -15137,   9102,      0,  -9102,  15137, -16069 },
    {  11585, -13623,  15137, -16069,  16384, -16069,  15137, -13623,  11585,  -9102,   6270,  -3196,      0,   3196,  -6270,   9102 },
};

/* how much less the "loudness" method cares about each subband (spec table) */
static const int8_t loud_offset8[4][8] = {
    { -2, 0, 0, 0, 0, 0, 0, 1 },     /* 16 kHz */
    { -3, 0, 0, 0, 0, 0, 1, 2 },     /* 32 kHz */
    { -4, 0, 0, 0, 0, 0, 1, 2 },     /* 44.1 kHz */
    { -4, 0, 0, 0, 0, 0, 1, 2 },     /* 48 kHz */
};

#define SB_FRAC 12      /* subband samples are kept as (sound units * 2^12) */

int sbc_enc_init(struct sbc_enc *e, int rate, int joint, int bitpool)
{
    memset(e, 0, sizeof(*e));
    if (rate == 44100) e->freq = 2;
    else if (rate == 48000) e->freq = 3;
    else return -1;
    if (bitpool < 2 || bitpool > 250) return -1;   /* (stereo with 8 subbands: up to 250) */
    e->joint = joint ? 1 : 0;
    e->bitpool = bitpool;
    return 0;
}

/* bytes in one frame: header 4 + scale factors 8 + samples (+ the 8 "joint" bits) */
int sbc_frame_len(const struct sbc_enc *e)
{
    int bits = (e->joint ? SBC_SUBBANDS : 0) + SBC_BLOCKS * e->bitpool;
    return 4 + (4 * SBC_SUBBANDS * 2) / 8 + (bits + 7) / 8;
}

/* One round of the filter bank for one channel: 8 new samples in, 8 subband
 * samples out (spec 12.5.1: shift, window, partial sums, matrix). */
static void analyse(int16_t *X, const int16_t *in, int step, int32_t out[SBC_SUBBANDS])
{
    int32_t Y[16];                                 /* (fits: at most ~8e8; 32-bit keeps the MIPS multiply cheap) */
    int i, k;
    memmove(X + 8, X, 72 * sizeof(X[0]));          /* the oldest 8 samples fall off the end */
    for (i = 7; i >= 0; i--) { X[i] = *in; in += step; }   /* newest sample = X[0] */
    for (k = 0; k < 16; k++) {
        int64_t y = 0;
        int j;
        for (j = 0; j < 5; j++) y += (int64_t)win8[k + 16 * j] * X[k + 16 * j];
        Y[k] = (int32_t)(y >> 16);                 /* (2^31 -> 2^15) */
    }
    for (i = 0; i < SBC_SUBBANDS; i++) {
        int64_t s = 0;
        for (k = 0; k < 16; k++) s += (int64_t)cos8[i][k] * Y[k];
        out[i] = (int32_t)(s >> (15 + 14 - SB_FRAC));
    }
}

/* the smallest scale factor that fits the loudest sample: |s| < 2^(sf + 1) */
static int scale_factor(const int32_t *s, int stride)
{
    int32_t max = 0;
    int b, sf = 0;
    for (b = 0; b < SBC_BLOCKS; b++) {
        int32_t v = s[b * stride] < 0 ? -s[b * stride] : s[b * stride];
        if (v > max) max = v;
    }
    while (sf < 15 && max >= ((int32_t)1 << (sf + 1 + SB_FRAC))) sf++;
    return sf;
}

/* Shares the bitpool out over the 16 subbands of both channels ("loudness"
 * method, spec 12.6.3, stereo / joint stereo: both channels together). */
void sbc_bit_alloc(int freq, int bitpool, const int sf[2][SBC_SUBBANDS], int bits[2][SBC_SUBBANDS])
{
    int need[2][SBC_SUBBANDS], ch, sb, max_need = 0, bitcount = 0, slicecount = 0, slice;
    for (ch = 0; ch < 2; ch++)
        for (sb = 0; sb < SBC_SUBBANDS; sb++) {
            if (sf[ch][sb] == 0) need[ch][sb] = -5;
            else {
                int loud = sf[ch][sb] - loud_offset8[freq][sb];
                need[ch][sb] = loud > 0 ? loud / 2 : loud;
            }
            if (need[ch][sb] > max_need) max_need = need[ch][sb];
        }
    slice = max_need + 1;
    do {                                           /* lower the "water line" until the pool is used up */
        slice--;
        bitcount += slicecount;
        slicecount = 0;
        for (ch = 0; ch < 2; ch++)
            for (sb = 0; sb < SBC_SUBBANDS; sb++) {
                if (need[ch][sb] > slice + 1 && need[ch][sb] < slice + 16) slicecount++;
                else if (need[ch][sb] == slice + 1) slicecount += 2;
            }
    } while (bitcount + slicecount < bitpool);
    if (bitcount + slicecount == bitpool) { bitcount += slicecount; slice--; }
    for (ch = 0; ch < 2; ch++)
        for (sb = 0; sb < SBC_SUBBANDS; sb++) {
            if (need[ch][sb] < slice + 2) bits[ch][sb] = 0;
            else bits[ch][sb] = need[ch][sb] - slice > 16 ? 16 : need[ch][sb] - slice;
        }
    /* what is left over: first to subbands that already have bits, then to anyone */
    ch = 0; sb = 0;
    while (bitcount < bitpool && sb < SBC_SUBBANDS) {
        if (bits[ch][sb] >= 2 && bits[ch][sb] < 16) { bits[ch][sb]++; bitcount++; }
        else if (need[ch][sb] == slice + 1 && bitpool > bitcount + 1) { bits[ch][sb] = 2; bitcount += 2; }
        if (ch == 1) { ch = 0; sb++; } else ch = 1;
    }
    ch = 0; sb = 0;
    while (bitcount < bitpool && sb < SBC_SUBBANDS) {
        if (bits[ch][sb] < 16) { bits[ch][sb]++; bitcount++; }
        if (ch == 1) { ch = 0; sb++; } else ch = 1;
    }
}

/* The frame's check number (CRC-8, x^8 + x^4 + x^3 + x^2 + 1, start 0x0F)
 * over `nbits` bits of data, highest bit first. */
uint8_t sbc_crc8(const uint8_t *data, int nbits)
{
    uint8_t crc = 0x0F;
    int i;
    for (i = 0; i < nbits; i++) {
        int bit = (data[i / 8] >> (7 - i % 8)) & 1;
        int top = (crc >> 7) & 1;
        crc = (uint8_t)(crc << 1);
        if (top ^ bit) crc ^= 0x1D;
    }
    return crc;
}

/* writing numbers of any bit length into the frame, highest bit first */
struct bitw { uint8_t *p; int pos; };
static void put_bits(struct bitw *w, uint32_t v, int n)
{
    while (n-- > 0) {
        if ((v >> n) & 1) w->p[w->pos / 8] |= (uint8_t)(0x80 >> (w->pos % 8));
        w->pos++;
    }
}

int sbc_encode(struct sbc_enc *e, const int16_t *pcm, uint8_t *out)
{
    static int32_t s[SBC_BLOCKS][2][SBC_SUBBANDS];
    int sf[2][SBC_SUBBANDS], bits[2][SBC_SUBBANDS], join[SBC_SUBBANDS];
    int blk, ch, sb, len = sbc_frame_len(e);
    uint8_t hdr[16];
    struct bitw w;

    for (blk = 0; blk < SBC_BLOCKS; blk++)        /* 1. the filter bank, 8 samples per channel per block */
        for (ch = 0; ch < 2; ch++)
            analyse(e->X[ch], pcm + blk * 16 + ch, 2, s[blk][ch]);
    for (ch = 0; ch < 2; ch++)                     /* 2. how loud each subband is */
        for (sb = 0; sb < SBC_SUBBANDS; sb++) sf[ch][sb] = scale_factor(&s[0][ch][sb], 2 * SBC_SUBBANDS);
    memset(join, 0, sizeof(join));
    if (e->joint) {
        /* joint stereo: a subband whose left and right are much alike is sent
         * as middle (L+R)/2 + side (L-R)/2 instead, when that needs less room
         * (never the top subband) */
        for (sb = 0; sb < SBC_SUBBANDS - 1; sb++) {
            static int32_t ms[2][SBC_BLOCKS];
            int sfm, sfs;
            for (blk = 0; blk < SBC_BLOCKS; blk++) {
                ms[0][blk] = (s[blk][0][sb] >> 1) + (s[blk][1][sb] >> 1);
                ms[1][blk] = (s[blk][0][sb] >> 1) - (s[blk][1][sb] >> 1);
            }
            sfm = scale_factor(ms[0], 1);
            sfs = scale_factor(ms[1], 1);
            if (sfm + sfs < sf[0][sb] + sf[1][sb]) {
                join[sb] = 1;
                sf[0][sb] = sfm;
                sf[1][sb] = sfs;
                for (blk = 0; blk < SBC_BLOCKS; blk++) { s[blk][0][sb] = ms[0][blk]; s[blk][1][sb] = ms[1][blk]; }
            }
        }
    }
    sbc_bit_alloc(e->freq, e->bitpool, (const int (*)[SBC_SUBBANDS])sf, bits);   /* 3. share out the bits */

    /* 4. the frame: header, (joint bits), scale factors, samples */
    memset(out, 0, (size_t)len);
    out[0] = 0x9C;                                 /* sync word */
    out[1] = (uint8_t)(e->freq << 6 | 3 << 4 | (e->joint ? 3 : 2) << 2 | 0 << 1 | 1);  /* 16 blocks, loudness, 8 subbands */
    out[2] = (uint8_t)e->bitpool;
    w.p = out; w.pos = 32;                         /* (byte 3 = the check number, filled in below) */
    if (e->joint) for (sb = 0; sb < SBC_SUBBANDS; sb++) put_bits(&w, (uint32_t)join[sb], 1);
    for (ch = 0; ch < 2; ch++)
        for (sb = 0; sb < SBC_SUBBANDS; sb++) put_bits(&w, (uint32_t)sf[ch][sb], 4);
    /* the check number covers bytes 1-2 and the bits up to here */
    hdr[0] = out[1]; hdr[1] = out[2];
    memcpy(hdr + 2, out + 4, (size_t)((w.pos - 32 + 7) / 8));
    out[3] = sbc_crc8(hdr, 16 + w.pos - 32);
    for (blk = 0; blk < SBC_BLOCKS; blk++)
        for (ch = 0; ch < 2; ch++)
            for (sb = 0; sb < SBC_SUBBANDS; sb++) {
                int n = bits[ch][sb], shift = sf[ch][sb] + 1 + SB_FRAC;
                int64_t levels, q;
                if (!n) continue;
                levels = ((int64_t)1 << n) - 1;
                /* (sample / scale + 1) * levels / 2, rounded down; scale = 2^(sf+1) */
                q = (((int64_t)s[blk][ch][sb] + ((int64_t)1 << shift)) * levels) >> (shift + 1);
                if (q < 0) q = 0;
                if (q > levels - 1) q = levels - 1;
                put_bits(&w, (uint32_t)q, n);
            }
    return len;
}
