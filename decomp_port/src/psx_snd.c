/* Native 3DS ndsp Hardware Audio Backend for Mega Man Legends (PS1 Decomp Port).
 *
 * Implements:
 *   1. 512 KB PS1 SPU RAM + exact VAB (.VH/.VB) parser + 4-bit Sony SPU ADPCM decoder
 *      with linear-RAM PCM sample cache (zero CPU decode cost per sound trigger!).
 *   2. 9 hardware SPU SFX channels (PS1 voices 15..23 -> ndsp channels 14..22).
 *   3. 14 hardware SEQ/SEP MIDI synthesizer channels (ndsp channels 0..13), ticked at 60 Hz.
 *   4. 1 hardware stereo/mono CD-XA ADPCM streaming channel (ndsp channel 23) for voice
 *      acting (18.9 kHz mono) and streamed music (37.8 kHz stereo).
 */
#include <3ds.h>
#include <errno.h>
#include "psx_mem.h"
#include "psyq/libsnd.h"
#include "psyq/libspu.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SPU_RAM_SIZE       (512 * 1024)
#define MAX_VAB_SLOTS      16
#define MAX_VAGS_PER_VAB   256
#define MAX_SEQ_SLOTS      8
#define MAX_SEP_SUBSEQS    16
#define PCM_POOL_BYTES     (4 * 1024 * 1024)
#define PCM_CACHE_SLOTS    384

#define NDSP_SEQ_FIRST     0
#define NDSP_SEQ_COUNT     14
#define NDSP_SFX_FIRST     14
#define NDSP_SFX_COUNT     9
#define NDSP_XA_CHN        23

static int g_ndsp_ready = 0;
static float g_mvol_l = 1.0f;
static float g_mvol_r = 1.0f;
static int g_mono_mode = 0;

/* 512 KB PS1 SPU RAM holding raw 4-bit SPU ADPCM waveform data */
static uint8_t g_spu_ram[SPU_RAM_SIZE];
static uint32_t g_spu_gen = 1;

/* 4 MB 3DS linear-RAM pool for decoded 16-bit PCM VAG samples */
static uint8_t *g_pcm_pool = NULL;
static uint32_t g_pcm_pool_used = 0;

typedef struct {
    uint32_t spu_addr;
    uint32_t max_bytes;
    uint32_t gen;
    int16_t *pcm;
    uint32_t nsamples;
    int32_t loop_start; /* -1 if non-looping */
    int valid;
} PcmCacheEntry;

static PcmCacheEntry g_pcm_cache[PCM_CACHE_SLOTS];

/* VAB bank metadata */
typedef struct {
    int in_use;
    uint32_t sbaddr;
    uint32_t vb_size;
    uint32_t vb_written;
    uint32_t rem_bytes;
    VabHdr hdr;
    ProgAtr progs[128];
    /* Store up to 16 tones per program for up to 128 programs (indexed by prog_to_tbl[prog]) */
    int16_t prog_to_tbl[128];
    VagAtr *tones; /* dynamically allocated ps * 16 */
    uint32_t vag_off[MAX_VAGS_PER_VAB];
    uint32_t vag_len[MAX_VAGS_PER_VAB];
} VabSlot;

static VabSlot g_vabs[MAX_VAB_SLOTS];

/* Per-ndsp-channel wavebuf state (channels 0..22: intro + loop wavebufs) */
typedef struct {
    ndspWaveBuf bufs[2];
    int active;
    int spu_voice;
    int seq_slot;
    int seq_sub;
    int midi_ch;
    int midi_note;
    int released;
    float vol_l;
    float vol_r;
    float unbent_rate;
    float base_l;
    float base_r;
    float rel_decay;
    float env;
    uint32_t age;
} NdspVoiceState;

static NdspVoiceState g_voices[24];
static uint32_t g_voice_clock = 1;
static uint32_t g_stat_sfx = 0;
static uint32_t g_stat_seq_notes = 0;
static _Atomic uint32_t g_stat_xa_secs = 0;
static uint32_t g_stat_xa_underruns = 0;

void psx_snd_get_stats(uint32_t *sfx, uint32_t *seq_notes, uint32_t *xa_secs) {
    if (sfx) *sfx = g_stat_sfx;
    if (seq_notes) *seq_notes = g_stat_seq_notes;
    if (xa_secs) *xa_secs = g_stat_xa_secs;
}

uint32_t psx_snd_get_underruns(void) {
    return g_stat_xa_underruns;
}

/* --- PS1 SPU 4-bit ADPCM Decoder --- */
static const int16_t kSpuF0[5] = { 0, 60, 115,  98, 122 };
static const int16_t kSpuF1[5] = { 0,  0, -52, -55, -60 };

static inline int16_t clamp16(int32_t v) {
    if (v < -32768) return -32768;
    if (v >  32767) return  32767;
    return (int16_t)v;
}

/* Recycle only bytes outside DSP-owned buffers. Active loops keep their
 * original addresses even when their cache metadata is discarded. */
static int pcm_reserve(uint32_t bytes) {
    if (bytes > PCM_POOL_BYTES) return -1;
    int slot = 0;
    while (slot < PCM_CACHE_SLOTS && g_pcm_cache[slot].valid) ++slot;
    if (slot == PCM_CACHE_SLOTS || g_pcm_pool_used > PCM_POOL_BYTES - bytes) {
        memset(g_pcm_cache, 0, sizeof(g_pcm_cache));
        g_pcm_pool_used = 0;
        slot = 0;
    }
    /* A cache flush can leave up to 46 live ranges anywhere in the pool. */
    for (int pass=0; pass<2; ++pass) {
        uint32_t start = g_pcm_pool_used;
        while (start <= PCM_POOL_BYTES - bytes) {
            uint32_t next = start;
            for (int ch=0; ch<23; ++ch) for (int i=0; i<2; ++i) {
                ndspWaveBuf *w = &g_voices[ch].bufs[i];
                if (w->status != NDSP_WBUF_PLAYING && w->status != NDSP_WBUF_QUEUED) continue;
                uint32_t lo = (uintptr_t)w->data_pcm16 - (uintptr_t)g_pcm_pool;
                uint32_t hi = (lo + 2*w->nsamples + 31u) & ~31u;
                if (lo < start+bytes && hi > next) next = hi;
            }
            if (next == start) { g_pcm_pool_used = start; return slot; }
            start = next;
        }
        memset(g_pcm_cache, 0, sizeof(g_pcm_cache));
        slot = g_pcm_pool_used = 0;
    }
    return -1;
}

static PcmCacheEntry *decode_spu_vag(uint32_t spu_addr) {
    if (!g_pcm_pool || spu_addr >= SPU_RAM_SIZE - 16) return NULL;

    /* Cache hit? */
    for (int i = 0; i < PCM_CACHE_SLOTS; i++) {
        if (g_pcm_cache[i].valid && g_pcm_cache[i].spu_addr == spu_addr &&
            g_pcm_cache[i].gen == g_spu_gen) {
            return &g_pcm_cache[i];
        }
    }

    /* Count blocks until loop_end flag (bit 0) or safety cap */
    uint32_t max_avail = SPU_RAM_SIZE - spu_addr;
    if (max_avail > 128 * 1024) max_avail = 128 * 1024;
    uint32_t blocks = 0;
    while (blocks * 16 + 16 <= max_avail) {
        uint8_t flags = g_spu_ram[spu_addr + blocks * 16 + 1];
        blocks++;
        if (flags & 1) break;
    }
    if (blocks == 0) return NULL;

    uint32_t total_samples = blocks * 28;
    uint32_t need_bytes = (total_samples * 2u + 31u) & ~31u;
    int slot = pcm_reserve(need_bytes);
    if (slot < 0) return NULL;
    int16_t *dst = (int16_t *)(g_pcm_pool + g_pcm_pool_used);
    g_pcm_pool_used += need_bytes;

    int32_t prev1 = 0, prev2 = 0;
    int32_t loop_start = -1;
    int has_repeat = 0;
    uint32_t out_idx = 0;

    for (uint32_t b = 0; b < blocks; b++) {
        const uint8_t *blk = g_spu_ram + spu_addr + b * 16;
        uint8_t shift = blk[0] & 0x0Fu;
        if (shift > 12) shift = 9;
        uint8_t filt = (blk[0] >> 4) & 0x07u;
        if (filt > 4) filt = 0;
        uint8_t flags = blk[1];

        if ((flags & 4) && loop_start < 0) {
            loop_start = (int32_t)out_idx;
        }
        if ((flags & 1) && (flags & 2)) {
            has_repeat = 1;
        }

        int32_t f0 = kSpuF0[filt];
        int32_t f1 = kSpuF1[filt];
        for (int j = 0; j < 14; j++) {
            uint8_t byte = blk[2 + j];
            int32_t n0 = (int16_t)((uint16_t)(byte & 0x0Fu) << 12) >> shift;
            int32_t s0 = n0 + ((prev1 * f0 + prev2 * f1 + 32) >> 6);
            int16_t c0 = clamp16(s0);
            prev2 = prev1;
            prev1 = c0;
            dst[out_idx++] = c0;

            int32_t n1 = (int16_t)((uint16_t)(byte & 0xF0u) << 8) >> shift;
            int32_t s1 = n1 + ((prev1 * f0 + prev2 * f1 + 32) >> 6);
            int16_t c1 = clamp16(s1);
            prev2 = prev1;
            prev1 = c1;
            dst[out_idx++] = c1;
        }
        if (flags & 1) break;
    }

    DSP_FlushDataCache(dst, out_idx * 2u);

    PcmCacheEntry *e = &g_pcm_cache[slot];
    e->spu_addr = spu_addr;
    e->max_bytes = blocks * 16u;
    e->gen = g_spu_gen;
    e->pcm = dst;
    e->nsamples = out_idx;
    e->loop_start = (has_repeat && loop_start >= 0 && (uint32_t)loop_start < out_idx) ? loop_start : -1;
    e->valid = 1;
    return e;
}

