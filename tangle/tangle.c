// SPDX-License-Identifier: GPL-3.0-or-later
// TANGLE – a bass and drums groovebox with a patch rack. Built with the VIBE FM SDK (Apache-2.0, Sven Trogus).
//
// Five synthesised tracks (KICK, SNARE, HATS, CLAP, BASS) and a MOD track (two LFOs and a 16-step value lane).
// A demo groove plays the moment it loads. The RACK page lays cables from mod sources to destinations; six patch
// scenes (F1-F6 on the RACK page) swap whole cable sets mid-groove.
//
// Flows: vibe_on_audio runs beside vibe_on_event / vibe_on_draw (VIBE_PARALLEL_AUDIO). Shared state is only 8/32-bit
// values with one writer (pattern steps, cables, the selected pattern/scene), the parameters (host-owned) and a
// one-writer/one-reader queue for live notes and pad hits.
#include "vibe.h"
#include "vibe_dsp.h"
#include "vibe_gfx.h"

// the SDK provides these (no libc in a firmware)
void *memset(void *d, int c, size_t n);
void *memcpy(void *d, const void *s, size_t n);
size_t strlen(const char *s);
int strcmp(const char *a, const char *b);
char *strcpy(char *d, const char *s);

VIBE_PARALLEL_AUDIO

// ---------------------------------------------------------------------------------------------------------------
// parameters
// ---------------------------------------------------------------------------------------------------------------
enum {
  P_K_TUNE, P_K_PUNCH, P_K_DECAY, P_K_DRIVE,
  P_S_TUNE, P_S_SNAP, P_S_DECAY, P_S_TONE,
  P_H_TONE, P_H_DECAY, P_H_OPEN, P_H_METAL,
  P_C_TONE, P_C_DECAY, P_C_SPREAD, P_C_ROOM,
  P_B_TONE, P_B_BITE, P_B_CUTOFF, P_B_DECAY,
  P_M1_RATE, P_M1_SHAPE, P_M2_RATE, P_M2_SHAPE,
  P_B_ENVAMT, P_B_ATTACK, P_B_RESO, P_B_GLIDE,
  P_B_DRIVE, P_B_BLEND, P_B_CAB, P_B_COMP,
  P_B_MODEL, P_RND_RATE, P_TEMPO, P_SWING, P_VOLUME,
  P_MIX1_LEVEL, P_MIX2_LEVEL, P_MIX3_LEVEL, P_MIX4_LEVEL, P_MIX5_LEVEL,
  P_MIX1_MUTE, P_MIX2_MUTE, P_MIX3_MUTE, P_MIX4_MUTE, P_MIX5_MUTE,
  P_MIX_SELECT, P_MIDI_OUT,
  P_COUNT
};

static const char *const MODELS[] = { "ANALOG", "ACID", "REESE", "FM", "BOOM", "PLUCK" };
static const char *const SHAPES[] = { "SINE", "TRI", "SAW", "SQUARE" };
static const char *const CABS[] = { "DI", "1X15", "4X10", "8X10" };
static const char *const ONOFF[] = { "OFF", "ON" };

static const vibe_param PARAMS[P_COUNT] = {
  { "k_tune",   "Kick Tune",   35, 90, 48, "Hz", 0, 0 },
  { "k_punch",  "Kick Punch",  0, 1, 0.55f, "%", 0, 0 },
  { "k_decay",  "Kick Decay",  0.05f, 1.5f, 0.42f, "s", 0, 0 },
  { "k_drive",  "Kick Drive",  0, 1, 0.25f, "%", 0, 0 },
  { "s_tune",   "Snare Tune",  100, 320, 185, "Hz", 0, 0 },
  { "s_snap",   "Snare Snap",  0, 1, 0.6f, "%", 0, 0 },
  { "s_decay",  "Snare Decay", 0.05f, 0.6f, 0.17f, "s", 0, 0 },
  { "s_tone",   "Snare Tone",  800, 9000, 3800, "Hz", 0, 0 },
  { "h_tone",   "Hat Tone",    3000, 14000, 8500, "Hz", 0, 0 },
  { "h_decay",  "Hat Decay",   0.01f, 0.3f, 0.045f, "s", 0, 0 },
  { "h_open",   "Hat Open",    0.1f, 1.2f, 0.32f, "s", 0, 0 },
  { "h_metal",  "Hat Metal",   0, 1, 0.45f, "%", 0, 0 },
  { "c_tone",   "Clap Tone",   500, 4000, 1300, "Hz", 0, 0 },
  { "c_decay",  "Clap Decay",  0.05f, 0.8f, 0.22f, "s", 0, 0 },
  { "c_spread", "Clap Spread", 0, 1, 0.5f, "%", 0, 0 },
  { "c_room",   "Clap Room",   0, 1, 0.3f, "%", 0, 0 },
  { "b_tone",   "Bass Tone",   0, 1, 0.25f, "%", 0, 0 },
  { "b_bite",   "Bass Bite",   0, 1, 0.45f, "%", 0, 0 },
  { "b_cutoff", "Bass Cutoff", 0, 1, 0.34f, "%", 0, 0 },
  { "b_decay",  "Bass Decay",  0.03f, 2.0f, 0.28f, "s", 0, 0 },
  { "m1_rate",  "LFO 1 Rate",  0, 1, 0.25f, "", 0, 0 },
  { "m1_shape", "LFO 1 Shape", 0, 3, 0, "", 4, SHAPES },
  { "m2_rate",  "LFO 2 Rate",  0, 1, 0.55f, "", 0, 0 },
  { "m2_shape", "LFO 2 Shape", 0, 3, 1, "", 4, SHAPES },
  { "b_envamt", "Bass Env Amount", 0, 1, 0.5f, "%", 0, 0 },
  { "b_attack", "Bass Attack", 0.001f, 0.3f, 0.002f, "s", 0, 0 },
  { "b_reso",   "Bass Reso",   0, 1, 0.35f, "%", 0, 0 },
  { "b_glide",  "Bass Glide",  0.005f, 0.5f, 0.06f, "s", 0, 0 },
  { "b_drive",  "Bass Drive",  0, 1, 0.25f, "%", 0, 0 },
  { "b_blend",  "Bass Blend",  0, 1, 0.5f, "%", 0, 0 },
  { "b_cab",    "Bass Cab",    0, 3, 1, "", 4, CABS },
  { "b_comp",   "Bass Comp",   0, 1, 0.3f, "%", 0, 0 },
  { "b_model",  "Bass Model",  0, 5, 0, "", 6, MODELS },
  { "rnd_rate", "Random Rate", 0, 1, 0.5f, "", 0, 0 },
  { "tempo",    "Tempo",       60, 200, 122, "BPM", 0, 0 },
  { "swing",    "Swing",       0, 0.6f, 0.08f, "%", 0, 0 },
  { "volume",   "Volume",      0, 1, 0.8f, "%", 0, 0 },
  { "mix_1_level", "Kick Level",  0, 1, 0.9f, "%", 0, 0 },
  { "mix_2_level", "Snare Level", 0, 1, 0.65f, "%", 0, 0 },
  { "mix_3_level", "Hats Level",  0, 1, 0.5f, "%", 0, 0 },
  { "mix_4_level", "Clap Level",  0, 1, 0.55f, "%", 0, 0 },
  { "mix_5_level", "Bass Level",  0, 1, 0.8f, "%", 0, 0 },
  { "mix_1_mute", "Kick Mute",  0, 1, 0, "", 2, ONOFF },
  { "mix_2_mute", "Snare Mute", 0, 1, 0, "", 2, ONOFF },
  { "mix_3_mute", "Hats Mute",  0, 1, 0, "", 2, ONOFF },
  { "mix_4_mute", "Clap Mute",  0, 1, 0, "", 2, ONOFF },
  { "mix_5_mute", "Bass Mute",  0, 1, 0, "", 2, ONOFF },
  { "mix_select", "Track",      1, 5, 1, "", 5, 0 },
  { "midi_out",   "Bass MIDI Out", 0, 1, 0, "", 2, ONOFF },
};
static const char *const GROUPS[P_COUNT] = {
  "DRUMS · KICK", "DRUMS · KICK", "DRUMS · KICK", "DRUMS · KICK",
  "DRUMS · SNARE", "DRUMS · SNARE", "DRUMS · SNARE", "DRUMS · SNARE",
  "DRUMS · HATS", "DRUMS · HATS", "DRUMS · HATS", "DRUMS · HATS",
  "DRUMS · CLAP", "DRUMS · CLAP", "DRUMS · CLAP", "DRUMS · CLAP",
  "BASS · VOICE", "BASS · VOICE", "BASS · FILTER", "BASS · FILTER",
  "RACK · LFO 1", "RACK · LFO 1", "RACK · LFO 2", "RACK · LFO 2",
  "BASS · FILTER", "BASS · FILTER", "BASS · FILTER", "BASS · VOICE",
  "BASS · FX", "BASS · FX", "BASS · FX", "BASS · FX",
  "BASS · VOICE", "RACK · RANDOM", "MIX · MASTER", "MIX · MASTER", "MIX · MASTER",
  "MIX · LEVELS", "MIX · LEVELS", "MIX · LEVELS", "MIX · LEVELS", "MIX · LEVELS",
  "MIX · MUTES", "MIX · MUTES", "MIX · MUTES", "MIX · MUTES", "MIX · MUTES",
  "MIX · MASTER", "MIX · MASTER",
};

static inline float PV(int p) { return vibe_param_get(p); }
static float rate_hz(float x) { return 0.02f * vd_exp2(x * 10.0f); }   // 0.02 .. 20 Hz
static float cutoff_hz(float x) { return 30.0f * vd_exp2(x * 9.5f); }  // 30 Hz .. 22 kHz

// ---------------------------------------------------------------------------------------------------------------
// tracks, patterns, the rack
// ---------------------------------------------------------------------------------------------------------------
enum { T_KICK, T_SNARE, T_HATS, T_CLAP, T_BASS, T_MOD, T_COUNT };
static const char *const TRACK_NAMES[T_COUNT] = { "KICK", "SNARE", "HATS", "CLAP", "BASS", "MOD" };
static const uint32_t TRACK_COL[T_COUNT] = { 0xFF5A3C, 0xFFB23C, 0xF2E24A, 0x5ADFA0, 0x4AB8FF, 0xC77DFF };