static void apply_voice_mix(int ch) {
    if (!g_ndsp_ready || ch < 0 || ch >= 23) return;
    float l = g_voices[ch].vol_l * g_voices[ch].env * g_mvol_l;
    float r = g_voices[ch].vol_r * g_voices[ch].env * g_mvol_r;
    if (g_mono_mode) {
        float m = 0.5f * (l + r);
        l = r = m;
    }
    if (l > 1.0f) l = 1.0f;
    if (r > 1.0f) r = 1.0f;
    if (l < 0.0f) l = 0.0f;
    if (r < 0.0f) r = 0.0f;
    float mix[12];
    memset(mix, 0, sizeof(mix));
    mix[0] = l;
    mix[1] = r;
    ndspChnSetMix(ch, mix);
}

static void start_ndsp_voice(int ch, const PcmCacheEntry *pcm, float rate, float vol_l, float vol_r) {
    if (!g_ndsp_ready || !pcm || !pcm->pcm || pcm->nsamples == 0) return;
    if (rate < 500.0f) rate = 500.0f;
    if (rate > 176400.0f) rate = 176400.0f;

    ndspChnWaveBufClear(ch);
    memset(g_voices[ch].bufs, 0, sizeof(g_voices[ch].bufs));
    ndspChnSetFormat(ch, NDSP_FORMAT_MONO_PCM16);
    ndspChnSetRate(ch, rate);

    g_voices[ch].vol_l = vol_l;
    g_voices[ch].vol_r = vol_r;
    g_voices[ch].env = 1.0f;
    g_voices[ch].released = 0;
    g_voices[ch].active = 1;
    g_voices[ch].age = g_voice_clock++;
    apply_voice_mix(ch);

    if (pcm->loop_start < 0) {
        g_voices[ch].bufs[0].data_pcm16 = pcm->pcm;
        g_voices[ch].bufs[0].nsamples = pcm->nsamples;
        g_voices[ch].bufs[0].looping = false;
        ndspChnWaveBufAdd(ch, &g_voices[ch].bufs[0]);
    } else {
        uint32_t ls = (uint32_t)pcm->loop_start;
        if (ls > 0) {
            g_voices[ch].bufs[0].data_pcm16 = pcm->pcm;
            g_voices[ch].bufs[0].nsamples = ls;
            g_voices[ch].bufs[0].looping = false;
            ndspChnWaveBufAdd(ch, &g_voices[ch].bufs[0]);
        }
        g_voices[ch].bufs[1].data_pcm16 = pcm->pcm + ls;
        g_voices[ch].bufs[1].nsamples = pcm->nsamples - ls;
        g_voices[ch].bufs[1].looping = true;
        ndspChnWaveBufAdd(ch, &g_voices[ch].bufs[1]);
    }
}

/* --- PS1 SEQ / SEP MIDI Sequencer (60 Hz tick on ndsp channels 0..13) --- */
typedef struct {
    int valid;
    int playing;
    int eos;
    uint8_t *owned;
    size_t owned_size;
    int loop_count; /* 0 = infinite, >0 = remaining loops */
    const uint8_t *start;
    const uint8_t *end;
    const uint8_t *cur;
    const uint8_t *loop_ptr;
    uint16_t ppqn;
    uint32_t tempo_us;
    double ticks_acc;
    uint32_t wait_ticks;
    uint8_t running_status;
    float vol_l;
    float vol_r;
    uint8_t prog[16];
    uint8_t ch_vol[16];
    uint8_t ch_expr[16];
    uint8_t ch_pan[16];
    float ch_bend[16]; /* in semitones */
} SeqTrack;

typedef struct {
    int in_use;
    int is_sep;
    short vab_id;
    int sub_count;
    SeqTrack sub[MAX_SEP_SUBSEQS];
} SeqSlot;

static SeqSlot g_seqs[MAX_SEQ_SLOTS];

static uint16_t read_be16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }
static uint32_t read_be24(const uint8_t *p) { return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2]; }
static uint32_t read_be32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }

static uint32_t read_vlq(const uint8_t **pp, const uint8_t *end) {
    uint32_t v = 0;
    for (int i = 0; i < 4 && *pp < end; i++) {
        uint8_t b = *(*pp)++;
        v = (v << 7) | (b & 0x7Fu);
        if (!(b & 0x80u)) break;
    }
    return v;
}

/* All game SEQ/SEP assets are loaded into the emulated sound-data RAM.
 * Treat an unavailable track as stopped; never attempt to play it. */
static size_t seq_ram_available(const uint8_t *p) {
    uintptr_t base = (uintptr_t)g_psx_ram, at = (uintptr_t)p;
    if (at < base || at - base >= sizeof(g_psx_ram)) return 0;
    return sizeof(g_psx_ram) - (at - base);
}
/* Overlay loads reuse PS1 memory. Keep only the bounded event data
 * for open tracks, outside the 3DS linear audio and graphics pools. */
static void seq_release(SeqSlot *sl) {
    for (int i = 0; i < sl->sub_count; ++i) free(sl->sub[i].owned);
    memset(sl, 0, sizeof(*sl));
}

static void seq_track_reset(SeqTrack *t) {
    size_t avail = t->owned && t->start == t->owned ? t->owned_size : seq_ram_available(t->start);
    uintptr_t start = (uintptr_t)t->start, end = (uintptr_t)t->end;
    if (!avail || end <= start || end - start > avail) {
        t->valid = t->playing = 0;
        t->cur = t->loop_ptr = NULL;
        t->wait_ticks = 0;
        psx_logf("WARN: unavailable music track stopped");
        return;
    }
    t->cur = t->start;
    t->loop_ptr = t->start;
    t->ticks_acc = 0.0;
    t->running_status = 0;
    t->eos = 0;
    for (int c = 0; c < 16; c++) {
        t->prog[c] = 0;
        t->ch_vol[c] = 127;
        t->ch_expr[c] = 127;
        t->ch_pan[c] = 64;
        t->ch_bend[c] = 0.0f;
    }
    if (t->cur && t->cur < t->end) {
        t->wait_ticks = read_vlq(&t->cur, t->end);
    } else {
        t->wait_ticks = 0;
    }
}

static void seq_stop_voices(int slot, int sub) {
    for (int ch = NDSP_SEQ_FIRST; ch < NDSP_SEQ_FIRST + NDSP_SEQ_COUNT; ch++) {
        if (g_voices[ch].active && g_voices[ch].seq_slot == slot &&
            (sub < 0 || g_voices[ch].seq_sub == sub)) {
            if (g_ndsp_ready) ndspChnWaveBufClear(ch);
            g_voices[ch].active = 0;
        }
    }
}

/* The DSP may not have started the queued attack or loop when another
 * note arrives in this same simulation tick. Both buffers own the channel. */
static int voice_pending(const NdspVoiceState *v) {
    for (int i = 0; i < 2; ++i) {
        int status = v->bufs[i].status;
        if (status == NDSP_WBUF_QUEUED || status == NDSP_WBUF_PLAYING) return 1;
    }
    return 0;
}

static int alloc_seq_ndsp_chn(void) {
    int best = NDSP_SEQ_FIRST;
    for (int ch = NDSP_SEQ_FIRST; ch < NDSP_SEQ_FIRST + NDSP_SEQ_COUNT; ch++) {
        const NdspVoiceState *v = &g_voices[ch], *prev = &g_voices[best];
        if (!v->active || !voice_pending(v)) return ch;
        /* Prefer fading notes, then the oldest in that group, even at wrap. */
        if (v->released != prev->released ? v->released :
            g_voice_clock - v->age > g_voice_clock - prev->age) best = ch;
    }
    return best;
}

static void seq_note_on(int slot_idx, int sub_idx, SeqTrack *t, int vab_id, int mch, int note, int vel) {
    if (vel == 0) {
        /* Note off */
        for (int ch = NDSP_SEQ_FIRST; ch < NDSP_SEQ_FIRST + NDSP_SEQ_COUNT; ch++) {
            if (g_voices[ch].active && g_voices[ch].seq_slot == slot_idx &&
                g_voices[ch].seq_sub == sub_idx && g_voices[ch].midi_ch == mch &&
                g_voices[ch].midi_note == note) {
                g_voices[ch].released = 1;
            }
        }
        return;
    }
    if (!g_ndsp_ready || vab_id < 0 || vab_id >= MAX_VAB_SLOTS) return;
    VabSlot *vb = &g_vabs[vab_id];
    if (!vb->in_use || !vb->tones) return;

    int prog = t->prog[mch] & 0x7F;
    int tbl = vb->prog_to_tbl[prog];
    if (tbl < 0) return;

    const VagAtr *tones = &vb->tones[tbl * 16];
    const ProgAtr *pa = &vb->progs[prog];
    for (int ti = 0; ti < 16; ti++) {
        const VagAtr *tn = &tones[ti];
        if (tn->vag <= 0 || tn->vag >= MAX_VAGS_PER_VAB) continue;
        if (note < tn->min || note > tn->max) continue;

        uint32_t spu_addr = vb->sbaddr + vb->vag_off[tn->vag];
        PcmCacheEntry *pcm = decode_spu_vag(spu_addr);
        if (!pcm) continue;

        float semis = (float)(note - (int)tn->center) + ((float)tn->shift / 128.0f) + t->ch_bend[mch];
        float rate = 44100.0f * powf(2.0f, semis / 12.0f);

        float gain = ((float)vel / 127.0f) *
                     ((float)t->ch_vol[mch] / 127.0f) *
                     ((float)t->ch_expr[mch] / 127.0f) *
                     ((float)tn->vol / 127.0f) *
                     ((float)(pa->mvol ? pa->mvol : 127) / 127.0f) *
                     1.20f;
        if (gain > 1.0f) gain = 1.0f;

        float pan = ((float)t->ch_pan[mch] / 127.0f);
        float vl = gain * (1.0f - pan * 0.5f) * t->vol_l;
        float vr = gain * (0.5f + pan * 0.5f) * t->vol_r;

        int ch = alloc_seq_ndsp_chn();
        g_voices[ch].seq_slot = slot_idx;
        g_voices[ch].seq_sub = sub_idx;
        g_voices[ch].midi_ch = mch;
        g_voices[ch].midi_note = note;
        g_voices[ch].unbent_rate = rate / powf(2.0f, t->ch_bend[mch]/12.0f);
        g_voices[ch].base_l = gain * (1.0f - pan * 0.5f);
        g_voices[ch].base_r = gain * (0.5f + pan * 0.5f);
        /* Derive smooth release decay per 60Hz tick from PS1 ADSR2 release rate (bits 0..4: 0=fast, 31=slow) */
        int rr = tn->adsr2 & 0x1F;
        g_voices[ch].rel_decay = (rr <= 6) ? 0.55f : (rr <= 12 ? 0.78f : (rr <= 18 ? 0.90f : 0.96f));
        start_ndsp_voice(ch, pcm, rate, vl, vr);
        g_stat_seq_notes++;
        break; /* Play primary matching tone */
    }
}