#define STEPS 16
#define PATS 8
typedef struct {
  uint8_t drum[4][STEPS];    // 0 off, 1 hit, 2 accent (HATS: accent = open hat)
  uint8_t bon[STEPS], bnote[STEPS], bacc[STEPS], bslide[STEPS];
  uint8_t mod[STEPS];        // 0..15, the MOD SEQ lane
} pattern;
static pattern PAT[PATS];

enum { S_NONE, S_LFO1, S_LFO2, S_RANDOM, S_BENV, S_KICK, S_MODSEQ, S_AUDIO, S_CV, S_COUNT };
static const char *const SRC_NAMES[S_COUNT] = { "---", "LFO 1", "LFO 2", "RANDOM", "BASS ENV", "KICK", "MOD SEQ", "AUDIO IN", "CV IN" };
enum { D_CUTOFF, D_RESO, D_PITCH, D_TONE, D_BITE, D_DRIVE, D_LEVEL, D_KDECAY, D_STONE, D_HDECAY, D_SWING, D_COUNT };
static const char *const DST_NAMES[D_COUNT] = { "CUTOFF", "RESO", "PITCH", "TONE", "BITE", "DRIVE", "BASS LVL",
  "KICK DEC", "SNR TONE", "HAT DEC", "SWING" };
#define CABLES 12
#define SCENES 6
typedef struct { int8_t src, dst; int8_t amt; int8_t pad; } cable;   // amt -100..100 %
static cable RACK[SCENES][CABLES];
static const char *const SCENE_NAMES[SCENES] = { "GROOVE", "PUMP", "WOBBLE", "SPLASH", "DRIFT", "USER" };

// shared single-writer values (control flow writes, audio reads)
static volatile int cur_pat, next_pat, cur_scene;
static volatile int own_play = 1;          // the own clock runs from the start: the demo groove plays on load
static volatile int restart_req;           // counted up by the control flow: start from step 1
// audio writes, control reads (display)
static volatile int play_step = -1;
static volatile int is_playing;
static volatile float mod_view[S_COUNT];

// live events: control -> audio queue
#define QN 64
typedef struct { uint8_t kind, a, b, c; } qev;   // kind 1 note on (a note, b vel*127), 2 note off (a note), 3 drum hit (a track, b accent)
static qev Q[QN];
static volatile uint32_t qw, qr;
static void qpush(uint8_t kind, uint8_t a, uint8_t b)
{
  uint32_t w = qw;
  if (w - qr >= QN) return;
  Q[w % QN].kind = kind; Q[w % QN].a = a; Q[w % QN].b = b;
  VIBE_RELEASE();
  qw = w + 1;
}

// ---------------------------------------------------------------------------------------------------------------
// the demo content
// ---------------------------------------------------------------------------------------------------------------
static void set_bass(pattern *p, const char *s, int root)
{
  // s: 16 chars, '.' rest, digits/letters = semitones above root (0-9, a=10, b=11, c=12 ...), uppercase = accent;
  // a following step marked in slides via a separate call
  for (int i = 0; i < STEPS; i++) {
    char ch = s[i];
    if (ch == '.') { p->bon[i] = 0; continue; }
    int acc = 0, v;
    if (ch >= '0' && ch <= '9') v = ch - '0';
    else if (ch >= 'a' && ch <= 'z') v = ch - 'a' + 10;
    else { v = ch - 'A' + 10; acc = 1; }
    p->bon[i] = 1; p->bnote[i] = (uint8_t)(root + v); p->bacc[i] = (uint8_t)acc;
  }
}
static void set_drum(pattern *p, int t, const char *s)
{
  for (int i = 0; i < STEPS; i++) p->drum[t][i] = s[i] == 'x' ? 1 : s[i] == 'X' ? 2 : 0;
}
static void set_slides(pattern *p, const char *s) { for (int i = 0; i < STEPS; i++) p->bslide[i] = s[i] == 's'; }

static void demo_content(void)
{
  memset(PAT, 0, sizeof PAT);
  pattern *p = &PAT[0];                                      // 1: the groove that plays on load (E minor)
  set_drum(p, T_KICK,  "x...x...x...x...");
  set_drum(p, T_SNARE, "....x.......x...");
  set_drum(p, T_HATS,  "x.x.x.xXx.x.x.xX");
  set_drum(p, T_CLAP,  "............x..x");
  set_bass(p, "..0.c0..3.0.7.5.", 28);
  set_slides(p, "....s...........");
  p = &PAT[1];                                               // 2: busier, rolling bass
  set_drum(p, T_KICK,  "x..x..x...x.x...");
  set_drum(p, T_SNARE, "....x..x....x...");
  set_drum(p, T_HATS,  "xxXxxxXxxxXxxxXx");
  set_drum(p, T_CLAP,  "....x.......x...");
  set_bass(p, "0.0c0.3.0.0c5.7.", 28);
  set_slides(p, "..s.......s.....");
  p = &PAT[2];                                               // 3: an acid-style line
  set_drum(p, T_KICK,  "x...x...x...x...");
  set_drum(p, T_SNARE, "....x.......x...");
  set_drum(p, T_HATS,  "..x...x...x...X.");
  set_drum(p, T_CLAP,  "....x.......x..x");
  set_bass(p, "0C03c07305C0a3c7", 28);
  set_slides(p, ".s...s...s..s...");
  p = &PAT[3];                                               // 4: a broken beat
  set_drum(p, T_KICK,  "x.....x...x..x..");
  set_drum(p, T_SNARE, "....x.......x...");
  set_drum(p, T_HATS,  "x.xxx.x.x.xxx.xX");
  set_drum(p, T_CLAP,  "..........x.....");
  set_bass(p, "0.....0.3..5.0..", 28);
  set_slides(p, "........s.......");
  for (int i = 4; i < PATS; i++) PAT[i] = PAT[i - 4];
  for (int k = 0; k < PATS; k++)
    for (int i = 0; i < STEPS; i++) PAT[k].mod[i] = (uint8_t)((i * 5 + k * 3) % 16);

  memset(RACK, 0, sizeof RACK);
  cable g[SCENES][3] = {
    { { S_LFO1, D_CUTOFF, 30 }, { S_KICK, D_LEVEL, -35 }, { 0 } },
    { { S_KICK, D_LEVEL, -90 }, { S_KICK, D_CUTOFF, -40 }, { 0 } },
    { { S_LFO2, D_CUTOFF, 60 }, { S_LFO1, D_TONE, 35 }, { 0 } },
    { { S_RANDOM, D_CUTOFF, 50 }, { S_MODSEQ, D_HDECAY, 80 }, { S_RANDOM, D_STONE, 40 } },
    { { S_MODSEQ, D_BITE, 60 }, { S_LFO1, D_SWING, 40 }, { S_LFO2, D_KDECAY, 30 } },
    { { 0 } },
  };
  for (int s = 0; s < SCENES; s++) for (int i = 0; i < 3; i++) RACK[s][i] = g[s][i];
}

// ---------------------------------------------------------------------------------------------------------------
// storage: patterns and the rack (SDK 21: written on VIBE_EV_SAVE, read in init)
// ---------------------------------------------------------------------------------------------------------------
#define STORE_MAGIC 0x54414E31u   // "TAN1"
typedef struct { uint32_t magic; pattern pat[PATS]; cable rack[SCENES][CABLES]; int32_t scene, pat_sel; } saved;
static saved SAVE_BUF;
static void save_state(void)
{
  SAVE_BUF.magic = STORE_MAGIC;
  memcpy(SAVE_BUF.pat, PAT, sizeof PAT);
  memcpy(SAVE_BUF.rack, RACK, sizeof RACK);
  SAVE_BUF.scene = cur_scene; SAVE_BUF.pat_sel = cur_pat;
  vibe_store_write("tangle.bin", &SAVE_BUF, (int)sizeof SAVE_BUF);
}
static void load_state(void)
{
  if (vibe_store_read("tangle.bin", &SAVE_BUF, (int)sizeof SAVE_BUF) != (int)sizeof SAVE_BUF) return;
  if (SAVE_BUF.magic != STORE_MAGIC) return;
  memcpy(PAT, SAVE_BUF.pat, sizeof PAT);
  memcpy(RACK, SAVE_BUF.rack, sizeof RACK);
  for (int s = 0; s < SCENES; s++) for (int i = 0; i < CABLES; i++) {   // never trust a file
    cable *c = &RACK[s][i];
    if (c->src < 0 || c->src >= S_COUNT || c->dst < 0 || c->dst >= D_COUNT) c->src = S_NONE, c->dst = 0;
    if (c->amt > 100) c->amt = 100; if (c->amt < -100) c->amt = -100;
  }
  for (int k = 0; k < PATS; k++) for (int i = 0; i < STEPS; i++) {
    for (int t = 0; t < 4; t++) if (PAT[k].drum[t][i] > 2) PAT[k].drum[t][i] = 0;
    if (PAT[k].bnote[i] < 24 || PAT[k].bnote[i] > 72) PAT[k].bnote[i] = 28;
    PAT[k].mod[i] &= 15;
  }
  if (SAVE_BUF.scene >= 0 && SAVE_BUF.scene < SCENES) cur_scene = SAVE_BUF.scene;
  if (SAVE_BUF.pat_sel >= 0 && SAVE_BUF.pat_sel < PATS) cur_pat = next_pat = SAVE_BUF.pat_sel;
}


// ---------------------------------------------------------------------------------------------------------------
// the audio flow: per-block caches, modulation
// ---------------------------------------------------------------------------------------------------------------
static float SR = 48000.0f, ISR = 1.0f / 48000.0f;
static vd_noise NZ = { 0x12345678u };
static float pc[P_COUNT];                 // the parameters, read once a block
static float modsum[D_COUNT];             // what the cables add to each destination this sub-block
static float msrc[S_COUNT];               // the sources' values now
static int apat;                          // the pattern the audio plays (draw reads it)
static volatile int apat_view;
static float decay_coef(float seconds) { return vd_exp2(-1.4427f / (vd_maxf(seconds, 0.0005f) * SR)); }
static float frand(void) { return (float)(vd_rand() & 0xFFFFFF) / 16777216.0f; }

static float lfo_ph[2], rnd_ph, rnd_val, rnd_smooth, audio_env;
static float lfo_shape(float ph, int shape)
{
  switch (shape) {
  case 1: return ph < 0.5f ? ph * 4.0f - 1.0f : 3.0f - ph * 4.0f;
  case 2: return ph * 2.0f - 1.0f;
  case 3: return ph < 0.5f ? 1.0f : -1.0f;
  default: return vd_sin(ph);
  }
}

// ---------------------------------------------------------------------------------------------------------------
// drums
// ---------------------------------------------------------------------------------------------------------------
static struct { float ph, amp, adec, penv, pdec, click, f0, punch, drive, norm, vel; } K;
static void kick_hit(float vel)
{
  float dec = pc[P_K_DECAY] * vd_exp2(vd_clamp(modsum[D_KDECAY], -1.5f, 1.5f) * 2.0f);
  K.f0 = pc[P_K_TUNE]; K.punch = pc[P_K_PUNCH]; K.drive = 1.0f + pc[P_K_DRIVE] * 6.0f; K.norm = 1.0f / vd_tanh(K.drive);
  K.vel = vel; K.amp = 1.0f; K.adec = decay_coef(dec); K.penv = 1.0f; K.pdec = decay_coef(0.018f + 0.03f * K.punch);
  K.click = 1.0f; K.ph = 0.0f;
}
static float kick_tick(void)
{
  if (K.amp < 0.0001f) { K.amp = 0.0f; return 0.0f; }
  float f = K.f0 * (1.0f + K.punch * 6.0f * K.penv);
  K.ph += f * ISR; if (K.ph >= 1.0f) K.ph -= 1.0f;
  float s = vd_sin(K.ph) + vd_noise_next(&NZ) * K.click * 0.25f * K.punch;
  K.click *= 0.96f; K.amp *= K.adec; K.penv *= K.pdec;
  return vd_tanh(s * K.amp * K.drive) * K.norm * K.vel;
}

static struct { float ph1, ph2, tamp, tdec, namp, ndec, f, snap, vel; vd_svf fl; vd_svf_c c; } SN;
static void snare_hit(float vel)
{
  float tone = vd_clamp(pc[P_S_TONE] * vd_exp2(vd_clamp(modsum[D_STONE], -1.5f, 1.5f) * 1.5f), 300.0f, SR * 0.4f);
  SN.f = pc[P_S_TUNE]; SN.snap = pc[P_S_SNAP]; SN.vel = vel;
  SN.tamp = 1.0f; SN.tdec = decay_coef(pc[P_S_DECAY] * 0.5f);
  SN.namp = 1.0f; SN.ndec = decay_coef(pc[P_S_DECAY]);
  vd_svf_set(&SN.c, tone, 0.8f, SR);
}
static float snare_tick(void)
{
  if (SN.namp < 0.0001f && SN.tamp < 0.0001f) return 0.0f;
  SN.ph1 += SN.f * ISR; if (SN.ph1 >= 1.0f) SN.ph1 -= 1.0f;
  SN.ph2 += SN.f * 1.47f * ISR; if (SN.ph2 >= 1.0f) SN.ph2 -= 1.0f;
  float body = (vd_sin(SN.ph1) + 0.5f * vd_sin(SN.ph2)) * SN.tamp * (1.0f - 0.5f * SN.snap);
  vd_svf_out o = vd_svf_tick(&SN.fl, &SN.c, vd_noise_next(&NZ));
  float n = (o.hp * 0.5f + o.bp * 0.8f) * SN.namp * (0.3f + SN.snap);
  SN.tamp *= SN.tdec; SN.namp *= SN.ndec;
  return (body * 0.8f + n) * SN.vel;
}

static const float HAT_R[6] = { 1.0f, 1.4471f, 1.617f, 1.9265f, 2.5028f, 2.6637f };
static struct { float ph[6], amp, dec, base, metal, vel; vd_svf fl; vd_svf_c c; } H;
static void hat_hit(float vel, int open)
{
  float d = (open ? pc[P_H_OPEN] : pc[P_H_DECAY]) * vd_exp2(vd_clamp(modsum[D_HDECAY], -1.5f, 1.5f) * 2.0f);
  H.amp = 1.0f; H.dec = decay_coef(d); H.vel = vel * (open ? 0.8f : 1.0f);
  H.base = 330.0f * pc[P_H_TONE] / 8500.0f; H.metal = pc[P_H_METAL];
  vd_svf_set(&H.c, vd_minf(pc[P_H_TONE], SR * 0.42f), 0.9f, SR);
}
static float hat_tick(void)
{
  if (H.amp < 0.0001f) return 0.0f;
  float m = 0.0f;
  for (int i = 0; i < 6; i++) {
    H.ph[i] += H.base * HAT_R[i] * ISR; if (H.ph[i] >= 1.0f) H.ph[i] -= 1.0f;
    m += H.ph[i] < 0.5f ? 1.0f : -1.0f;
  }
  float x = H.metal * m * (1.0f / 6.0f) + (1.0f - H.metal) * vd_noise_next(&NZ);
  float y = vd_svf_tick(&H.fl, &H.c, x).hp * H.amp;
  H.amp *= H.dec;
  return y * H.vel;
}

static struct { float t, gap, bamp, bdec, amp, dec, ramp, rdec, room, vel; int bursts; vd_svf fl; vd_svf_c c; } CL;
static void clap_hit(float vel)
{
  CL.t = 0.0f; CL.gap = (0.006f + 0.012f * pc[P_C_SPREAD]) * SR; CL.bursts = 0;
  CL.bamp = 1.0f; CL.bdec = decay_coef(0.004f); CL.amp = 0.0f; CL.dec = decay_coef(pc[P_C_DECAY]);
  CL.room = pc[P_C_ROOM]; CL.ramp = 0.0f; CL.rdec = decay_coef(0.15f + 0.6f * CL.room); CL.vel = vel;
  vd_svf_set(&CL.c, vd_minf(pc[P_C_TONE], SR * 0.4f), 1.6f, SR);
}
static float clap_tick(void)
{
  if (CL.bursts > 3 && CL.amp < 0.0001f && CL.ramp < 0.0001f) return 0.0f;
  if (CL.bursts <= 3 && CL.t >= CL.gap * (float)CL.bursts) {
    CL.bamp = 1.0f; CL.bursts++;
    if (CL.bursts > 3) { CL.amp = 1.0f; CL.ramp = 0.5f; }
  }
  CL.t += 1.0f;
  float env = CL.bursts <= 3 ? CL.bamp : CL.amp + CL.ramp * CL.room;
  CL.bamp *= CL.bdec; CL.amp *= CL.dec; CL.ramp *= CL.rdec;
  return vd_svf_tick(&CL.fl, &CL.c, vd_noise_next(&NZ)).bp * env * 1.6f * CL.vel;
}

// ---------------------------------------------------------------------------------------------------------------
// the bass voice: six models through one filter and one FX chain
// ---------------------------------------------------------------------------------------------------------------
#define KS_LEN 4096
static float KS[KS_LEN];
static struct {
  float note, target;      // pitch in semitones (glides when sliding)
  int sliding, gate, held_live;
  float aenv, ainc, denv, ddec, fenv, fdec, acc, vel;
  float ph1, ph2, ph3, phsub, phm, penv, pdec, menv, mdec;
  vd_svf f1, f2; vd_svf_c c1, c2;
  int gate_off_in;         // samples until the gate closes (-1: held)
  int ksw, ksexc; float kslp, ksnz;
  int midi_note;
} B;
static float comp_env, split_lo, ch_buf[2048], ch_ph; static int ch_w;
static vd_svf cab_f, ch_hp; static vd_svf_c cab_c, ch_hpc; static int cab_set = -1;

static void bass_midi_off(int frame)
{
  if (B.midi_note >= 0) { vibe_midi_send_at(0x80, (uint8_t)B.midi_note, 0, frame); B.midi_note = -1; }
}
static void bass_gate_off(int frame)
{
  B.gate = 0; vibe_gate_out(0); bass_midi_off(frame);
}
static void bass_trigger(int note, float vel, int accent, int legato, int frame)
{
  int model = (int)(pc[P_B_MODEL] + 0.5f);
  B.target = (float)note; B.vel = vel; B.acc = accent ? 1.0f : 0.0f;
  if (legato && B.gate) {
    B.sliding = 1;
  } else {
    B.sliding = 0; B.note = (float)note;
    B.ainc = 1.0f / (vd_maxf(pc[P_B_ATTACK], 0.0005f) * SR);
    B.fenv = 1.0f; B.fdec = decay_coef(pc[P_B_DECAY]);
    B.denv = 1.0f; B.ddec = decay_coef(pc[P_B_DECAY] * (model == 4 ? 4.0f : model == 5 ? 6.0f : 3.0f));
    B.penv = 1.0f; B.pdec = decay_coef(0.045f);
    B.menv = 1.0f; B.mdec = decay_coef(0.03f + pc[P_B_DECAY] * 0.4f);
    if (model == 5) {                                   // PLUCK: a noise burst into the string, one period long
      float f = vd_mtof((float)note);
      B.ksexc = (int)(SR / f); if (B.ksexc > KS_LEN - 4) B.ksexc = KS_LEN - 4;
    }
  }
  B.gate = 1;
  vibe_cv_out(vd_clamp((float)(note - 24) / 12.0f, 0.0f, 5.0f)); vibe_gate_out(1);
  if (pc[P_MIDI_OUT] > 0.5f) {
    int old = B.midi_note;
    vibe_midi_send_at(0x90, (uint8_t)note, (uint8_t)(vd_clamp(vel, 0.01f, 1.0f) * 127.0f), frame);
    B.midi_note = note;
    if (old >= 0 && old != note) vibe_midi_send_at(0x80, (uint8_t)old, 0, frame);
  }
}

// per sub-block: the filter's coefficients from cutoff, envelope, accent and the cables
static void bass_filter_update(void)
{
  int model = (int)(pc[P_B_MODEL] + 0.5f);
  float acc_amt = model == 1 ? pc[P_B_BITE] : 0.5f;
  float oct = pc[P_B_CUTOFF] * 9.5f + pc[P_B_ENVAMT] * B.fenv * (4.5f + 2.5f * B.acc * acc_amt) + modsum[D_CUTOFF] * 4.0f
              + (B.note - 40.0f) * 0.04f;
  float hz = vd_clamp(30.0f * vd_exp2(oct), 25.0f, SR * 0.42f);
  float reso = vd_clamp(pc[P_B_RESO] + modsum[D_RESO], 0.0f, 1.0f);
  float q = 0.55f + reso * reso * (model == 1 ? 16.0f : 8.0f);
  vd_svf_set(&B.c1, hz, 0.6f, SR);
  vd_svf_set(&B.c2, hz, q, SR);
}