static void seq_step_track(int slot_idx, int sub_idx, SeqTrack *t, int vab_id) {
    if (!t->valid || !t->playing || t->eos || !t->cur) return;

    double tempo = (t->tempo_us > 10000u) ? (double)t->tempo_us : 500000.0;
    double ticks_per_frame = ((double)(t->ppqn ? t->ppqn : 48) * (1000000.0 / 60.0)) / tempo;
    t->ticks_acc += ticks_per_frame;

    int safety = 0;
    while (t->ticks_acc >= (double)t->wait_ticks && safety < 128) {
        safety++;
        t->ticks_acc -= (double)t->wait_ticks;
        if (t->cur >= t->end) {
            t->eos = 1;
            t->playing = 0;
            seq_stop_voices(slot_idx, sub_idx);
            return;
        }

        uint8_t status = *t->cur;
        if (status & 0x80u) {
            t->cur++;
            if (status < 0xF0u) t->running_status = status;
        } else {
            status = t->running_status;
        }

        if (status == 0xFFu) {
            if (t->cur >= t->end) {
                t->eos = 1;
                t->playing = 0;
                seq_stop_voices(slot_idx, sub_idx);
                return;
            }
            uint8_t meta = *t->cur++;
            if (meta == 0x2Fu) {
                /* End of track */
                if (t->cur < t->end && *t->cur == 0) t->cur++;
                if (t->loop_count == 0) {
                    t->cur = t->loop_ptr ? t->loop_ptr : t->start;
                    t->running_status = 0;
                    t->wait_ticks = (t->cur < t->end) ? read_vlq(&t->cur, t->end) : 0;
                    continue;
                } else if (t->loop_count > 1) {
                    t->loop_count--;
                    t->cur = t->loop_ptr ? t->loop_ptr : t->start;
                    t->running_status = 0;
                    t->wait_ticks = (t->cur < t->end) ? read_vlq(&t->cur, t->end) : 0;
                    continue;
                } else {
                    t->eos = 1;
                    t->playing = 0;
                    seq_stop_voices(slot_idx, sub_idx);
                    return;
                }
            } else if (meta == 0x51u) {
                /* Set tempo (PS1 SEQ omits the length byte 0x03 — 3 bytes directly!) */
                if ((size_t)(t->end - t->cur) >= 3u) {
                    t->tempo_us = read_be24(t->cur);
                    t->cur += 3;
                } else {
                    t->cur = t->end;
                }
            } else {
                uint32_t mlen = read_vlq(&t->cur, t->end);
                if (mlen <= (size_t)(t->end - t->cur)) t->cur += mlen;
                else t->cur = t->end;
            }
        } else {
            uint8_t cmd = status & 0xF0u;
            uint8_t mch = status & 0x0Fu;
            if (cmd == 0x90u && (size_t)(t->end - t->cur) >= 2u) {
                uint8_t note = t->cur[0], vel = t->cur[1];
                t->cur += 2;
                seq_note_on(slot_idx, sub_idx, t, vab_id, mch, note, vel);
            } else if (cmd == 0x80u && (size_t)(t->end - t->cur) >= 2u) {
                uint8_t note = t->cur[0];
                t->cur += 2;
                seq_note_on(slot_idx, sub_idx, t, vab_id, mch, note, 0);
            } else if (cmd == 0xB0u && (size_t)(t->end - t->cur) >= 2u) {
                uint8_t cc = t->cur[0], val = t->cur[1];
                t->cur += 2;
                if (cc == 7) t->ch_vol[mch] = val;
                else if (cc == 10) t->ch_pan[mch] = val;
                else if (cc == 11) t->ch_expr[mch] = val;
                else if (cc == 99) t->loop_ptr = t->cur;
            } else if (cmd == 0xC0u && (size_t)(t->end - t->cur) >= 1u) {
                t->prog[mch] = *t->cur++;
            } else if (cmd == 0xD0u && (size_t)(t->end - t->cur) >= 1u) {
                t->cur += 1;
            } else if (cmd == 0xE0u && (size_t)(t->end - t->cur) >= 2u) {
                int bend = ((int)t->cur[0] | ((int)t->cur[1] << 7)) - 8192;
                t->cur += 2;
                t->ch_bend[mch] = (float)bend / 4096.0f; /* +-2 semitones */
                float ratio = powf(2.0f, t->ch_bend[mch]/12.0f);
                for (int ch=0; ch<NDSP_SEQ_COUNT; ++ch) {
                    NdspVoiceState *v = &g_voices[ch];
                    if (v->active && v->seq_slot == slot_idx && v->seq_sub == sub_idx && v->midi_ch == mch)
                        ndspChnSetRate(ch, fminf(176400, fmaxf(500, v->unbent_rate*ratio)));
                }
            } else if (cmd == 0xA0u && (size_t)(t->end - t->cur) >= 2u) {
                t->cur += 2;
            } else {
                /* An incomplete event cannot advance its running status. */
                t->eos = 1;
                t->playing = 0;
                seq_stop_voices(slot_idx, sub_idx);
                return;
            }
        }

        if (t->cur < t->end) {
            t->wait_ticks = read_vlq(&t->cur, t->end);
        } else {
            t->wait_ticks = 0;
        }
    }
}

/* --- PS1 CD-XA ADPCM Real-Time Streaming (ndsp channel 23, dedicated async thread + sequential read buffer) --- */
#define XA_RING_SLOTS      8
#define XA_SECTOR_BYTES    2352
#define XA_READ_SECTORS    8 /* One 37.8 kHz stereo interval per read (18,816 bytes). */
#define XA_PCM_SAMPLES_MAX (18 * 224) /* 4032 mono samples (2016 stereo frames) per sector */

static LightLock g_xa_lock;
static int g_xa_lock_inited = 0;
static Thread g_xa_thread = NULL;
static _Atomic int g_xa_thread_run = 0;

static FILE *g_xa_fp = NULL;
/* One producer owns the read buffer and unqueued PCM. Stop invalidates
 * its work without closing a FILE while fread is using it. */
static FILE *g_xa_reading;
static uint32_t g_xa_generation;
static int32_t g_xa_base_lba = 0;
static int32_t g_xa_cur_lba = 0;
static int32_t g_xa_end_lba = 0;
static int32_t g_xa_played_lba = 0;
static int32_t g_xa_next_lba = 0;
static int g_xa_stride = 32; /* sectors per audio sector at 2x (8=37.8k stereo, 16=18.9k stereo/37.8k mono, 32=18.9k mono) */
static int g_xa_write_idx = 0;
static int g_xa_eof = 0;
static int g_xa_read_failed;
static int g_xa_had_audio = 0;
static uint8_t g_xa_file_no = 1;
static uint8_t g_xa_chan_no = 0;
static int g_xa_active = 0;
static int g_xa_paused = 0;
static int g_xa_stereo = -1;
static int g_xa_rate = 0;
static float g_xa_vol_l = 1.0f;
static float g_xa_vol_r = 1.0f;
static int32_t g_xa_prev[2][2];
static int16_t *g_xa_pcm_ring = NULL;
static ndspWaveBuf g_xa_bufs[XA_RING_SLOTS];
static int32_t g_xa_slot_lba[XA_RING_SLOTS];
static uint32_t g_xa_slot_frames[XA_RING_SLOTS];
static int g_xa_slot_stride[XA_RING_SLOTS];
static uint8_t g_xa_rbuf[XA_READ_SECTORS * XA_SECTOR_BYTES];
static int g_xa_rbuf_pos = 0;
static int g_xa_rbuf_count = 0;
static u64 g_snd_last_tick = 0;

static const int16_t kXaF0[4] = { 0, 60, 115,  98 };
static const int16_t kXaF1[4] = { 0,  0, -52, -55 };

static inline int16_t boost_xa_sample(int16_t s) {
    /* Preserve the existing quiet gain, compress peaks instead of hard clipping. */
    int mag = abs((int)s);
    int out = mag <= 12288 ? (mag*211)>>7 : 20256 + (mag-12288)*12511/20480;
    return (int16_t)(s < 0 ? -out : out);
}

static int decode_xa_sector_adpcm(const uint8_t *sec2352, int16_t *dst_pcm, int *out_stereo, int *out_rate, int32_t history[2][2]) {
    /* Mode 2 Form 2 subheader at offset 16..19: file, chan, submode, codinginfo */
    uint8_t submode = sec2352[18];
    uint8_t coding = sec2352[19];
    if (!(submode & 0x04u)) return 0; /* Not an audio sector */

    int stereo = (coding & 0x01u) ? 1 : 0;
    int rate = (coding & 0x04u) ? 18900 : 37800;
    *out_stereo = stereo;
    *out_rate = rate;

    const uint8_t *data = sec2352 + 24;
    int out_frames = 0;
    for (int sg = 0; sg < 18; sg++) {
        const uint8_t *grp = data + sg * 128;
        if (stereo) {
            /* 4 pairs of stereo units (units 0/1, 2/3, 4/5, 6/7) -> 4 * 28 = 112 stereo frames */
            for (int pair = 0; pair < 4; pair++) {
                int uL = pair * 2;
                int uR = pair * 2 + 1;
                uint8_t pL = grp[4 + uL];
                uint8_t pR = grp[4 + uR];
                int shL = 12 - (pL & 0x0Fu); if (shL < 0) shL = 3;
                int flL = (pL >> 4) & 3;
                int shR = 12 - (pR & 0x0Fu); if (shR < 0) shR = 3;
                int flR = (pR >> 4) & 3;
                for (int s = 0; s < 28; s++) {
                    uint8_t b = grp[16 + s * 4 + pair];
                    int32_t nibL = (int16_t)((uint16_t)(b & 0x0Fu) << 12) >> (12 - shL);
                    int32_t vL = nibL + ((history[0][0] * kXaF0[flL] + history[0][1] * kXaF1[flL] + 32) >> 6);
                    int16_t cL = clamp16(vL);
                    history[0][1] = history[0][0]; history[0][0] = cL;

                    int32_t nibR = (int16_t)((uint16_t)(b & 0xF0u) << 8) >> (12 - shR);
                    int32_t vR = nibR + ((history[1][0] * kXaF0[flR] + history[1][1] * kXaF1[flR] + 32) >> 6);
                    int16_t cR = clamp16(vR);
                    history[1][1] = history[1][0]; history[1][0] = cR;

                    dst_pcm[out_frames * 2 + 0] = boost_xa_sample(cL);
                    dst_pcm[out_frames * 2 + 1] = boost_xa_sample(cR);
                    out_frames++;
                }
            }
        } else {
            /* 8 mono units -> 8 * 28 = 224 mono samples */
            for (int u = 0; u < 8; u++) {
                uint8_t p = grp[4 + u];
                int sh = 12 - (p & 0x0Fu); if (sh < 0) sh = 3;
                int fl = (p >> 4) & 3;
                int col = u >> 1;
                int hi = u & 1;
                for (int s = 0; s < 28; s++) {
                    uint8_t b = grp[16 + s * 4 + col];
                    int32_t nib = hi
                        ? ((int16_t)((uint16_t)(b & 0xF0u) << 8) >> (12 - sh))
                        : ((int16_t)((uint16_t)(b & 0x0Fu) << 12) >> (12 - sh));
                    int32_t v = nib + ((history[0][0] * kXaF0[fl] + history[0][1] * kXaF1[fl] + 32) >> 6);
                    int16_t c = clamp16(v);
                    history[0][1] = history[0][0]; history[0][0] = c;
                    dst_pcm[out_frames++] = boost_xa_sample(c);
                }
            }
        }
    }
    return out_frames;
}

static const uint8_t *xa_read_next_sector_seq(void) {
    if (!g_xa_fp || g_xa_cur_lba >= g_xa_end_lba) return NULL;
    if (g_xa_rbuf_pos >= g_xa_rbuf_count) {
        if (g_xa_read_failed) return NULL;
        int32_t rem = g_xa_end_lba - g_xa_cur_lba;
        int want = (rem < XA_READ_SECTORS) ? (int)rem : XA_READ_SECTORS;
        FILE *fp = g_xa_fp;
        /* A short stdio read can consume a partial sector. Retry from
         * the exact file offset, never from the resulting file cursor. */
        long offset = (long)(g_xa_cur_lba - g_xa_base_lba) * XA_SECTOR_BYTES;
        size_t got = 0;
        for (int attempt = 0; attempt < 3; ++attempt) {
            g_xa_reading = fp;
            LightLock_Unlock(&g_xa_lock);
            if (attempt) clearerr(fp);
            if (!attempt || fseek(fp, offset, SEEK_SET) == 0)
                got = fread(g_xa_rbuf, XA_SECTOR_BYTES, (size_t)want, fp);
            LightLock_Lock(&g_xa_lock);
            g_xa_reading = NULL;
            if (fp != g_xa_fp) {
                LightLock_Unlock(&g_xa_lock);
                fclose(fp);
                LightLock_Lock(&g_xa_lock);
                return NULL;
            }
            if (got == (size_t)want) break;
        }
        if (got != (size_t)want) {
            g_xa_read_failed = 1;

            if (!got) return NULL;
        }
        g_xa_rbuf_pos = 0;
        g_xa_rbuf_count = (int)got;
        if (g_xa_paused) return NULL; /* Keep the batch for resume. */
    }
    const uint8_t *sec = g_xa_rbuf + (size_t)g_xa_rbuf_pos * XA_SECTOR_BYTES;
    g_xa_rbuf_pos++;
    g_xa_cur_lba++;
    return sec;
}

static void xa_apply_mix_locked(void) {
    if (!g_ndsp_ready) return;
    float mv_l = (g_mvol_l > 0.0f) ? (g_mvol_l < 0.85f ? 0.85f : g_mvol_l) : 0.0f;
    float mv_r = (g_mvol_r > 0.0f) ? (g_mvol_r < 0.85f ? 0.85f : g_mvol_r) : 0.0f;
    float mix[12];
    memset(mix, 0, sizeof(mix));
    mix[0] = g_xa_vol_l * mv_l;
    mix[1] = g_xa_vol_r * mv_r;
    if (mix[0] > 1.0f) mix[0] = 1.0f;
    if (mix[1] > 1.0f) mix[1] = 1.0f;
    ndspChnSetMix(NDSP_XA_CHN, mix);
}

static int xa_any_busy_locked(void) {
    for (int i = 0; i < XA_RING_SLOTS; i++) {
        if (g_xa_bufs[i].status == NDSP_WBUF_QUEUED || g_xa_bufs[i].status == NDSP_WBUF_PLAYING) {
            return 1;
        }
    }
    return 0;
}

static void xa_queue_slot_locked(int slot, int16_t *pcm, uint32_t nframes, int st, int rt, int32_t lba, int stride) {
    if (st != g_xa_stereo || rt != g_xa_rate) {
        g_xa_stereo = st;
        g_xa_rate = rt;
        ndspChnSetFormat(NDSP_XA_CHN, st ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16);
        ndspChnSetRate(NDSP_XA_CHN, (float)rt);
        xa_apply_mix_locked();
    }
    uint32_t bytes = nframes * (st ? 4u : 2u);
    DSP_FlushDataCache(pcm, bytes);
    memset(&g_xa_bufs[slot], 0, sizeof(g_xa_bufs[slot]));
    g_xa_bufs[slot].data_pcm16 = pcm;
    g_xa_bufs[slot].nsamples = nframes;
    g_xa_bufs[slot].looping = false;
    g_xa_slot_lba[slot] = lba;
    g_xa_slot_frames[slot] = nframes;
    g_xa_slot_stride[slot] = stride;
    ndspChnWaveBufAdd(NDSP_XA_CHN, &g_xa_bufs[slot]);
}

static void xa_fill_ring_locked(int max_slots) {
    if (!g_xa_active || g_xa_paused || !g_xa_fp || !g_ndsp_ready || g_xa_eof) return;

    uint32_t generation = g_xa_generation;
    int filled = 0;
    while (filled < max_slots && !g_xa_eof && !g_xa_paused) {
        int s = g_xa_write_idx;
        if (g_xa_bufs[s].status == NDSP_WBUF_QUEUED || g_xa_bufs[s].status == NDSP_WBUF_PLAYING) {
            break; /* FIFO full */
        }

        /* Coverage is measured on the 150-sector/s timeline. A decoded
         * sector already covers its interleaved neighbours. */
        int st = g_xa_stereo < 0 ? 0 : g_xa_stereo;
        int rt = g_xa_rate ? g_xa_rate : 18900;
        int span = g_xa_stride;
        int16_t *pcm = g_xa_pcm_ring + s * XA_PCM_SAMPLES_MAX;
        int frames = 0;
        int32_t limit = g_xa_next_lba + span;
        if (limit > g_xa_end_lba) limit = g_xa_end_lba;
        while (g_xa_cur_lba < limit) {
            int32_t pos = g_xa_cur_lba;
            const uint8_t *sec = xa_read_next_sector_seq();
            if (generation != g_xa_generation || g_xa_paused) return;
            if (!sec) {
                /* Keep queued audio and the normal DSP clock. A damaged
                 * stream runs silently until the next XA request. */
                if (g_xa_read_failed) g_xa_cur_lba = limit;
                else g_xa_eof = 1;
                break;
            }
            if (!(sec[18]&4) || sec[16]!=g_xa_file_no || sec[17]!=g_xa_chan_no) continue;
            int stereo = sec[19]&1, rate = (sec[19]&4) ? 18900 : 37800;
            bool change = g_xa_rate && (stereo != st || rate != rt);
            if (pos > g_xa_next_lba || (change && xa_any_busy_locked())) {
                --g_xa_rbuf_pos;
                --g_xa_cur_lba;
                if (pos <= g_xa_next_lba) return;
                limit = pos;
                break;
            }
            int32_t history[2][2] = {{0}};
            if (!change) memcpy(history, g_xa_prev, sizeof(history));
            LightLock_Unlock(&g_xa_lock);
            frames = decode_xa_sector_adpcm(sec, pcm, &st, &rt, history);
            LightLock_Lock(&g_xa_lock);
            if (generation != g_xa_generation) return;
            /* Suspend may have arrived while decoding outside the lock.
             * Replay this sector on resume without advancing its predictor. */
            if (g_xa_paused) {
                --g_xa_rbuf_pos;
                --g_xa_cur_lba;
                return;
            }
            memcpy(g_xa_prev, history, sizeof(history));
            if (frames <= 0) continue;
            span = frames * 150 / rt;
            g_xa_stride = span;
            g_xa_had_audio = 1;
            ++g_stat_xa_secs;
            break;
        }
        if (!frames) {
            if (g_xa_eof || limit <= g_xa_next_lba) { g_xa_eof = 1; break; }
            span = limit - g_xa_next_lba;
            frames = span * (rt / 150);
            memset(pcm, 0, frames * (st ? 4u : 2u));
        }
        /* The last interleaved sector can extend past the file's LBA range.
         * Preserve the full PCM tail, but never report a sector beyond EOF. */
        if (span > g_xa_end_lba - g_xa_next_lba)
            span = g_xa_end_lba - g_xa_next_lba;
        xa_queue_slot_locked(s, pcm, frames, st, rt, g_xa_next_lba, span);
        g_xa_next_lba += span;
        g_xa_write_idx = (s+1) % XA_RING_SLOTS;
        ++filled;
    }
}