static float bass_osc(int model, float f, float tone, float bite)
{
  float dt = f * ISR, s = 0.0f;
  switch (model) {
  case 0: {                                             // ANALOG: saw -> square -> narrow pulse, plus a sub
    float saw = vd_saw(B.ph1, dt);
    if (tone < 0.5f) {
      float sq = vd_square(B.ph1, dt);
      s = saw + (sq - saw) * tone * 2.0f;
    } else {
      float w = 0.5f + (tone - 0.5f) * 0.8f, p2 = B.ph1 + w; if (p2 >= 1.0f) p2 -= 1.0f;
      s = (saw - vd_saw(p2, dt)) * 0.6f;
    }
    float sub = vd_square(B.phsub, dt * 0.5f) * vd_minf(bite / 0.7f, 1.0f) * 0.7f;
    s += sub;
    if (bite > 0.7f) { float d = 1.0f + (bite - 0.7f) * 10.0f; s = vd_tanh(s * d) / vd_tanh(d) * 1.2f; }
    break;
  }
  case 1:                                               // ACID: one oscillator, saw or square
    s = tone < 0.5f ? vd_saw(B.ph1, dt) : vd_square(B.ph1, dt) * 0.8f;
    break;
  case 2: {                                             // REESE: two saws against each other, a third in the middle
    float det = vd_exp2(tone * 0.35f / 12.0f);
    s = vd_saw(B.ph1, dt * det) + vd_saw(B.ph2, dt / det) + vd_saw(B.ph3, dt) * bite * 0.7f;
    s *= 0.5f;
    break;
  }
  case 3: {                                             // FM: a sine carrier, one modulator, snap = index decay
    static const float RATIO[4] = { 0.5f, 1.0f, 2.0f, 3.0f };
    float r = RATIO[(int)vd_clamp(tone * 4.0f, 0.0f, 3.0f)];
    float idx = 0.4f + (0.5f + bite * 7.0f) * B.menv;
    B.phm += dt * r; if (B.phm >= 1.0f) B.phm -= 1.0f;
    float p = B.ph1 + idx * vd_sin(B.phm) * 0.159155f; p -= (float)(int)p; if (p < 0.0f) p += 1.0f;
    s = vd_sin(p);
    break;
  }
  case 4: {                                             // BOOM: a sine that drops in pitch, saturated
    s = vd_sin(B.ph1);
    float d = 1.0f + bite * 8.0f; s = vd_tanh(s * d) / vd_tanh(d);
    break;
  }
  default: {                                            // PLUCK: a plucked string (Karplus-Strong)
    float len = SR / f; if (len > KS_LEN - 4) len = KS_LEN - 4; if (len < 2.0f) len = 2.0f;
    float rp = (float)B.ksw - len; while (rp < 0.0f) rp += KS_LEN;
    int i0 = (int)rp; float fr = rp - (float)i0;
    float y = KS[i0 % KS_LEN] + (KS[(i0 + 1) % KS_LEN] - KS[i0 % KS_LEN]) * fr;
    float damp = 0.15f + 0.8f * (1.0f - bite);
    B.kslp += (y - B.kslp) * damp;
    float x = B.kslp * (0.9985f - 0.01f * bite) + 1e-12f;
    if (B.ksexc > 0) { B.ksexc--; B.ksnz += (vd_noise_next(&NZ) - B.ksnz) * (0.15f + 0.85f * tone); x = x * 0.3f + B.ksnz; }
    KS[B.ksw] = x;
    B.ksw = (B.ksw + 1) % KS_LEN;
    s = y * 2.2f;
    break;
  }
  }
  float d1 = dt * (model == 4 ? 1.0f + tone * 3.0f * B.penv : 1.0f);
  if (model == 2) { float det = vd_exp2(tone * 0.35f / 12.0f); B.ph1 += dt * det; B.ph2 += dt / det; B.ph3 += dt; }
  else B.ph1 += d1;
  B.phsub += dt * 0.5f;
  if (B.ph1 >= 1.0f) B.ph1 -= 1.0f; if (B.ph2 >= 1.0f) B.ph2 -= 1.0f;
  if (B.ph3 >= 1.0f) B.ph3 -= 1.0f; if (B.phsub >= 1.0f) B.phsub -= 1.0f;
  return s;
}

static float glide_c;
static void bass_tick(float *l, float *r, int model, float tone, float bite)
{
  if (B.sliding) B.note = B.target + (B.note - B.target) * glide_c; else B.note = B.target;
  // the amp: attack while the gate is open, a short release after; BOOM / PLUCK / FM / ACID also decay
  if (B.gate) { B.aenv += B.ainc; if (B.aenv > 1.0f) B.aenv = 1.0f; }
  else B.aenv *= 0.9985f;
  if (B.aenv < 0.00005f && !B.gate) { *l = *r = 0.0f; return; }
  float f = vd_mtof(B.note + vd_clamp(modsum[D_PITCH], -1.0f, 1.0f) * 12.0f);
  float s = bass_osc(model, f, tone, bite);
  float y = vd_svf_tick(&B.f2, &B.c2, vd_svf_tick(&B.f1, &B.c1, s).lp).lp;
  if (model == 4 || model == 5) y = y * 0.6f + s * 0.4f;     // BOOM and PLUCK keep their body past the filter
  float dec = (model == 0 || model == 2) ? 1.0f : B.denv;
  y *= B.aenv * dec * B.vel * (1.0f + 0.35f * B.acc);
  B.fenv *= B.fdec; B.denv *= B.ddec; B.penv *= B.pdec; B.menv *= B.mdec;

  // FX: COMP -> DRIVE with a clean low blend -> CAB -> (REESE) chorus on the highs
  float comp = pc[P_B_COMP], a = vd_absf(y);
  comp_env = a > comp_env ? comp_env + (a - comp_env) * 0.05f : comp_env * 0.9995f;
  y *= (1.0f + comp * 1.5f) / (1.0f + comp * 6.0f * comp_env);
  float drive = vd_clamp(pc[P_B_DRIVE] + modsum[D_DRIVE], 0.0f, 1.0f), blend = pc[P_B_BLEND];
  split_lo += (y - split_lo) * 0.033f;
  float hi = y - split_lo, drv = vd_tanh(hi * (1.0f + drive * 20.0f)) * (0.35f + 0.3f * (1.0f - drive));
  y = split_lo + hi * (1.0f - blend) + drv * blend;
  if (cab_set > 0) { vd_svf_out o = vd_svf_tick(&cab_f, &cab_c, y); y = o.lp + o.bp * 0.35f; }
  float ch = 0.0f;
  if (model == 2 && bite > 0.01f) {
    float h = vd_svf_tick(&ch_hp, &ch_hpc, y).hp;
    ch_buf[ch_w] = h;
    ch_ph += 0.45f * ISR; if (ch_ph >= 1.0f) ch_ph -= 1.0f;
    float dly = (0.008f + 0.003f * vd_sin(ch_ph)) * SR, rp = (float)ch_w - dly;
    while (rp < 0.0f) rp += 2048.0f;
    int i0 = (int)rp; float fr = rp - (float)i0;
    ch = (ch_buf[i0 & 2047] + (ch_buf[(i0 + 1) & 2047] - ch_buf[i0 & 2047]) * fr) * bite * 0.7f;
    ch_w = (ch_w + 1) & 2047;
  }
  *l = y + ch; *r = y - ch;
}

// ---------------------------------------------------------------------------------------------------------------
// the sequencer
// ---------------------------------------------------------------------------------------------------------------
static double own_beat, next16 = -1.0;
static int was_playing, last_restart, last_step = -1;
static float step_len;                    // samples per 16th

static void fire_step(int s, int frame)
{
  if (s == 0 && apat != next_pat) apat = next_pat;
  const pattern *p = &PAT[apat];
  play_step = s; last_step = s;
  for (int t = 0; t < 4; t++) {
    int v = p->drum[t][s];
    if (!v || pc[P_MIX1_MUTE + t] > 0.5f) continue;
    float vel = v == 2 ? 1.0f : 0.72f;
    if (t == T_KICK) kick_hit(vel);
    else if (t == T_SNARE) snare_hit(vel);
    else if (t == T_HATS) hat_hit(v == 2 ? 0.9f : 0.7f, v == 2);
    else clap_hit(vel);
  }
  if (B.held_live) return;                // a held key plays over the sequence
  int prev = (s + STEPS - 1) % STEPS;
  if (p->bon[s] && pc[P_MIX5_MUTE] < 0.5f) {
    int legato = p->bslide[prev] && p->bon[prev];
    bass_trigger(p->bnote[s], p->bacc[s] ? 1.0f : 0.8f, p->bacc[s], legato, frame);
    B.gate_off_in = p->bslide[s] ? -1 : (int)(step_len * 0.55f);
  } else if (B.gate && B.gate_off_in < 0) {
    bass_gate_off(frame);
  }
}