static void xa_worker_thread(void *arg) {
    (void)arg;
    while (g_xa_thread_run) {
        LightLock_Lock(&g_xa_lock);
        int active = g_xa_active && !g_xa_paused && !g_xa_eof;
        if (active) {
            xa_fill_ring_locked(XA_RING_SLOTS);
        }
        LightLock_Unlock(&g_xa_lock);
        if (g_xa_thread_run) svcSleepThread(active ? (6LL * 1000LL * 1000LL) : (16LL * 1000LL * 1000LL));
    }
}

void psx_xa_stop(void) {
    if (g_xa_lock_inited) LightLock_Lock(&g_xa_lock);
    ++g_xa_generation;
    FILE *close_now = g_xa_fp == g_xa_reading ? NULL : g_xa_fp;
    g_xa_fp = NULL;
    g_xa_active = 0;
    g_xa_eof = 0;
    g_xa_had_audio = 0;
    g_xa_write_idx = 0;
    if (g_ndsp_ready) ndspChnWaveBufClear(NDSP_XA_CHN);
    memset(g_xa_bufs, 0, sizeof(g_xa_bufs));
    memset(g_xa_slot_lba, 0, sizeof(g_xa_slot_lba));
    memset(g_xa_slot_frames, 0, sizeof(g_xa_slot_frames));
    memset(g_xa_slot_stride, 0, sizeof(g_xa_slot_stride));
    g_xa_rbuf_pos = 0;
    g_xa_rbuf_count = 0;
    if (g_xa_lock_inited) LightLock_Unlock(&g_xa_lock);
    if (close_now) fclose(close_now);
}

void psx_xa_set_vol(int left, int right) {
    if (g_xa_lock_inited) LightLock_Lock(&g_xa_lock);
    g_xa_vol_l = (float)left / 128.0f;
    g_xa_vol_r = (float)right / 128.0f;
    if (g_xa_vol_l > 1.0f) g_xa_vol_l = 1.0f;
    if (g_xa_vol_r > 1.0f) g_xa_vol_r = 1.0f;
    xa_apply_mix_locked();
    if (g_xa_lock_inited) LightLock_Unlock(&g_xa_lock);
}

int psx_xa_start(const char *path, int32_t base_lba, int32_t start_lba, int32_t sectors, uint8_t file_no, uint8_t chan_no) {
    psx_xa_stop();
    if (!g_ndsp_ready || !g_xa_pcm_ring || !path || sectors <= 0) return 0;
    FILE *f = fopen(path, "rb");
    if (!f) {
        int missing = errno == ENOENT;
        psx_logf("WARN: XA open failed: %s (using real-time silent fallback)", path);
        return missing ? -ENOENT : 0;
    }
    if (fseek(f, 0, SEEK_END) == 0) {
        long fbytes = ftell(f);
        if (fbytes > 0) {
            int32_t real_secs = (int32_t)(fbytes / XA_SECTOR_BYTES);
            if (real_secs > 0 && real_secs < sectors) {
                psx_logf("WARN: XA file truncated (%s: %d < %d secs)", path, (int)real_secs, (int)sectors);
                sectors = real_secs;
            }
        }
    }
    int32_t rel_sec = start_lba - base_lba;
    if (rel_sec < 0) rel_sec = 0;
    if (rel_sec >= sectors) {
        fclose(f);
        return 0;
    }
    long start_off = (long)rel_sec * (long)XA_SECTOR_BYTES;
    if (fseek(f, start_off, SEEK_SET) != 0) {
        psx_logf("ERR: XA seek failed on %s (sec=%d)", path, (int)rel_sec);
        fclose(f);
        return 0;
    }

    if (g_xa_lock_inited) LightLock_Lock(&g_xa_lock);
    g_xa_read_failed = 0;
    g_xa_fp = f;
    g_xa_base_lba = base_lba;
    g_xa_cur_lba = base_lba + rel_sec;
    g_xa_played_lba = base_lba + rel_sec;
    g_xa_next_lba = base_lba + rel_sec;
    g_xa_end_lba = base_lba + sectors;
    g_xa_file_no = file_no;
    g_xa_chan_no = chan_no;
    g_xa_rbuf_pos = 0;
    g_xa_rbuf_count = 0;
    g_xa_write_idx = 0;
    g_xa_eof = 0;
    g_xa_had_audio = 0;
    g_xa_stride = 32;
    memset(g_xa_prev, 0, sizeof(g_xa_prev));
    g_xa_active = 1;
    g_xa_stereo = -1;
    g_xa_rate = 0;
    /* Never race the worker by priming on the caller's thread. */
    if (!g_xa_thread) xa_fill_ring_locked(2);
    if (g_xa_lock_inited) LightLock_Unlock(&g_xa_lock);
    return 1;
}

int psx_xa_pump(int32_t *out_lba) {
    if (!g_ndsp_ready) return 0;
    if (g_xa_lock_inited) LightLock_Lock(&g_xa_lock);
    if (!g_xa_active) {
        if (g_xa_lock_inited) LightLock_Unlock(&g_xa_lock);
        return 0;
    }
    if (!g_xa_thread) {
        xa_fill_ring_locked(XA_RING_SLOTS);
    }

    /* Report exact DSP playback position with sub-sector sample interpolation (never read-ahead cursor!). */
    int32_t playing_lba = g_xa_played_lba;
    int found_playing = 0;
    int32_t min_queued = 0x7FFFFFFF;
    for (int s = 0; s < XA_RING_SLOTS; s++) {
        if (g_xa_bufs[s].status == NDSP_WBUF_PLAYING) {
            uint32_t nframes = g_xa_slot_frames[s];
            int stride = g_xa_slot_stride[s] > 0 ? g_xa_slot_stride[s] : g_xa_stride;
            u32 spos = ndspChnGetSamplePos(NDSP_XA_CHN);
            int32_t sub = 0;
            if (nframes > 0 && spos <= nframes) {
                sub = (int32_t)(((uint64_t)spos * (uint64_t)stride) / (uint64_t)nframes);
            } else if (spos > nframes) {
                sub = stride;
            }
            playing_lba = g_xa_slot_lba[s] + sub;
            found_playing = 1;
            break;
        }
        if (g_xa_bufs[s].status == NDSP_WBUF_QUEUED && g_xa_slot_lba[s] < min_queued) {
            min_queued = g_xa_slot_lba[s];
        }
    }
    if (!found_playing) {
        if (min_queued != 0x7FFFFFFF) {
            playing_lba = min_queued;
        } else if (g_xa_eof) {
            /* All queued sectors finished playing after EOF: now report end_lba so game stops cleanly */
            playing_lba = g_xa_end_lba;
        } else if (!g_xa_paused && g_xa_had_audio) {
            /* Genuine buffer underrun: DO NOT jump to read-ahead cursor g_xa_cur_lba! Hold steady & log. */
            g_stat_xa_underruns++;
            if (g_stat_xa_underruns <= 8 || (g_stat_xa_underruns % 30) == 0) {
                psx_logf("WARN: XA underrun #%u at lba=%d (cur=%d)",
                         (unsigned)g_stat_xa_underruns, (int)g_xa_played_lba, (int)g_xa_cur_lba);
            }
            if (!g_xa_thread) xa_fill_ring_locked(2);
        }
    }
    if (playing_lba > g_xa_played_lba) g_xa_played_lba = playing_lba;
    if (out_lba) *out_lba = g_xa_played_lba;
    int warn = g_xa_read_failed == 1;
    if (warn) g_xa_read_failed = 2;
    if (g_xa_lock_inited) LightLock_Unlock(&g_xa_lock);
    if (warn) psx_logf("WARN: XA short read after 3 attempts; using timed silence");
    return 1;
}

/* Driven at exact real-time 60 Hz via ARM11 system tick so BGM tempo never slows down */
void psx_snd_tick_60hz(void) {
    if (!g_ndsp_ready) return;

    const u64 ticks_60 = SYSCLOCK_ARM11 / 60;
    u64 now = svcGetSystemTick();
    if (g_snd_last_tick == 0) g_snd_last_tick = now - ticks_60;
    u64 elapsed = now - g_snd_last_tick;
    int steps = 0;
    while (elapsed >= ticks_60 && steps < 4) {
        elapsed -= ticks_60;
        g_snd_last_tick += ticks_60;
        steps++;
    }
    if (elapsed >= ticks_60 * 4) g_snd_last_tick = now;
    if (steps == 0) return;

    for (int step = 0; step < steps; step++) {
        /* 1. Release decay on SEQ synth voices */
        for (int ch = NDSP_SEQ_FIRST; ch < NDSP_SEQ_FIRST + NDSP_SEQ_COUNT; ch++) {
            if (!g_voices[ch].active) continue;
            if (!voice_pending(&g_voices[ch])) {
                g_voices[ch].active = 0;
                continue;
            }
            if (g_voices[ch].released) {
                float d = (g_voices[ch].rel_decay > 0.1f && g_voices[ch].rel_decay < 0.995f) ? g_voices[ch].rel_decay : 0.82f;
                g_voices[ch].env *= d;
                if (g_voices[ch].env < 0.012f) {
                    ndspChnWaveBufClear(ch);
                    g_voices[ch].active = 0;
                } else {
                    apply_voice_mix(ch);
                }
            }
        }

        /* 2. Step active SEQ / SEP tracks */
        for (int s = 0; s < MAX_SEQ_SLOTS; s++) {
            if (!g_seqs[s].in_use) continue;
            for (int sub = 0; sub < g_seqs[s].sub_count; sub++) {
                if (g_seqs[s].sub[sub].playing) {
                    seq_step_track(s, sub, &g_seqs[s].sub[sub], g_seqs[s].vab_id);
                }
            }
        }
    }
}

/* --- PsyQ libsnd / libspu public API --- */
void SsInit(void) {
    memset(g_vabs, 0, sizeof(g_vabs));
    for (int i = 0; i < MAX_SEQ_SLOTS; ++i) seq_release(&g_seqs[i]);
    memset(g_voices, 0, sizeof(g_voices));
    memset(g_pcm_cache, 0, sizeof(g_pcm_cache));

    if (!g_xa_lock_inited) {
        LightLock_Init(&g_xa_lock);
        g_xa_lock_inited = 1;
    }

    if (!g_ndsp_ready) {
        Result rc = ndspInit();
        if (R_SUCCEEDED(rc)) {
            g_ndsp_ready = 1;
            ndspSetOutputMode(NDSP_OUTPUT_STEREO);
            ndspSetMasterVol(1.0f);
            for (int ch = 0; ch < 24; ch++) {
                ndspChnReset(ch);
                ndspChnSetInterp(ch, NDSP_INTERP_LINEAR);
                ndspChnSetFormat(ch, NDSP_FORMAT_MONO_PCM16);
            }
            if (!g_pcm_pool) {
                g_pcm_pool = (uint8_t *)linearAlloc(PCM_POOL_BYTES);
                if (!g_pcm_pool) psx_logf("ERR: linearAlloc PCM pool (%u B) failed!", (unsigned)PCM_POOL_BYTES);
            }
            if (!g_xa_pcm_ring) {
                g_xa_pcm_ring = (int16_t *)linearAlloc(XA_RING_SLOTS * XA_PCM_SAMPLES_MAX * sizeof(int16_t));
                if (!g_xa_pcm_ring) psx_logf("ERR: linearAlloc XA ring failed!");
            }
            if (!g_xa_thread && g_xa_pcm_ring) {
                g_xa_thread_run = 1;
                __sync_synchronize();
                /* Spawn async XA reader/decoder thread (Core 1 on N3DS, low-priority Core 0 fallback on O3DS) */
                s32 prio = 0x30;
                svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
                g_xa_thread = threadCreate(xa_worker_thread, NULL, 16 * 1024, prio + 2, -1, false);
                if (!g_xa_thread) {
                    g_xa_thread_run = 0;
                    psx_logf("WARN: XA worker threadCreate failed; falling back to sync fill");
                }
            }
            g_snd_last_tick = svcGetSystemTick();
            psx_logf("ndsp audio initialized (24 hw ch, 8-slot async XA=%s, PCM=%s)",
                     g_xa_thread ? "ON" : "SYNC", g_pcm_pool ? "4MB" : "FAIL");
        } else {
            psx_logf("WARN: ndspInit failed (0x%08lX) - running silent (add /3ds/dspfirm.cdc)", (unsigned long)rc);
        }
    }
}

void SsQuit(void) {
    for (int i = 0; i < MAX_SEQ_SLOTS; ++i) seq_release(&g_seqs[i]);
    psx_xa_stop();
    if (g_xa_thread) {
        g_xa_thread_run = 0;
        __sync_synchronize();
        /* Never free a live thread or its PCM ring. A pending device read
         * must complete, but stop prevents a second read or NDSP enqueue. */
        if (R_FAILED(threadJoin(g_xa_thread, 1500000000ULL))) {
            psx_logf("XA shutdown timed out; leaving live worker allocations intact");
            return;
        }
        threadFree(g_xa_thread);
        g_xa_thread = NULL;
    }
    if (g_ndsp_ready) {
        for (int ch = 0; ch < 24; ch++) ndspChnWaveBufClear(ch);
        ndspExit();
        g_ndsp_ready = 0;
    }
    g_pcm_pool_used = 0;
    if (g_pcm_pool) { linearFree(g_pcm_pool); g_pcm_pool = NULL; }
    if (g_xa_pcm_ring) { linearFree(g_xa_pcm_ring); g_xa_pcm_ring = NULL; }
    for (int i = 0; i < MAX_VAB_SLOTS; i++) {
        if (g_vabs[i].tones) { free(g_vabs[i].tones); g_vabs[i].tones = NULL; }
    }
}

int psx_snd_is_ready(void) {
    return g_ndsp_ready;
}

void psx_snd_set_paused(int paused) {
    if (g_xa_lock_inited) LightLock_Lock(&g_xa_lock);
    g_xa_paused = paused ? 1 : 0;
    if (g_ndsp_ready) {
        for (int ch = 0; ch < 24; ch++) {
            ndspChnSetPaused(ch, paused ? true : false);
        }
    }
    if (!paused) g_snd_last_tick = svcGetSystemTick();
    if (g_xa_lock_inited) LightLock_Unlock(&g_xa_lock);
}

void SsStart(void) {}
void SsSetTableSize(char *table, short s_max, short t_max) { (void)table; (void)s_max; (void)t_max; }
void SsSetTickMode(long tick_mode) { (void)tick_mode; }
void SsSetMVol(short voll, short volr) {
    if (g_xa_lock_inited) LightLock_Lock(&g_xa_lock);
    g_mvol_l = (voll != 0) ? ((float)abs(voll) / 110.0f) : 0.0f;
    g_mvol_r = (volr != 0) ? ((float)abs(volr) / 110.0f) : 0.0f;
    if (g_mvol_l > 1.0f) g_mvol_l = 1.0f;
    if (g_mvol_r > 1.0f) g_mvol_r = 1.0f;
    for (int ch = 0; ch < 23; ch++) {
        if (g_voices[ch].active) apply_voice_mix(ch);
    }
    if (g_xa_lock_inited) {
        xa_apply_mix_locked();
        LightLock_Unlock(&g_xa_lock);
    }
}
void SsSetRVol(short voll, short volr) { (void)voll; (void)volr; }
char SsSetReservedVoice(char voices) { return voices; }
short SsUtSetReverbType(short type) { return type; }
void SsUtSetReverbDepth(short ldepth, short rdepth) { (void)ldepth; (void)rdepth; }
void SsUtReverbOn(void) {}
void SsSetMono(void) { g_mono_mode = 1; }
void SsSetStereo(void) { g_mono_mode = 0; }
void SsSetSerialAttr(char s_num, char attr, char mode) { (void)s_num; (void)attr; (void)mode; }
void SsSetSerialVol(char s_num, short voll, short volr) {
    if (s_num == SS_SERIAL_A) psx_xa_set_vol(voll, volr);
}

static int alloc_seq_slot(void) {
    for (int i = 0; i < MAX_SEQ_SLOTS; i++) {
        if (!g_seqs[i].in_use) return i;
    }
    psx_logf("WARN: all sequence slots busy");
    return -1;
}

static void seq_capture(SeqTrack *t) {
    size_t len = t->end - t->start;
    if (!len || !(t->owned = malloc(len))) {
        t->valid = 0;
        t->start = t->end = NULL;
        return;
    }
    memcpy(t->owned, t->start, len);
    t->owned_size = len;
    t->start = t->owned;
    t->end = t->owned + len;
    seq_track_reset(t);
}

short SsSeqOpen(u_long *addr, short vab_id) {
    int id = alloc_seq_slot();
    if (id < 0) return -1;
    SeqSlot *sl = &g_seqs[id];
    memset(sl, 0, sizeof(*sl));
    sl->in_use = 1;
    sl->is_sep = 0;
    sl->vab_id = vab_id;
    sl->sub_count = 1;

    const uint8_t *p = (const uint8_t *)addr;
    size_t max_avail = seq_ram_available(p);
    if (p && max_avail >= 16u && memcmp(p, "pQES", 4) == 0) {
        SeqTrack *t = &sl->sub[0];
        t->valid = 1;
        t->ppqn = read_be16(p + 8);
        t->tempo_us = read_be24(p + 10);
        t->start = p + 15;
        size_t lim = (max_avail < 65536u) ? max_avail : 65536u;
        t->end = p + lim; /* bounded by FF 2F 00 and g_psx_ram end */
        t->vol_l = t->vol_r = 1.0f;
        seq_capture(t);
    }
    if (!sl->sub[0].valid) {
        seq_release(sl);
        psx_logf("WARN: unable to open music sequence");
        return -1;
    }
    return (short)id;
}