// ---------------------------------------------------------------------------------------------------------------
// vibe_on_audio
// ---------------------------------------------------------------------------------------------------------------
#define SUB 16
void vibe_on_audio(const float *in, float *out_l, float *out_r, int frames)
{
  for (int i = 0; i < P_COUNT; i++) pc[i] = vibe_param_get(i);
  int model = (int)(pc[P_B_MODEL] + 0.5f);
  glide_c = decay_coef(pc[P_B_GLIDE] * 0.35f);
  int cab = (int)(pc[P_B_CAB] + 0.5f);
  if (cab != cab_set) {
    static const float CAB_HZ[4] = { 20000, 2800, 5000, 3500 };
    if (cab > 0) vd_svf_set(&cab_c, vd_minf(CAB_HZ[cab], SR * 0.42f), cab == 1 ? 1.1f : 0.9f, SR);
    vd_svf_set(&ch_hpc, 300.0f, 0.7f, SR);
    cab_set = cab;
  }

  // live notes and pad hits
  uint32_t w = qw; VIBE_ACQUIRE();
  for (uint32_t k = qr; k != w; k++) {
    qev e = Q[k % QN];
    if (e.kind == 1) { bass_trigger(e.a, (float)e.b / 127.0f, e.b > 110, B.held_live && B.gate, 0); B.held_live = e.a + 1; B.gate_off_in = -1; }
    else if (e.kind == 2) { if (B.held_live == e.a + 1) { B.held_live = 0; bass_gate_off(0); } }
    else if (e.kind == 3) {
      if (e.a == T_KICK) kick_hit(e.b ? 1.0f : 0.8f); else if (e.a == T_SNARE) snare_hit(e.b ? 1.0f : 0.8f);
      else if (e.a == T_HATS) hat_hit(0.8f, e.b); else clap_hit(e.b ? 1.0f : 0.8f);
    }
  }
  VIBE_RELEASE(); qr = w;

  // where are we: the host's position if it gives one, else our own clock
  const vibe_transport_info *tp = vibe_transport();
  int host = tp->has && tp->bpm > 0.0f;
  float bpm = host ? tp->bpm : pc[P_TEMPO];
  int playing = host ? tp->playing : own_play;
  int rr = restart_req;
  if (rr != last_restart) { last_restart = rr; own_beat = 0.0; next16 = -1.0; }
  double beat0 = host ? tp->beat : own_beat;
  double per_frame = bpm / 60.0 * ISR;
  step_len = (float)(SR * 15.0f / bpm);
  if (!playing) {
    if (was_playing) { if (!B.held_live && B.gate) bass_gate_off(0); play_step = -1; }
    apat = next_pat;
    next16 = -1.0;
  } else if (!was_playing || next16 < 0.0) {
    double b16 = beat0 * 4.0;
    next16 = (double)(int64_t)(b16 + 0.999);
    if (next16 < 0.0) next16 = 0.0;
  }
  was_playing = playing; is_playing = playing; apat_view = apat;

  const pattern *p = &PAT[apat];
  cable cab_now[CABLES];
  int sc = cur_scene; if (sc < 0 || sc >= SCENES) sc = 0;
  memcpy(cab_now, RACK[sc], sizeof cab_now);

  for (int n0 = 0; n0 < frames; n0 += SUB) {
    int n1 = n0 + SUB < frames ? n0 + SUB : frames, len = n1 - n0;
    // the sources
    for (int k = 0; k < 2; k++) {
      lfo_ph[k] += rate_hz(pc[k ? P_M2_RATE : P_M1_RATE]) * (float)len * ISR;
      if (lfo_ph[k] >= 1.0f) lfo_ph[k] -= 1.0f;
    }
    rnd_ph += rate_hz(pc[P_RND_RATE]) * (float)len * ISR;
    if (rnd_ph >= 1.0f) { rnd_ph -= 1.0f; rnd_val = frand() * 2.0f - 1.0f; }
    rnd_smooth += (rnd_val - rnd_smooth) * 0.25f;
    msrc[S_NONE] = 0.0f;
    msrc[S_LFO1] = lfo_shape(lfo_ph[0], (int)(pc[P_M1_SHAPE] + 0.5f));
    msrc[S_LFO2] = lfo_shape(lfo_ph[1], (int)(pc[P_M2_SHAPE] + 0.5f));
    msrc[S_RANDOM] = rnd_smooth;
    msrc[S_BENV] = B.fenv;
    msrc[S_KICK] = K.amp;
    msrc[S_MODSEQ] = last_step >= 0 ? (float)p->mod[last_step] / 15.0f : 0.0f;
    msrc[S_AUDIO] = vd_minf(audio_env * 4.0f, 1.0f);
    msrc[S_CV] = vd_clamp(vibe_cv_in() / 5.0f, -1.0f, 1.0f);
    for (int d = 0; d < D_COUNT; d++) modsum[d] = 0.0f;
    for (int c = 0; c < CABLES; c++) {
      const cable *cb = &cab_now[c];
      if (cb->src <= S_NONE || cb->src >= S_COUNT || cb->dst < 0 || cb->dst >= D_COUNT) continue;
      modsum[cb->dst] += msrc[cb->src] * (float)cb->amt * 0.01f;
    }
    for (int s = 0; s < S_COUNT; s++) mod_view[s] = msrc[s];
    float tone = vd_clamp(pc[P_B_TONE] + modsum[D_TONE], 0.0f, 1.0f), bite = vd_clamp(pc[P_B_BITE] + modsum[D_BITE], 0.0f, 1.0f);
    float swing = vd_clamp(pc[P_SWING] + modsum[D_SWING] * 0.5f, 0.0f, 0.6f);
    float lvl[5]; for (int t = 0; t < 5; t++) lvl[t] = pc[P_MIX1_MUTE + t] > 0.5f ? 0.0f : pc[P_MIX1_LEVEL + t];
    lvl[4] *= vd_clamp(1.0f + modsum[D_LEVEL], 0.0f, 2.0f);
    float vol = pc[P_VOLUME];
    bass_filter_update();

    for (int n = n0; n < n1; n++) {
      if (playing) {
        double b16 = (beat0 + (double)n * per_frame) * 4.0;
        if (b16 < next16 - 2.0 || b16 > next16 + 2.0) next16 = (double)(int64_t)(b16 + 0.999);   // a jump or a loop
        double t = next16 + (((int64_t)next16 & 1) ? swing * 0.5 : 0.0);
        if (b16 >= t) { int s = (int)((int64_t)next16 % STEPS); if (s < 0) s += STEPS; fire_step(s, n); next16 += 1.0; }
      }
      if (B.gate && B.gate_off_in >= 0 && --B.gate_off_in < 0) bass_gate_off(n);
      if (in) { float a = vd_absf(in[n]); audio_env = a > audio_env ? a : audio_env * 0.9997f; }
      float bl, br;
      bass_tick(&bl, &br, model, tone, bite);
      float drums = kick_tick() * lvl[0] + snare_tick() * lvl[1] * 0.7f + hat_tick() * lvl[2] * 0.45f + clap_tick() * lvl[3] * 0.6f;
      float L = (drums + bl * lvl[4] * 0.8f) * vol, R = (drums + br * lvl[4] * 0.8f) * vol;
      out_l[n] = vd_tanh(L * 1.1f) * 0.92f;
      out_r[n] = vd_tanh(R * 1.1f) * 0.92f;
    }
  }
  if (!host && playing) own_beat += (double)frames * per_frame;
}

// ---------------------------------------------------------------------------------------------------------------
// the control flow: pages, events
// ---------------------------------------------------------------------------------------------------------------
enum { PG_SOUND, PG_ENV, PG_RACK, PG_MIX, PG_FX, PG_SEQ, PG_COUNT };
static const char *const PAGE_NAMES[PG_COUNT] = { "SOUND", "ENV", "RACK", "MIX", "FX", "SEQ" };
static int page, track = T_BASS, help, shift, slot, sel_step, kit;
static float enc_acc[8];
static int audio_asked;

static const int SOUND_SLOTS[T_COUNT][4] = {
  { P_K_TUNE, P_K_PUNCH, P_K_DECAY, P_K_DRIVE },
  { P_S_TUNE, P_S_SNAP, P_S_DECAY, P_S_TONE },
  { P_H_TONE, P_H_DECAY, P_H_OPEN, P_H_METAL },
  { P_C_TONE, P_C_DECAY, P_C_SPREAD, P_C_ROOM },
  { P_B_TONE, P_B_BITE, P_B_CUTOFF, P_B_DECAY },
  { P_M1_RATE, P_M1_SHAPE, P_M2_RATE, P_M2_SHAPE },
};
static const char *const SHORT[P_COUNT] = {
  "TUNE", "PUNCH", "DECAY", "DRIVE", "TUNE", "SNAP", "DECAY", "TONE", "TONE", "DECAY", "OPEN", "METAL",
  "TONE", "DECAY", "SPREAD", "ROOM", "TONE", "BITE", "CUTOFF", "DECAY", "LFO1 RATE", "LFO1 WAVE", "LFO2 RATE", "LFO2 WAVE",
  "ENV AMT", "ATTACK", "RESO", "GLIDE", "DRIVE", "BLEND", "CAB", "COMP", "MODEL", "RND RATE", "TEMPO", "SWING", "VOLUME",
  "LEVEL", "LEVEL", "LEVEL", "LEVEL", "LEVEL", "MUTE", "MUTE", "MUTE", "MUTE", "MUTE", "TRACK", "MIDI OUT",
};
static const char *const TONE_NAMES[6] = { "SHAPE", "WAVE", "DETUNE", "RATIO", "DROP", "PICK" };
static const char *const BITE_NAMES[6] = { "SUB", "ACCENT", "WIDTH", "SNAP", "SAT", "DAMP" };
static const char *const MODEL_NOTES[6] = {
  "Saw to pulse, a sub below, a 24 dB filter",
  "One oscillator, accent and slide",
  "Two saws rubbing against each other",
  "Two-operator FM with a snap",
  "A sine that drops in pitch, like an 808",
  "A plucked string",
};

static const char *const KIT_NAMES[3] = { "DEEP", "TIGHT", "DIRTY" };
static const float KITS[3][16] = {
  { 48, 0.55f, 0.42f, 0.25f, 185, 0.6f, 0.17f, 3800, 8500, 0.045f, 0.32f, 0.45f, 1300, 0.22f, 0.5f, 0.3f },
  { 62, 0.75f, 0.22f, 0.1f, 230, 0.8f, 0.1f, 5500, 11000, 0.025f, 0.2f, 0.7f, 1800, 0.12f, 0.3f, 0.1f },
  { 44, 0.4f, 0.7f, 0.85f, 160, 0.5f, 0.3f, 2400, 6500, 0.07f, 0.5f, 0.25f, 1000, 0.35f, 0.8f, 0.6f },
};

static int slot_param(int i)
{
  switch (page) {
  case PG_SOUND: return SOUND_SLOTS[track][i];
  case PG_ENV: {
    static const int S[4] = { P_B_ENVAMT, P_B_ATTACK, P_B_RESO, P_B_GLIDE };
    if (track == T_MOD) return i == 0 ? P_RND_RATE : -1;      // the MOD track's ENV page: the random source
    return S[i];
  }
  case PG_FX:  { static const int S[4] = { P_B_DRIVE, P_B_BLEND, P_B_CAB, P_B_COMP }; return S[i]; }
  case PG_MIX:
    if (i == 0) return track < T_MOD ? P_MIX1_LEVEL + track : -1;
    return i == 1 ? P_TEMPO : i == 2 ? P_SWING : P_VOLUME;
  case PG_RACK: return -1;
  default: return -1;
  }
}

static void param_turn(int p, float detents, int enc)
{
  const vibe_param *d = &PARAMS[p];
  float v = vibe_param_get(p);
  if (d->steps > 1) {
    enc_acc[enc] += detents;
    int st = (int)enc_acc[enc];
    if (!st) return;
    enc_acc[enc] -= (float)st;
    v += (float)st * (d->max - d->min) / (float)(d->steps - 1);
  } else {
    v += detents * (d->max - d->min) / (shift ? 500.0f : 100.0f);
  }
  vibe_param_set(p, vd_clamp(v, d->min, d->max));
}