void SsSeqPlay(short seq_access_num, char play_mode, short l_count) {
    if (seq_access_num < 0 || seq_access_num >= MAX_SEQ_SLOTS) return;
    SeqTrack *t = &g_seqs[seq_access_num].sub[0];
    if (!t->valid) return;
    if (play_mode == SSPLAY_PLAY) {
        t->loop_count = l_count;
        seq_track_reset(t);
        t->playing = t->valid;
    } else {
        t->playing = 0;
        seq_stop_voices(seq_access_num, 0);
    }
}

void SsSeqStop(short seq_access_num) {
    if (seq_access_num < 0 || seq_access_num >= MAX_SEQ_SLOTS) return;
    g_seqs[seq_access_num].sub[0].playing = 0;
    seq_stop_voices(seq_access_num, 0);
}

void SsSeqClose(short seq_access_num) {
    if (seq_access_num < 0 || seq_access_num >= MAX_SEQ_SLOTS) return;
    seq_stop_voices(seq_access_num, -1);
    seq_release(&g_seqs[seq_access_num]);
}

static void refresh_seq_voice_vols(int slot, int sub, float vl, float vr) {
    for (int ch = NDSP_SEQ_FIRST; ch < NDSP_SEQ_FIRST + NDSP_SEQ_COUNT; ch++) {
        if (g_voices[ch].active && g_voices[ch].seq_slot == slot && g_voices[ch].seq_sub == sub) {
            g_voices[ch].vol_l = g_voices[ch].base_l * vl;
            g_voices[ch].vol_r = g_voices[ch].base_r * vr;
            apply_voice_mix(ch);
        }
    }
}

void SsSeqSetVol(short seq_access_num, short voll, short volr) {
    if (seq_access_num < 0 || seq_access_num >= MAX_SEQ_SLOTS) return;
    float vl = (float)abs(voll) / 127.0f;
    float vr = (float)abs(volr) / 127.0f;
    g_seqs[seq_access_num].sub[0].vol_l = vl;
    g_seqs[seq_access_num].sub[0].vol_r = vr;
    refresh_seq_voice_vols(seq_access_num, 0, vl, vr);
}

short SsSepOpen(u_long *addr, short vab_id, short seq_num) {
    int id = alloc_seq_slot();
    if (id < 0) return -1;
    SeqSlot *sl = &g_seqs[id];
    memset(sl, 0, sizeof(*sl));
    sl->in_use = 1;
    sl->is_sep = 1;
    sl->vab_id = vab_id;
    int n = (seq_num > 0 && seq_num <= MAX_SEP_SUBSEQS) ? seq_num : 1;
    sl->sub_count = n;

    const uint8_t *p = (const uint8_t *)addr;
    size_t avail = seq_ram_available(p);
    const uint8_t *lim_end = avail ? p + avail : NULL;
    if (p && lim_end && (size_t)(lim_end - p) >= 19u && memcmp(p, "pQES", 4) == 0) {
        const uint8_t *cur = p + 6; /* "pQES" + 2-byte version 0x0000 */
        for (int i = 0; i < n; i++) {
            if ((size_t)(lim_end - cur) < 13u) {
                psx_logf("WARN: SEP track %d header truncated", i);
                break;
            }
            uint16_t ppqn = read_be16(cur + 2);
            uint32_t tempo = read_be24(cur + 4);
            uint32_t dlen = read_be32(cur + 9);
            const uint8_t *dstart = cur + 13;
            if (dlen > (uint32_t)(lim_end - dstart)) {
                psx_logf("WARN: SEP track %d length %u exceeds RAM bounds", i, (unsigned)dlen);
                break;
            }
            SeqTrack *t = &sl->sub[i];
            t->valid = 1;
            t->ppqn = ppqn;
            t->tempo_us = tempo;
            t->start = dstart;
            t->end = dstart + dlen;
            t->vol_l = t->vol_r = 1.0f;
            seq_capture(t);
            cur = dstart + dlen;
        }
    }
    int valid = 0;
    for (int i = 0; i < n; ++i) valid += sl->sub[i].valid != 0;
    if (!valid) {
        seq_release(sl);
        psx_logf("WARN: unable to open music sequence collection");
        return -1;
    }
    return (short)id;
}

void SsSepPlay(short sep_access_num, short seq_num, char play_mode, short l_count) {
    if (sep_access_num < 0 || sep_access_num >= MAX_SEQ_SLOTS) return;
    if (seq_num < 0 || seq_num >= g_seqs[sep_access_num].sub_count) return;
    SeqTrack *t = &g_seqs[sep_access_num].sub[seq_num];
    if (!t->valid) return;
    if (play_mode == SSPLAY_PLAY) {
        t->loop_count = l_count;
        seq_track_reset(t);
        t->playing = t->valid;
    } else {
        t->playing = 0;
        seq_stop_voices(sep_access_num, seq_num);
    }
}

void SsSepStop(short sep_access_num, short seq_num) {
    if (sep_access_num < 0 || sep_access_num >= MAX_SEQ_SLOTS) return;
    if (seq_num < 0 || seq_num >= g_seqs[sep_access_num].sub_count) return;
    g_seqs[sep_access_num].sub[seq_num].playing = 0;
    seq_stop_voices(sep_access_num, seq_num);
}

void SsSepClose(short sep_access_num) {
    if (sep_access_num < 0 || sep_access_num >= MAX_SEQ_SLOTS) return;
    seq_stop_voices(sep_access_num, -1);
    seq_release(&g_seqs[sep_access_num]);
}

void SsSepSetVol(short sep_access_num, short seq_num, short voll, short volr) {
    if (sep_access_num < 0 || sep_access_num >= MAX_SEQ_SLOTS) return;
    if (seq_num < 0 || seq_num >= g_seqs[sep_access_num].sub_count) return;
    float vl = (float)abs(voll) / 127.0f;
    float vr = (float)abs(volr) / 127.0f;
    g_seqs[sep_access_num].sub[seq_num].vol_l = vl;
    g_seqs[sep_access_num].sub[seq_num].vol_r = vr;
    refresh_seq_voice_vols(sep_access_num, seq_num, vl, vr);
}

short SsIsEos(short access_num, short seq_num) {
    if (access_num < 0 || access_num >= MAX_SEQ_SLOTS) return 1;
    if (!g_seqs[access_num].in_use) return 1;
    if (seq_num < 0 || seq_num >= g_seqs[access_num].sub_count) return 1;
    return g_seqs[access_num].sub[seq_num].eos ? 1 : 0;
}

extern void psx_runtime_error(const char *) __attribute__((noreturn));
uint8_t psx_bank_header[0x1A20] __attribute__((aligned(4)));
static uint32_t bank_length, bank_total;

void psx_bank_begin(uint32_t slot, uint32_t length, uint32_t size, int count, uint32_t addr) {
    if (slot >= 5 || length < 0xA20 || length > sizeof(psx_bank_header) ||
        (length-0xA20)%512 || size <= length || addr >= SPU_RAM_SIZE ||
        size-length > SPU_RAM_SIZE-addr ||
        count != (int)(1 + (length+2047)/2048 + (size-length+2047)/2048))
        psx_runtime_error("Invalid sound bank extent. Check stage files and mods.");
    bank_length = length;
    bank_total = size;
}

short psx_bank_open(short slot, uint32_t addr) {
    VabHdr hdr;
    memcpy(&hdr, psx_bank_header, sizeof(hdr));
    if (slot < 0 || slot >= 5 || hdr.fsize != bank_total || hdr.ps > 8 ||
        0xA20u + hdr.ps * 512u != bank_length)
        psx_runtime_error("Invalid sound bank header. Check stage files and mods.");
    short id = SsVabOpenHeadSticky(psx_bank_header, slot, addr);
    if (id < 0) psx_runtime_error("Could not open the stage sound bank. See boot.log.");
    /* Keep the original tone addresses consumed by sound.c without overwriting the next bank. */
    memcpy(g_psx_ram+0x14B000+slot*0x1820, psx_bank_header, bank_length > 0x1820 ? 0x1820 : bank_length);
    return id;
}

short psx_bank_transfer(uint8_t *src, uint32_t length, short id) {
    short status = SsVabTransBodyPartly(src, length, id);
    if (status == -1) psx_runtime_error("Incomplete sound bank transfer. See boot.log.");
    return status;
}

short SsVabOpenHeadSticky(u_char *addr, short vabid, u_long sbaddr) {
    if (!addr || sbaddr >= SPU_RAM_SIZE) return -1;
    short id = -1;
    if (vabid >= 0 && vabid < MAX_VAB_SLOTS) {
        id = vabid;
    } else {
        for (short i = 0; i < MAX_VAB_SLOTS; i++) {
            if (!g_vabs[i].in_use) { id = i; break; }
        }
        if (id < 0) return -1;
    }
    VabSlot *vb = &g_vabs[id];
    if (vb->tones) { free(vb->tones); vb->tones = NULL; }
    memset(vb, 0, sizeof(*vb));
    vb->in_use = 1;
    vb->sbaddr = (sbaddr < SPU_RAM_SIZE) ? (uint32_t)sbaddr : 0x1010u;
    for (int i = 0; i < 128; i++) vb->prog_to_tbl[i] = -1;

    uint32_t vb_size = 0;
    if (addr) {
        /* Bounds validation when VAB header resides in g_psx_ram (protects against corrupt/mod VABs) */
        const uint8_t *ram_lo = g_psx_ram;
        const uint8_t *ram_hi = g_psx_ram + sizeof(g_psx_ram);
        size_t max_avail = (addr >= ram_lo && addr < ram_hi) ? (size_t)(ram_hi - addr) : 0;
        if (max_avail > 0x1820u) max_avail = 0x1820u;
        if (addr == psx_bank_header) max_avail = bank_length;
        if (max_avail < 0x20u + 128u * sizeof(ProgAtr) + 256u * 2u) {
            psx_logf("ERR: VAB header out of bounds (slot=%d avail=%u)", (int)id, (unsigned)max_avail);
            vb->in_use = 0;
            return -1;
        }
        memcpy(&vb->hdr, addr, sizeof(VabHdr));
        if (memcmp(&vb->hdr.form, "pBAV", 4) != 0) {
            psx_logf("ERR: VAB bad magic 0x%08X (slot=%d)", (unsigned)vb->hdr.form, (int)id);
            vb->in_use = 0;
            return -1;
        }
        memcpy(vb->progs, addr + 0x20, 128u * sizeof(ProgAtr));

        uint32_t ps = vb->hdr.ps;
        if (ps > 128u) {
            psx_logf("WARN: VAB slot=%d ps=%u clamped to 128", (int)id, (unsigned)ps);
            ps = 128u;
        }
        uint32_t vh_size = 0x20u + 128u * 16u + ps * 16u * 32u + 256u * 2u;
        if (vh_size > max_avail) {
            psx_logf("ERR: VAB header truncated (slot=%d ps=%u need=%u avail=%u)",
                     (int)id, (unsigned)ps, (unsigned)vh_size, (unsigned)max_avail);
            vb->in_use = 0;
            return -1;
        }
        const uint8_t *tone_src = addr + 0x20u + 128u * 16u;
        if (ps > 0) {
            vb->tones = (VagAtr *)malloc(ps * 16u * sizeof(VagAtr));
            if (vb->tones) {
                memcpy(vb->tones, tone_src, ps * 16u * sizeof(VagAtr));
            } else {
                psx_logf("ERR: VAB tones malloc failed (slot=%d ps=%u)", (int)id, (unsigned)ps);
                vb->in_use = 0;
                return -1;
            }
            /* Map each program with tones > 0 to its sequential tone table slot */
            int tbl_idx = 0;
            for (int p = 0; p < 128 && tbl_idx < (int)ps; p++) {
                if (vb->progs[p].tones > 0) {
                    vb->prog_to_tbl[p] = (int16_t)tbl_idx++;
                }
            }
        }

        for (uint32_t ti = 0; ti < ps * 16u; ti++) {
            if (vb->tones && vb->tones[ti].vag >= MAX_VAGS_PER_VAB) {
                vb->tones[ti].vag = 0;
            }
        }
        const uint8_t *vag_sz_ptr = tone_src + ps * 16u * 32u;
        uint32_t cur_off = 0;
        for (int v = 0; v < MAX_VAGS_PER_VAB; v++) {
            uint16_t sz8 = (uint16_t)(vag_sz_ptr[v * 2] | ((uint16_t)vag_sz_ptr[v * 2 + 1] << 8));
            uint32_t bytes = (uint32_t)sz8 * 8u;
            if (cur_off > SPU_RAM_SIZE) cur_off = SPU_RAM_SIZE;
            if (bytes > SPU_RAM_SIZE - cur_off) bytes = SPU_RAM_SIZE - cur_off;
            vb->vag_off[v] = cur_off;
            vb->vag_len[v] = bytes;
            cur_off += bytes;
        }

        if (vb->hdr.fsize > vh_size) {
            vb_size = (uint32_t)(vb->hdr.fsize - vh_size);
            if (vb_size > SPU_RAM_SIZE - vb->sbaddr) {
                psx_logf("ERR: VAB body size %u exceeds SPU RAM at 0x%05X",
                         (unsigned)vb_size, (unsigned)vb->sbaddr);
                SsVabClose(id);
                return -1;
            }
        }
    }
    vb->vb_size = vb_size;
    vb->vb_written = 0;
    vb->rem_bytes = vb_size;
    g_spu_gen++;
    psx_logf("VAB open slot=%d sb=0x%05X ps=%u vs=%u vb=%u B",
             (int)id, (unsigned)vb->sbaddr, (unsigned)vb->hdr.ps,
             (unsigned)vb->hdr.vs, (unsigned)vb_size);
    return id;
}

short SsVabTransBodyPartly(u_char *addr, u_long bufsize, short vabid) {
    if (vabid < 0 || vabid >= MAX_VAB_SLOTS || !g_vabs[vabid].in_use) return -1;
    short id = vabid;
    VabSlot *vb = &g_vabs[id];
    uint32_t copy_len = (vb->rem_bytes < (uint32_t)bufsize) ? vb->rem_bytes : (uint32_t)bufsize;
    uintptr_t src = (uintptr_t)addr, lo = (uintptr_t)g_psx_ram;
    if (!addr || !copy_len || copy_len > 2048 ||
        (src >= lo && src < lo+sizeof(g_psx_ram) && copy_len > lo+sizeof(g_psx_ram)-src) ||
        vb->vb_written > SPU_RAM_SIZE - vb->sbaddr ||
        copy_len > SPU_RAM_SIZE - vb->sbaddr - vb->vb_written) {
        psx_logf("ERR: VAB partial transfer rejected slot=%d", id);
        return -1;
    }
    memcpy(g_spu_ram + vb->sbaddr + vb->vb_written, addr, copy_len);
    vb->vb_written += copy_len;
    vb->rem_bytes -= copy_len;
    if (vb->rem_bytes) return -2;
    g_spu_gen++;
    return id; /* PsyQ: VAB body transfer complete */
}

short SsVabTransCompleted(short immediateFlag) { (void)immediateFlag; return 1; }

void SsVabClose(short vab_id) {
    if (vab_id >= 0 && vab_id < MAX_VAB_SLOTS) {
        if (g_vabs[vab_id].tones) {
            free(g_vabs[vab_id].tones);
            g_vabs[vab_id].tones = NULL;
        }
        g_vabs[vab_id].in_use = 0;
        g_vabs[vab_id].rem_bytes = 0;
    }
}

/* Track ownership independently from the 14 sequencer channels. A stale
 * PS1 key-off must not stop an unrelated voice that reused the DSP channel. */
static int spu_voice_to_ndsp(int voice) {
    for (int ch=NDSP_SFX_FIRST; ch<NDSP_XA_CHN; ++ch)
        if (g_voices[ch].active && g_voices[ch].spu_voice == voice) return ch;
    return -1;
}

static int assign_sfx_channel(int voice) {
    int current = spu_voice_to_ndsp(voice);
    if (current >= 0) return current;
    int oldest = NDSP_SFX_FIRST;
    for (int ch=NDSP_SFX_FIRST; ch<NDSP_XA_CHN; ++ch) {
        NdspVoiceState *v = &g_voices[ch];
        if (!v->active || !voice_pending(v)) return ch;
        if (g_voice_clock - v->age > g_voice_clock - g_voices[oldest].age) oldest = ch;
    }
    return oldest;
}

short SsUtKeyOffV(short voice) {
    if (g_ndsp_ready && voice >= 0 && voice < 24) {
        int ch = spu_voice_to_ndsp(voice);
        if (ch < 0) return 0;
        ndspChnWaveBufClear(ch);
        g_voices[ch].active = 0;
    }
    return 0;
}

void SsUtAllKeyOff(short mode) {
    (void)mode;
    if (!g_ndsp_ready) return;
    for (int ch = 0; ch < 23; ch++) {
        ndspChnWaveBufClear(ch);
        g_voices[ch].active = 0;
    }
}

long SsUtGetVagAddr(short vabId, short vagId) {
    if (vabId < 0 || vabId >= MAX_VAB_SLOTS || vagId < 0 || vagId >= MAX_VAGS_PER_VAB) {
        return 0x1010;
    }
    VabSlot *vb = &g_vabs[vabId];
    if (!vb->in_use) return 0x1010;
    return (long)(vb->sbaddr + vb->vag_off[vagId]);
}

void SpuInit(void) {}
void SpuQuit(void) {}
void SpuSetEnv(SpuEnv *env) { (void)env; }

long SpuGetKeyStatus(u_long voice_bit) {
    if (!g_ndsp_ready) return 0;
    for (int v = 0; v < 24; v++) {
        if (voice_bit & (1u << v)) {
            int ch = spu_voice_to_ndsp(v);
            if (ch >= 0 && g_voices[ch].active && voice_pending(&g_voices[ch])) return 1;
        }
    }
    return 0;
}

void SpuSetKeyOnWithAttr(SpuVoiceAttr *attr) {
    if (!g_ndsp_ready || !attr) return;
    PcmCacheEntry *pcm = decode_spu_vag((uint32_t)attr->addr);
    if (!pcm) return;

    float rate = 44100.0f * (float)attr->pitch / 4096.0f;
    float vl = (float)abs(attr->volume.left) / 7168.0f;
    float vr = (float)abs(attr->volume.right) / 7168.0f;
    if (vl > 1.0f) vl = 1.0f;
    if (vr > 1.0f) vr = 1.0f;

    for (int v = 0; v < 24; v++) {
        if (attr->voice & (1u << v)) {
            int ch = assign_sfx_channel(v);
            g_voices[ch].spu_voice = v;
            g_voices[ch].seq_slot = -1;
            g_voices[ch].seq_sub = -1;
            start_ndsp_voice(ch, pcm, rate, vl, vr);
            g_stat_sfx++;
        }
    }
}

void SpuSetKey(long on_off, u_long voice_bit) {
    if (!g_ndsp_ready) return;
    if (on_off == SPU_OFF) {
        for (int v = 0; v < 24; v++) {
            if (voice_bit & (1u << v)) {
                int ch = spu_voice_to_ndsp(v);
                if (ch < 0) continue;
                ndspChnWaveBufClear(ch);
                g_voices[ch].active = 0;
            }
        }
    }
}