static void set_track(int t)
{
  track = (t % T_COUNT + T_COUNT) % T_COUNT;
  if (track < T_MOD) vibe_param_set(P_MIX_SELECT, (float)(track + 1));
}

static void apply_kit(int k)
{
  kit = (k % 3 + 3) % 3;
  for (int i = 0; i < 16; i++) vibe_param_set(P_K_TUNE + i, KITS[kit][i]);
}

static int rack_uses_audio(void)
{
  for (int s = 0; s < SCENES; s++) for (int i = 0; i < CABLES; i++) if (RACK[s][i].src == S_AUDIO) return 1;
  return 0;
}

static void toggle_step(int s)
{
  pattern *p = &PAT[next_pat];
  if (track < T_BASS) p->drum[track][s] = p->drum[track][s] ? 0 : 1;
  else if (track == T_BASS) { p->bon[s] = !p->bon[s]; if (p->bnote[s] < 24) p->bnote[s] = 28; }
  else p->mod[s] = p->mod[s] ? 0 : 12;
}

static void seq_value(int s, int d)              // B or encoder 1 on the SEQ page: the step's value
{
  pattern *p = &PAT[next_pat];
  if (track < T_BASS) { int v = p->drum[track][s] + d; p->drum[track][s] = (uint8_t)(v < 0 ? 0 : v > 2 ? 2 : v); }
  else if (track == T_BASS) { int v = p->bnote[s] + d; p->bnote[s] = (uint8_t)(v < 24 ? 24 : v > 60 ? 60 : v); p->bon[s] = 1; }
  else { int v = p->mod[s] + d; p->mod[s] = (uint8_t)(v < 0 ? 0 : v > 15 ? 15 : v); }
}

static pattern clip; static int clip_full;
static void seq_fkey(int f)
{
  pattern *p = &PAT[next_pat];
  if (f == 0) {                                  // CLEAR this track
    for (int i = 0; i < STEPS; i++) {
      if (track < T_BASS) p->drum[track][i] = 0; else if (track == T_BASS) p->bon[i] = 0; else p->mod[i] = 0;
    }
  } else if (f == 1) {                           // RANDOM: a new idea for this track
    for (int i = 0; i < STEPS; i++) {
      uint32_t r = vd_rand();
      if (track == T_KICK) p->drum[0][i] = (i % 4 == 0) ? 1 : (r % 7 == 0);
      else if (track < T_BASS) p->drum[track][i] = (r % 3 == 0) ? (uint8_t)(1 + (r >> 8) % 2) : 0;
      else if (track == T_BASS) {
        static const int SC[7] = { 0, 3, 5, 7, 10, 12, 15 };
        p->bon[i] = (r % 5) < 3; p->bnote[i] = (uint8_t)(28 + SC[(r >> 4) % 7]); p->bacc[i] = (r >> 9) % 5 == 0; p->bslide[i] = (r >> 12) % 6 == 0;
      } else p->mod[i] = (uint8_t)((r >> 3) % 16);
    }
  } else if (f == 2) { clip = *p; clip_full = 1; }   // COPY the pattern
  else if (f == 3 && clip_full) { *p = clip; }       // PASTE
  else if (f == 4 || f == 5) {                       // ROTATE this track's steps one to the left or right
    int dir = f == 4 ? 1 : STEPS - 1;
    pattern q = *p;
    for (int i = 0; i < STEPS; i++) {
      int j = (i + dir) % STEPS;
      if (track < T_BASS) p->drum[track][i] = q.drum[track][j];
      else if (track == T_BASS) { p->bon[i] = q.bon[j]; p->bnote[i] = q.bnote[j]; p->bacc[i] = q.bacc[j]; p->bslide[i] = q.bslide[j]; }
      else p->mod[i] = q.mod[j];
    }
  }
}

static void rack_turn(int enc, float detents)
{
  cable *c = &RACK[cur_scene][slot];
  enc_acc[enc] += detents;
  int st = (int)enc_acc[enc];
  if (enc == 2) { int a = c->amt + (int)(detents * (shift ? 1.0f : 5.0f)); enc_acc[enc] = 0; c->amt = (int8_t)(a < -100 ? -100 : a > 100 ? 100 : a); return; }
  if (!st) return;
  enc_acc[enc] -= (float)st;
  if (enc == 0) {
    c->src = (int8_t)(((c->src + st) % S_COUNT + S_COUNT) % S_COUNT);
    if (c->src != S_NONE && c->amt == 0) c->amt = 50;
    if (c->src == S_AUDIO && !audio_asked) { vibe_request(VIBE_REQ_AUDIO_INPUT); audio_asked = 1; }
  } else if (enc == 1) c->dst = (int8_t)(((c->dst + st) % D_COUNT + D_COUNT) % D_COUNT);
}

static void go_page(int pg) { page = pg; help = 0; enc_acc[0] = enc_acc[1] = enc_acc[2] = enc_acc[3] = 0; }

void vibe_on_init(float sample_rate)
{
  SR = sample_rate; ISR = 1.0f / sample_rate;
  vibe_notes(VIBE_NOTES);
  vibe_params(PARAMS, P_COUNT);
  vibe_param_groups(GROUPS);
  vibe_editor_accent(0x4AB8FF);
  demo_content();
  load_state();
  B.midi_note = -1; B.gate_off_in = -1;
  vf_mode(VF_ON_HOLD);
  vf_clicks(1);
  vibe_tempo_set(PV(P_TEMPO));
  if (rack_uses_audio()) { vibe_request(VIBE_REQ_AUDIO_INPUT); audio_asked = 1; }
  static const char *const K[6] = { "SOUND", "ENV", "RACK", "MIX", "FX", "SEQ" };
  for (int i = 0; i < 6; i++) vibe_label(VB_K1 + i, K[i]);
}

static void soft_key(int f)
{
  switch (page) {
  case PG_RACK: cur_scene = f; break;
  case PG_MIX:
    if (f < 5) vibe_param_set(P_MIX1_MUTE + f, PV(P_MIX1_MUTE + f) > 0.5f ? 0.0f : 1.0f);
    else vibe_param_set(P_MIDI_OUT, PV(P_MIDI_OUT) > 0.5f ? 0.0f : 1.0f);
    break;
  case PG_SEQ: seq_fkey(f); break;
  default: set_track(f); break;
  }
}

static int tab_hit(int x) { int i = (x - 10) / 77; return i < 0 ? 0 : i > 5 ? 5 : i; }

void vibe_on_event(const vibe_event *e)
{
  int fid, r = vf_event(e, &fid);
  if (r != VF_NO) return;
  switch (e->type) {
  case VIBE_EV_BUTTON:
    if (e->id == VB_SHIFT) { shift = e->down; return; }
    if (!e->down) return;
    if (e->id == VB_HOME) { help = !help; return; }
    if (e->id == VB_RETURN) { if (help) help = 0; else go_page(PG_SOUND); return; }
    if (e->id >= VB_K1 && e->id <= VB_K6) { go_page(e->id - VB_K1); return; }
    if (e->id >= VB_F1 && e->id <= VB_F6) { soft_key(e->id - VB_F1); return; }
    if (e->id == VB_PLAY) {
      if (vibe_transport()->has) vibe_transport_ask_play(!vibe_transport()->playing);
      else own_play = !own_play;
      return;
    }
    if (e->id == VB_STOP) {
      if (vibe_transport()->has) vibe_transport_ask_play(0);
      own_play = 0; restart_req++;
      return;
    }
    if ((e->id == VB_DATA_PUSH || e->id == VB_ENTER) && page == PG_SEQ) { toggle_step(sel_step); return; }
    return;
  case VIBE_EV_ENCODER: {
    float v = e->value;
    if (help) return;
    if (e->id == VE_DATA) {
      int np = next_pat + (v > 0 ? 1 : v < 0 ? -1 : 0);
      next_pat = np < 0 ? 0 : np >= PATS ? PATS - 1 : np;
      return;
    }
    if (page == PG_SEQ) {
      int d = v > 0 ? 1 : v < 0 ? -1 : 0;
      if (e->id == VE_A) { sel_step = ((sel_step + d) % STEPS + STEPS) % STEPS; return; }
      if (e->id == VE_B || e->id == VE_1) {
        enc_acc[e->id] += v; int st = (int)enc_acc[e->id]; if (!st) return; enc_acc[e->id] -= (float)st;
        seq_value(sel_step, track == T_BASS && shift ? st * 12 : st); return;
      }
      pattern *p = &PAT[next_pat];
      if (e->id == VE_2) { if (track == T_BASS) p->bacc[sel_step] = v > 0; else if (track < T_BASS && p->drum[track][sel_step]) p->drum[track][sel_step] = v > 0 ? 2 : 1; return; }
      if (e->id == VE_3) { if (track == T_BASS) p->bslide[sel_step] = v > 0; return; }
      if (e->id == VE_4) { enc_acc[3] += v; int st = (int)enc_acc[3]; if (st) { enc_acc[3] -= (float)st; set_track(track + st); } return; }
      return;
    }
    if (page == PG_RACK) {
      int d = v > 0 ? 1 : v < 0 ? -1 : 0;
      if (e->id == VE_4) { slot = ((slot + d) % CABLES + CABLES) % CABLES; return; }
      if (e->id <= VE_3) { rack_turn(e->id, v); return; }
    }
    if (e->id == VE_A) { enc_acc[4] += v; int st = (int)enc_acc[4]; if (st) { enc_acc[4] -= (float)st; set_track(track + st); } return; }
    if (e->id == VE_B) {
      if (track == T_BASS) param_turn(P_B_MODEL, v, 5);
      else if (track < T_BASS) { enc_acc[5] += v; int st = (int)enc_acc[5]; if (st) { enc_acc[5] -= (float)st; apply_kit(kit + st); } }
      return;
    }
    if (e->id <= VE_4) { int p = slot_param(e->id); if (p >= 0) param_turn(p, v, e->id); }
    if (page == PG_MIX && e->id == VE_2) vibe_tempo_set(PV(P_TEMPO));
    return;
  }
  case VIBE_EV_NOTE:
    if (e->down) qpush(1, e->id, (uint8_t)(vd_clamp(e->value, 0.05f, 1.0f) * 127.0f));
    else qpush(2, e->id, 0);
    return;
  case VIBE_EV_PAD:
    if (!e->down) return;
    if (page == PG_SEQ) { sel_step = e->id % STEPS; toggle_step(sel_step); }
    else if (e->id < 4) qpush(3, (uint8_t)e->id, e->value > 0.85f);
    return;
  case VIBE_EV_TOUCH: {
    if (e->id != VIBE_TOUCH_DOWN || help) return;
    int x = VIBE_TOUCH_X(e), y = VIBE_TOUCH_Y(e);
    if (y >= 40 && y < 68) { if (page == PG_RACK) cur_scene = tab_hit(x); else set_track(tab_hit(x)); return; }
    if (y >= 72 && y < 198) {
      if (page == PG_SEQ) {
        int c = (x - 10) / 57, rr = (y - 76) / 60;
        if (c >= 0 && c < 8 && rr >= 0 && rr < 2) { sel_step = rr * 8 + c; toggle_step(sel_step); }
      } else if (page == PG_RACK) {
        int c = x < 240 ? 0 : 1, rr = (y - 76) / 20;
        if (rr >= 0 && rr < 6) slot = c * 6 + rr;
      } else if (page == PG_SOUND) {
        int rr = (y - 76) / 18, c = (x - 64) / 25;
        if (rr >= 0 && rr < T_COUNT) {
          set_track(rr);
          if (c >= 0 && c < STEPS) { sel_step = c; toggle_step(c); }
        }
      }
    }
    return;
  }
  case VIBE_EV_SAVE: save_state(); return;
  case VIBE_EV_PARAM:
    if (e->id == P_TEMPO) vibe_tempo_set(PV(P_TEMPO));
    if (e->id == P_MIX_SELECT) { int t = (int)(PV(P_MIX_SELECT) + 0.5f) - 1; if (t >= 0 && t < T_MOD) track = t; }
    return;
  default: return;
  }
}

// ---------------------------------------------------------------------------------------------------------------
// drawing
// ---------------------------------------------------------------------------------------------------------------
#define BG 0x0E1016
#define PANEL 0x1B1F2A
#define DIM 0x6A7183
#define TXT 0xE8ECF4
#define ACCENT 0x4AB8FF

static const char *const NOTE_N[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
static char *note_name(int n, char *b)
{
  char o[8]; strcpy(b, NOTE_N[n % 12]); vg_itoa(n / 12 - 1, o); strcpy(b + strlen(b), o); return b;
}

static void fmt_param(int p, char *b)
{
  const vibe_param *d = &PARAMS[p];
  float v = PV(p);
  char t[16];
  if (d->choices) { strcpy(b, d->choices[(int)(v - d->min + 0.5f)]); return; }
  if (p == P_M1_RATE || p == P_M2_RATE || p == P_RND_RATE) { float hz = rate_hz(v); vg_ftoa(hz, hz < 1 ? 2 : 1, b); strcpy(b + strlen(b), " Hz"); return; }
  if (p == P_B_CUTOFF) { float hz = cutoff_hz(v); if (hz >= 1000) { vg_ftoa(hz / 1000.0f, 1, b); strcpy(b + strlen(b), " kHz"); } else { vg_itoa((int)hz, b); strcpy(b + strlen(b), " Hz"); } return; }
  if (p == P_B_TONE) {
    int m = (int)(PV(P_B_MODEL) + 0.5f);
    if (m == 1) { strcpy(b, v < 0.5f ? "SAW" : "SQUARE"); return; }
    if (m == 3) { static const char *const R[4] = { "x 0.5", "x 1", "x 2", "x 3" }; strcpy(b, R[(int)vd_clamp(v * 4.0f, 0, 3)]); return; }
  }
  if (!strcmp(d->unit, "%")) { vg_itoa((int)(v * 100.0f + 0.5f), b); strcpy(b + strlen(b), "%"); return; }
  if (!strcmp(d->unit, "s")) {
    if (v < 1.0f) { vg_itoa((int)(v * 1000.0f + 0.5f), b); strcpy(b + strlen(b), " ms"); }
    else { vg_ftoa(v, 2, b); strcpy(b + strlen(b), " s"); }
    return;
  }
  vg_itoa((int)(v + 0.5f), t); strcpy(b, t);
  if (!strcmp(d->unit, "Hz")) strcpy(b + strlen(b), " Hz");
}

static void value_col(int i, const char *label, const char *val, float t01, int bipolar, uint32_t col)
{
  int x = 10 + i * 115;
  vg_round(x, 202, 110, 76, 6, PANEL);
  vg_text(label, x + 55, 208, VG_SMALL, DIM, VG_CENTER);
  vg_text(val, x + 55, 228, VG_BIG, TXT, VG_CENTER);
  vg_rect(x + 10, 262, 90, 5, 0x2A3040);
  if (t01 >= 0.0f) {
    t01 = vd_clamp(t01, 0.0f, 1.0f);
    if (bipolar) { int m = x + 55, e = x + 10 + (int)(90.0f * t01); vg_rect(m < e ? m : e, 262, m < e ? e - m : m - e + 1, 5, col); }
    else vg_rect(x + 10, 262, (int)(90.0f * t01), 5, col);
    vibe_led_ring(VE_1 + i, t01, bipolar);
  }
  vf_encoder(VE_1 + i, x, 202, 110, 76);
}

static void soft_keys(const char *const *names, const int *lit, uint32_t col)
{
  for (int i = 0; i < 6; i++) {
    int x = i * 80;
    if (lit && lit[i]) vg_round(x + 4, 288, 72, 28, 5, col);
    else vg_round(x + 4, 288, 72, 28, 5, 0x161A23);
    vg_text(names[i], x + 40, 295, VG_BOLD, lit && lit[i] ? 0x0E1016 : TXT, VG_CENTER);
    vf_key(VB_F1 + i, x + 4, 288, 72, 28);
  }
}

static void tabs(const char *const *names, int sel, const uint32_t *cols)
{
  for (int i = 0; i < 6; i++) {
    int x = 10 + i * 77;
    uint32_t c = cols ? cols[i] : ACCENT;
    vg_round(x, 41, 73, 26, 5, sel == i ? c : PANEL);
    vg_text(names[i], x + 36, 46, VG_MED, sel == i ? 0x0E1016 : vg_mix(c, DIM, 0.35f), VG_CENTER);
  }
}

static const char *labels_now[6];
static void set_labels(const char *const *names)
{
  for (int i = 0; i < 6; i++) if (labels_now[i] != names[i]) { labels_now[i] = names[i]; vibe_label(VB_F1 + i, names[i]); }
}

static uint32_t pad_now[16];
static void pad_light(int i, uint32_t c) { if (pad_now[i] != c + 1) { pad_now[i] = c + 1; vibe_led_pad(i, c, c ? 1.0f : 0.0f); } }

static int step_val(const pattern *p, int t, int s)
{
  if (t < T_BASS) return p->drum[t][s];
  if (t == T_BASS) return p->bon[s] ? (p->bacc[s] ? 2 : 1) : 0;
  return p->mod[s] ? 1 : 0;
}

static const char *const HELP[] = {
  "K1 - K6", "pages: SOUND ENV RACK MIX FX SEQ", "A", "track (SEQ: step)", "B", "sound: bass model / drum kit (SEQ: step value)",
  "RACK", "enc 1-3 source, dest, amount; enc 4 cable; F1-F6 scenes",
  "DATA", "pattern 1 - 8 (switches at the bar)", "ENC 1 - 4", "the four values on the page", "F1 - F6", "tracks / scenes / mutes / seq tools",
  "PLAY / STOP", "start, stop", "KEYS / MIDI", "play the bass live", "PADS 1 - 4", "kick, snare, hat, clap (SEQ: the 16 steps)",
  "SHIFT + ENC", "fine steps (SEQ: octave)", "RETURN", "back to SOUND", "HOME", "this overview",
};

void vibe_on_draw(uint16_t *fb)
{
  (void)fb;
  char b[32], t[16];
  vg_clear(BG);
  if (help) { vg_controls("TANGLE", HELP, sizeof HELP / sizeof HELP[0] / 2); return; }
  vf_begin();
  int ap = apat_view, ps = play_step;
  const pattern *pp = &PAT[ap];
  const pattern *ep = &PAT[next_pat];
  uint32_t tc = TRACK_COL[track];

  // header
  {                                              // the sound's name, big: the model, the kit, or the scene
    const char *snd = track == T_BASS ? MODELS[(int)(PV(P_B_MODEL) + 0.5f)] : track == T_MOD ? SCENE_NAMES[cur_scene] : KIT_NAMES[kit];
    if (page == PG_RACK) snd = SCENE_NAMES[cur_scene];
    int x = 12 + vg_text(page == PG_RACK ? "SCENE" : TRACK_NAMES[track], 12, 13, VG_MED, page == PG_RACK ? 0xC77DFF : tc, VG_LEFT) + 8;
    vg_text(snd, x, 8, VG_BIG, TXT, VG_LEFT);
    vg_text(PAGE_NAMES[page], 260, 15, VG_SMALL, DIM, VG_LEFT);
  }
  strcpy(b, "P"); vg_itoa(ap + 1, t); strcpy(b + 1, t);
  if (next_pat != ap) { strcpy(b + strlen(b), " > P"); vg_itoa(next_pat + 1, t); strcpy(b + strlen(b), t); }
  vg_text(b, 318, 15, VG_MED, TXT, VG_LEFT);
  const vibe_transport_info *tp = vibe_transport();
  vg_itoa((int)((tp->has && tp->bpm > 0) ? tp->bpm + 0.5f : PV(P_TEMPO) + 0.5f), b);
  vg_text(b, 440, 15, VG_MED, DIM, VG_RIGHT);
  if (is_playing) vg_tri(450, 14, 450, 30, 466, 22, 0x5ADFA0); else vg_rect(451, 15, 14, 14, DIM);

  // tab row
  if (page == PG_RACK) { static const uint32_t SC[6] = { 0xC77DFF, 0xC77DFF, 0xC77DFF, 0xC77DFF, 0xC77DFF, 0xC77DFF }; tabs(SCENE_NAMES, cur_scene, SC); }
  else tabs(TRACK_NAMES, track, TRACK_COL);

  // the middle
  if (page == PG_SOUND) {
    for (int r = 0; r < T_COUNT; r++) {
      int y = 76 + r * 18;
      vg_text(TRACK_NAMES[r], 12, y + 2, VG_SMALL, r == track ? TRACK_COL[r] : DIM, VG_LEFT);
      for (int s = 0; s < STEPS; s++) {
        int x = 64 + s * 25, v = step_val(pp, r, s);
        uint32_t c = v ? (v == 2 ? TRACK_COL[r] : vg_mix(TRACK_COL[r], BG, 0.45f)) : ((s & 3) == 0 ? 0x232836 : 0x191D27);
        if (r == T_MOD && pp->mod[s]) c = vg_mix(BG, TRACK_COL[r], (float)pp->mod[s] / 15.0f);
        vg_round(x, y, 22, 15, 3, c);
        if (s == ps) vg_frame(x - 1, y - 1, 24, 17, 1, 0xFFFFFF);
      }
    }
  } else if (page == PG_ENV) {
    float a = PV(P_B_ATTACK) / 0.3f, d = PV(P_B_DECAY) / 2.0f, amt = PV(P_B_ENVAMT);
    int x0 = 20, y0 = 190, w = 440, h = 100;
    float ax = x0 + 20 + a * 120, dx = ax + 30 + d * 260;
    vg_line((float)x0, (float)y0, ax, y0 - h * amt, 3, ACCENT);
    for (int i = 0; i < 24; i++) {
      float u0 = i / 24.0f, u1 = (i + 1) / 24.0f;
      vg_line(ax + (dx - ax) * u0, y0 - h * amt * vd_exp2(-u0 * 5), ax + (dx - ax) * u1, y0 - h * amt * vd_exp2(-u1 * 5), 3, ACCENT);
    }
    vg_line(dx, (float)y0, (float)(x0 + w), (float)y0, 1, DIM);
    vg_text("FILTER ENVELOPE", 20, 78, VG_SMALL, DIM, VG_LEFT);
  } else if (page == PG_FX) {
    static const char *const BOX[4] = { "COMP", "DRIVE + BLEND", "CAB", "OUT" };
    for (int i = 0; i < 4; i++) {
      int x = 12 + i * 117;
      vg_round(x, 110, 100, 50, 6, i == 3 ? 0x232836 : PANEL);
      vg_text(BOX[i], x + 50, 118, VG_SMALL, TXT, VG_CENTER);
      if (i == 2) vg_text(CABS[(int)(PV(P_B_CAB) + 0.5f)], x + 50, 136, VG_MED, ACCENT, VG_CENTER);
      if (i < 3) vg_tri(x + 103, 128, x + 103, 142, x + 113, 135, DIM);
    }
    vg_text("BASS CHAIN: lows stay clean, the drive works on the highs", 240, 172, VG_SMALL, DIM, VG_CENTER);
  } else if (page == PG_MIX) {
    for (int i = 0; i < 5; i++) {
      int x = 20 + i * 90, muted = PV(P_MIX1_MUTE + i) > 0.5f;
      float lv = PV(P_MIX1_LEVEL + i);
      vg_rect(x + 30, 80, 20, 100, 0x232836);
      vg_rect(x + 30, 80 + (int)(100 * (1 - lv)), 20, (int)(100 * lv), muted ? DIM : TRACK_COL[i]);
      vg_text(TRACK_NAMES[i], x + 40, 184, VG_SMALL, muted ? DIM : TXT, VG_CENTER);
    }
  } else if (page == PG_RACK) {
    const cable *cs = RACK[cur_scene];
    for (int i = 0; i < CABLES; i++) {
      int x = i < 6 ? 10 : 245, y = 76 + (i % 6) * 20;
      const cable *c = &cs[i];
      vg_round(x, y, 225, 18, 4, i == slot ? 0x3A2D52 : PANEL);
      if (c->src == S_NONE) { vg_text("empty", x + 8, y + 2, VG_SMALL, DIM, VG_LEFT); continue; }
      vg_text(SRC_NAMES[c->src], x + 8, y + 2, VG_SMALL, TXT, VG_LEFT);
      vg_text(DST_NAMES[c->dst], x + 110, y + 2, VG_SMALL, TXT, VG_LEFT);
      vg_itoa(c->amt, b); vg_text(b, x + 218, y + 2, VG_SMALL, c->amt < 0 ? 0xFF7A7A : 0x5ADFA0, VG_RIGHT);
      float m = vd_clamp(mod_view[(int)c->src], -1, 1);
      vg_rect(x + 80, y + 7, 22, 4, 0x2A3040);
      vg_rect(x + 91 + (m < 0 ? (int)(m * 11) : 0), y + 7, (int)(vd_absf(m) * 11) + 1, 4, 0xC77DFF);
    }
  } else if (page == PG_SEQ) {
    for (int s = 0; s < STEPS; s++) {
      int x = 10 + (s % 8) * 57, y = 76 + (s / 8) * 60, v = step_val(ep, track, s);
      uint32_t c = v ? (v == 2 ? tc : vg_mix(tc, BG, 0.45f)) : ((s & 3) == 0 ? 0x232836 : 0x191D27);
      vg_round(x, y, 53, 54, 6, c);
      if (track == T_BASS && ep->bon[s]) {
        vg_text(note_name(ep->bnote[s], b), x + 26, y + 18, VG_MED, 0x0E1016, VG_CENTER);
        if (ep->bslide[s]) vg_text("SLIDE", x + 26, y + 36, VG_SMALL, 0x0E1016, VG_CENTER);
      } else if (track == T_MOD) {
        int hgt = ep->mod[s] * 3;
        vg_rect(x + 8, y + 48 - hgt, 37, hgt, tc);
      } else if (track == T_HATS && v == 2) vg_text("OPEN", x + 26, y + 18, VG_SMALL, 0x0E1016, VG_CENTER);
      if (s == sel_step) vg_frame(x - 2, y - 2, 57, 58, 2, TXT);
      if (s == ps && ap == next_pat) vg_rect(x + 4, y + 50, 45, 3, 0xFFFFFF);
    }
  }

  // the four values
  if (page == PG_RACK) {
    const cable *c = &RACK[cur_scene][slot];
    value_col(0, "SOURCE", SRC_NAMES[c->src], -1.0f, 0, ACCENT);
    value_col(1, "DEST", DST_NAMES[c->dst], -1.0f, 0, ACCENT);
    vg_itoa(c->amt, b); strcpy(b + strlen(b), "%");
    value_col(2, "AMOUNT", b, ((float)c->amt + 100.0f) / 200.0f, 1, 0xC77DFF);
    vg_itoa(slot + 1, b); value_col(3, "CABLE", b, (float)slot / (CABLES - 1), 0, 0xC77DFF);
  } else if (page == PG_SEQ) {
    const char *l1 = track == T_BASS ? "NOTE" : track == T_MOD ? "VALUE" : "HIT";
    if (track == T_BASS) { if (ep->bon[sel_step]) note_name(ep->bnote[sel_step], b); else strcpy(b, "OFF"); }
    else if (track == T_MOD) vg_itoa(ep->mod[sel_step], b);
    else strcpy(b, ep->drum[track][sel_step] == 2 ? "ACCENT" : ep->drum[track][sel_step] ? "HIT" : "OFF");
    value_col(0, l1, b, -1.0f, 0, tc);
    value_col(1, "ACCENT", track == T_BASS ? (ep->bacc[sel_step] ? "ON" : "OFF") : track < T_BASS ? (ep->drum[track][sel_step] == 2 ? "ON" : "OFF") : "-", -1.0f, 0, tc);
    value_col(2, "SLIDE", track == T_BASS ? (ep->bslide[sel_step] ? "ON" : "OFF") : "-", -1.0f, 0, tc);
    value_col(3, "TRACK", TRACK_NAMES[track], -1.0f, 0, tc);
  } else {
    int model = (int)(PV(P_B_MODEL) + 0.5f);
    for (int i = 0; i < 4; i++) {
      int p = slot_param(i);
      if (p < 0) { value_col(i, "", "-", -1.0f, 0, tc); continue; }
      const char *lab = SHORT[p];
      if (p == P_B_TONE) lab = TONE_NAMES[model];
      if (p == P_B_BITE) lab = BITE_NAMES[model];
      fmt_param(p, b);
      const vibe_param *d = &PARAMS[p];
      value_col(i, lab, b, (PV(p) - d->min) / (d->max - d->min), 0, page == PG_SOUND || page == PG_MIX ? tc : ACCENT);
    }
    if (page == PG_SOUND) {
      if (track == T_BASS) { vg_text(MODELS[model], 12, 186, VG_SMALL, tc, VG_LEFT); vg_text(MODEL_NOTES[model], 80, 186, VG_SMALL, DIM, VG_LEFT); }
      else if (track < T_BASS) { strcpy(b, "KIT "); strcpy(b + 4, KIT_NAMES[kit]); vg_text(b, 12, 186, VG_SMALL, DIM, VG_LEFT); }
    }
  }

  // soft keys
  if (page == PG_RACK) {
    int lit[6] = { 0 }; lit[cur_scene] = 1;
    static const char *const SN[6] = { "GROOVE", "PUMP", "WOBBLE", "SPLASH", "DRIFT", "USER" };
    soft_keys(SN, lit, 0xC77DFF); set_labels(SN);
  } else if (page == PG_MIX) {
    static const char *const MN[6] = { "M KICK", "M SNARE", "M HATS", "M CLAP", "M BASS", "MIDI" };
    int lit[6]; for (int i = 0; i < 5; i++) lit[i] = PV(P_MIX1_MUTE + i) > 0.5f; lit[5] = PV(P_MIDI_OUT) > 0.5f;
    soft_keys(MN, lit, 0xFF7A7A); set_labels(MN);
  } else if (page == PG_SEQ) {
    static const char *const QN_[6] = { "CLEAR", "RANDOM", "COPY", "PASTE", "ROT <", "ROT >" };
    soft_keys(QN_, 0, ACCENT); set_labels(QN_);
  } else {
    int lit[6] = { 0 }; lit[track] = 1;
    soft_keys(TRACK_NAMES, lit, tc); set_labels(TRACK_NAMES);
  }
  vf_end(0xFF8A1F);

  // pads: the steps on SEQ, the four drums elsewhere
  for (int i = 0; i < 16; i++) {
    uint32_t c = 0;
    if (page == PG_SEQ) { int v = step_val(ep, track, i); c = i == ps ? 0xFFFFFF : v ? (v == 2 ? tc : vg_mix(tc, 0, 0.5f)) : 0; }
    else if (i < 4) c = TRACK_COL[i];
    pad_light(i, c);
  }
  vibe_link_page(PAGE_NAMES[page]);
}
