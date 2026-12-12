// KALI SMASH offline harness: runs the exact firmware DSP (../dsp) on the Mac.
//
//   render test                      latency/null test + loudness-vs-drive table for every type
//   render make-loop out.wav         writes a synthetic stereo drum/bass/pad loop (8 s, 48 kHz)
//   render in.wav out.wav key=value  renders a file through the chain
//
// Keys: mo mo.type mo.rate mo.fb mo.spread mo.chaos mo.crush mo.pre re re.type re.note re.color re.damp re.detune
//       re.freeze re.pre hpf res hdrv hfm hfm.src hspread hsfm hsfm.src hpf24 lpf lres lpf24 all(0/1) os(0/1) mix eqpow trim
//       a.type a.amt a.shape a.tone a.bias a.stereo a.mix a.trim  (same for b.)
//       sq sq.comp sq.clip sq.ceil sq.out sq.limit
// Types by name: a.type=TANH, sq.comp=GLUE, sq.clip=TANH, a.stereo=SIDE
#include "../dsp/chain.h"
#include "../dsp/outs.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <functional>

using namespace ks;

// ---------- WAV I/O ----------
static bool ReadWav(const char* path, std::vector<float>& l, std::vector<float>& r, int& sr)
{
    FILE* f = fopen(path, "rb");
    if(!f)
        return false;
    char     id[4];
    uint32_t sz;
    fread(id, 1, 4, f);
    fread(&sz, 4, 1, f);
    fread(id, 1, 4, f);
    int      ch = 0, bits = 0, fmt = 0;
    while(fread(id, 1, 4, f) == 4 && fread(&sz, 4, 1, f) == 1)
    {
        if(!memcmp(id, "fmt ", 4))
        {
            uint16_t a, c, ba, b;
            uint32_t s, br;
            fread(&a, 2, 1, f);
            fread(&c, 2, 1, f);
            fread(&s, 4, 1, f);
            fread(&br, 4, 1, f);
            fread(&ba, 2, 1, f);
            fread(&b, 2, 1, f);
            fseek(f, sz - 16, SEEK_CUR);
            fmt  = a;
            ch   = c;
            sr   = s;
            bits = b;
            if(fmt == 0xFFFE)
                fmt = bits == 32 ? 3 : 1; // extensible: guess from width (fine for our files)
        }
        else if(!memcmp(id, "data", 4))
        {
            int                  bps = bits / 8;
            size_t               frames = sz / (bps * ch);
            std::vector<uint8_t> raw(sz);
            fread(raw.data(), 1, sz, f);
            l.resize(frames);
            r.resize(frames);
            for(size_t i = 0; i < frames; i++)
                for(int c = 0; c < ch && c < 2; c++)
                {
                    const uint8_t* p = &raw[(i * ch + c) * bps];
                    float          v = 0.f;
                    if(fmt == 3 && bits == 32)
                        memcpy(&v, p, 4);
                    else if(bits == 16)
                        v = (int16_t)(p[0] | (p[1] << 8)) / 32768.f;
                    else if(bits == 24)
                        v = (int32_t)((p[0] << 8) | (p[1] << 16) | (p[2] << 24)) / 2147483648.f;
                    else if(bits == 32)
                        v = (int32_t)(p[0] | (p[1] << 8) | (p[2] << 16) | (p[3] << 24)) / 2147483648.f;
                    (c == 0 ? l : r)[i] = v;
                }
            if(ch == 1)
                r = l;
            fclose(f);
            return true;
        }
        else
            fseek(f, sz + (sz & 1), SEEK_CUR);
    }
    fclose(f);
    return false;
}

static void WriteWav(const char* path, const std::vector<float>& l, const std::vector<float>& r, int sr)
{
    FILE*    f      = fopen(path, "wb");
    uint32_t frames = l.size(), data = frames * 6, riff = 36 + data, s = sr, br = sr * 6, fmtsz = 16;
    uint16_t pcm = 1, ch = 2, ba = 6, bits = 24;
    fwrite("RIFF", 1, 4, f);
    fwrite(&riff, 4, 1, f);
    fwrite("WAVEfmt ", 1, 8, f);
    fwrite(&fmtsz, 4, 1, f);
    fwrite(&pcm, 2, 1, f);
    fwrite(&ch, 2, 1, f);
    fwrite(&s, 4, 1, f);
    fwrite(&br, 4, 1, f);
    fwrite(&ba, 2, 1, f);
    fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f);
    fwrite(&data, 4, 1, f);
    for(uint32_t i = 0; i < frames; i++)
        for(int c = 0; c < 2; c++)
        {
            float   v = clampf((c ? r : l)[i], -1.f, 1.f);
            int32_t q = (int32_t)lrintf(v * 8388607.f);
            uint8_t b[3] = {(uint8_t)q, (uint8_t)(q >> 8), (uint8_t)(q >> 16)};
            fwrite(b, 1, 3, f);
        }
    fclose(f);
}

// ---------- synthetic loop: kick, snare, hats, bass, pad at 120 bpm ----------
static void MakeLoop(std::vector<float>& l, std::vector<float>& r, float seconds = 8.f)
{
    const int   n    = (int)(seconds * kSampleRate);
    const float step = kSampleRate * 60.f / 120.f / 4.f; // 16ths
    l.assign(n, 0.f);
    r.assign(n, 0.f);
    uint32_t rng = 12345;
    auto     noise = [&]() {
        rng = rng * 1664525u + 1013904223u;
        return (int32_t)rng / 2147483648.f;
    };
    float hpz = 0.f, bassPh = 0.f, bassLp = 0.f, padPh[3] = {0, 0, 0};
    const float padHz[3] = {220.f, 261.63f, 329.63f};
    for(int i = 0; i < n; i++)
    {
        int   s16 = (int)(i / step);
        float t   = (i - s16 * step) / kSampleRate; // time since this 16th
        int   pos = s16 % 16;
        float L = 0.f, R = 0.f;
        // kick on 1, 5, 9, 13 (and 11)
        if(pos % 4 == 0 || pos == 10)
        {
            float f = 45.f + 120.f * expf(-t * 40.f);
            float k = sinf(2.f * kPi * f * t) * expf(-t * 7.f) * 0.55f;
            L += k;
            R += k;
        }
        // snare on 5 and 13
        if(pos == 4 || pos == 12)
        {
            float sn = (noise() * 0.5f + sinf(2.f * kPi * 190.f * t) * 0.3f) * expf(-t * 18.f) * 0.4f;
            L += sn * 0.9f;
            R += sn;
        }
        // hats every 16th, panned
        {
            float nz = noise();
            float hp = nz - hpz;
            hpz      = nz;
            float h  = hp * expf(-t * (pos % 2 ? 60.f : 30.f)) * 0.12f;
            L += h * 0.6f;
            R += h;
        }
        // bass: saw following the kick, A1
        {
            bassPh += 55.f / kSampleRate;
            if(bassPh >= 1.f)
                bassPh -= 1.f;
            float saw = 2.f * bassPh - 1.f;
            bassLp += 0.05f * (saw - bassLp);
            float env = (pos % 2 == 0) ? expf(-t * 6.f) : 0.3f * expf(-t * 10.f);
            L += bassLp * env * 0.25f;
            R += bassLp * env * 0.25f;
        }
        // pad: soft triangle chord, slightly wide
        for(int v = 0; v < 3; v++)
        {
            padPh[v] += padHz[v] * (1.f + 0.002f * v) / kSampleRate;
            if(padPh[v] >= 1.f)
                padPh[v] -= 1.f;
            float tri = 4.f * fabsf(padPh[v] - 0.5f) - 1.f;
            (v == 1 ? L : R) += tri * 0.035f;
            (v == 1 ? R : L) += tri * 0.02f;
        }
        l[i] = L;
        r[i] = R;
    }
}

// ---------- params from key=value ----------
static int Lookup(const char* v, const char* const* names, int count)
{
    for(int i = 0; i < count; i++)
        if(!strcasecmp(v, names[i]))
            return i;
    return atoi(v);
}

static void SetParam(ChainParams& p, const char* kv)
{
    std::string s(kv);
    size_t      eq = s.find('=');
    if(eq == std::string::npos)
        return;
    std::string k = s.substr(0, eq);
    const char* v = s.c_str() + eq + 1;
    float       f = atof(v);
    if(k == "hpf") p.hpfCut = f;
    else if(k == "res") p.hpfRes = f;
    else if(k == "hdrv") p.hpfDrive = f;
    else if(k == "hfm") p.hpfFm = f;
    else if(k == "hfm.src") p.hpfFmSrc = Lookup(v, kHpfFmNames, HPF_FM_NUM);
    else if(k == "hspread") p.hpfSpread = f;
    else if(k == "hsfm") p.hpfSprFm = f;
    else if(k == "hsfm.src") p.hpfSprSrc = Lookup(v, kHpfSprNames, HPF_SPR_NUM);
    else if(k == "mo") p.motion.amount = f;
    else if(k == "mo.type") p.motion.type = Lookup(v, kMotionTypeNames, MOTION_NUM_TYPES);
    else if(k == "mo.rate") p.motion.rate = f;
    else if(k == "mo.fb") p.motion.feedback = f;
    else if(k == "mo.spread") p.motion.spread = f;
    else if(k == "mo.chaos") p.motion.chaos = f;
    else if(k == "mo.crush") p.motion.crush = f;
    else if(k == "mo.pre") p.motionPre = f > 0;
    else if(k == "re") p.reso.amount = f;
    else if(k == "re.type") p.reso.type = Lookup(v, kResoTypeNames, RESO_NUM_TYPES);
    else if(k == "re.note") p.reso.note = f;
    else if(k == "re.color") p.reso.color = f;
    else if(k == "re.damp") p.reso.damp = f;
    else if(k == "re.detune") p.reso.detune = f;
    else if(k == "re.freeze") p.reso.freeze = f > 0;
    else if(k == "re.pre") p.resoPre = f > 0;
    else if(k == "hpf24") p.hpf24 = f > 0;
    else if(k == "lpf") p.lpfCut = f;
    else if(k == "lres") p.lpfRes = f;
    else if(k == "lpf24") p.lpf24 = f > 0;
    else if(k == "all") p.filtersAll = f > 0;
    else if(k == "os") p.oversample = f > 0;
    else if(k == "mix") p.mix = f;
    else if(k == "eqpow") p.mixEqPow = f > 0;
    else if(k == "trim") p.inTrimDb = f;
    else if(k == "sq") p.squash.amount = f;
    else if(k == "sq.comp") p.squash.comp = Lookup(v, kCompTypeNames, COMP_NUM_TYPES);
    else if(k == "sq.clip") p.squash.clip = Lookup(v, kClipTypeNames, CLIP_NUM_TYPES);
    else if(k == "sq.ceil") p.squash.ceilingDb = f;
    else if(k == "sq.out") p.squash.outDb = f;
    else if(k == "sq.limit") p.squash.limitDb = f;
    else if(k.size() > 2 && (k[0] == 'a' || k[0] == 'b') && k[1] == '.')
    {
        DriveParams& d = p.drive[k[0] == 'b'];
        std::string  sub = k.substr(2);
        if(sub == "type") d.type = Lookup(v, kDriveTypeNames, DRIVE_NUM_TYPES);
        else if(sub == "amt") d.amount = f;
        else if(sub == "shape") d.shape = f;
        else if(sub == "tone") d.tone = f;
        else if(sub == "bias") d.bias = f;
        else if(sub == "stereo") d.stereo = Lookup(v, kStereoModeNames, STEREO_NUM_MODES);
        else if(sub == "mix") d.stageMix = f;
        else if(sub == "trim") d.trimDb = f;
        else fprintf(stderr, "unknown key %s\n", kv);
    }
    else
        fprintf(stderr, "unknown key %s\n", kv);
}

static void Run(const ChainParams& p, const std::vector<float>& l, const std::vector<float>& r,
                std::vector<float>& ol, std::vector<float>& orr, int* clipBlocks = nullptr)
{
    static Chain chain; // big; reset by re-construction
    chain = Chain();
    chain.Init();
    ol.resize(l.size());
    orr.resize(r.size());
    ChainMeters m;
    int         clips = 0;
    static const int blk = getenv("KS_BLOCK") ? atoi(getenv("KS_BLOCK")) : 48; // the firmware's NZ BLOCK test
    int acc = 48; // as the firmware: reconfigure once per 48 samples, process in blocks of blk
    for(size_t i = 0; i < l.size(); i += blk)
    {
        int  n   = (int)std::min<size_t>(blk, l.size() - i);
        bool cfg = (acc += n) >= 48;
        if(cfg)
            acc -= 48;
        chain.Process(p, &l[i], &r[i], &ol[i], &orr[i], n, m, cfg, blk < 48);
    }
    if(clipBlocks)
        *clipBlocks = clips;
}

static float Rms(const std::vector<float>& a, size_t from = 0)
{
    double s = 0;
    for(size_t i = from; i < a.size(); i++)
        s += (double)a[i] * a[i];
    return sqrtf(s / (a.size() - from));
}

// Level in one octave band around fc (two cascaded 2-pole bandpasses), dB
static float BandDb(const std::vector<float>& a, float fc)
{
    float  g = tanf(3.14159265f * fc / 48000.f), k = 1.41421356f; // Q ~0.7: about an octave wide
    float  a1 = 1.f / (1.f + g * (g + k)), a2 = g * a1, a3 = g * a2;
    float  s[2][2] = {};
    double e       = 0;
    for(size_t i = 0; i < a.size(); i++)
    {
        float v = a[i];
        for(int st = 0; st < 2; st++)
        {
            float v3 = v - s[st][1], v1 = a1 * s[st][0] + a2 * v3, v2 = s[st][1] + a2 * s[st][0] + a3 * v3;
            s[st][0] = 2.f * v1 - s[st][0];
            s[st][1] = 2.f * v2 - s[st][1];
            v        = k * v1; // bandpass, unity peak
        }
        if(i >= 4800)
            e += (double)v * v;
    }
    return 10.f * log10f((float)(e / (a.size() - 4800)) + 1e-20f);
}

static int Test()
{
    std::vector<float> l, r, ol, orr;
    MakeLoop(l, r, 4.f);
    int fails = 0;

    // 1. Null test: with the drives off, the wet path (through the oversampler) must line up with the dry
    //    path (a plain kLatency delay) sample for sample, or blending them would comb-filter. Compare
    //    mix=1 against mix=0 and also search +-4 samples for the best-matching lag (must be 0).
    for(int os : {1, 0})
    {
        ChainParams p;
        p.oversample       = os;
        p.squash.ceilingDb = 0.f; p.squash.limitDb = 0.f;
        p.squash.clip      = CLIP_HARD;
        std::vector<float> dl, dr;
        p.mix = 0.f;
        Run(p, l, r, dl, dr);
        p.mix = 1.f;
        Run(p, l, r, ol, orr);
        int    bestLag = 0;
        double best    = 1e30;
        for(int lag = -4; lag <= 4; lag++)
        {
            double err = 0, sig = 0;
            for(size_t i = 4800; i < l.size() - 8; i++)
            {
                float d = ol[i + lag] - dl[i];
                err += d * d;
                sig += dl[i] * dl[i];
            }
            double db = 10.0 * log10(err / sig + 1e-20);
            if(db < best)
            {
                best    = db;
                bestLag = lag;
            }
        }
        bool ok = bestLag == 0 && best < -40.0;
        printf("null  os=%d  wet vs dry: best lag %d, error %6.1f dB %s\n", os, bestLag, best,
               ok ? "ok" : "FAIL");
        fails += !ok;
    }

    // 2. Loudness vs drive: each type must never get quieter as the amount goes up (the Bribes rule).
    //    Measured before SQUASH by setting the ceiling to 0 dB with a HARD clip (so only overs count).
    printf("\nRMS dB vs drive amount (wet only, squash transparent)\n%-6s", "type");
    const float amts[] = {0.f, 0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.f};
    for(float a : amts)
        printf(" %5.1f", a);
    printf("\n");
    for(int t = 1; t < DRIVE_NUM_TYPES; t++)
    {
        printf("%-8s", kDriveTypeNames[t]);
        float prev = -999.f;
        bool  dropped = false;
        for(float a : amts)
        {
            ChainParams p;
            p.drive[0].type    = t;
            p.drive[0].amount  = a;
            p.squash.ceilingDb = 0.f; p.squash.limitDb = 0.f;
            p.squash.clip      = CLIP_HARD;
            Run(p, l, r, ol, orr);
            float db = gainToDb(Rms(ol, 4800));
            printf(" %5.1f", db);
            if(!IsCrushType(t) && t != DRIVE_XOR && t != DRIVE_WRAP && db < prev - 0.5f)
                dropped = true;
            prev = db;
        }
        printf("%s\n", dropped ? "  <- gets quieter" : "");
        fails += dropped;
    }
    // 3. SHAPE must be a deliberate control. Measured as the change in tonal balance: level in eight
    //    octave bands (63 Hz .. 8 kHz) for SHP fully CCW vs fully CW, averaged |dB| across bands, plus
    //    the waveform difference. At DRV 30% and 60%; under 3 dB average band change counts as too subtle
    //    unless the waveform difference is big (above -6 dB: time-based or gating changes).
    printf("\nSHAPE effect (avg octave-band change dB / waveform difference dB), SHP CCW vs CW\n");
    printf("%-8s %16s %16s\n", "type", "DRV 30%", "DRV 60%");
    for(int t = 1; t < DRIVE_NUM_TYPES; t++)
    {
        printf("%-8s", kDriveTypeNames[t]);
        bool weak = false;
        for(float amt : {0.3f, 0.6f})
        {
            std::vector<float> a0l, a0r, a1l, a1r;
            ChainParams        p;
            p.drive[0].type    = t;
            p.drive[0].amount  = amt;
            p.squash.ceilingDb = 0.f; p.squash.limitDb = 0.f;
            p.squash.clip      = CLIP_HARD;
            p.drive[0].shape   = 0.f;
            Run(p, l, r, a0l, a0r);
            p.drive[0].shape = 1.f;
            Run(p, l, r, a1l, a1r);
            double d = 0, sg = 0;
            for(size_t i = 4800; i < l.size(); i++)
            {
                d += (a1l[i] - a0l[i]) * (a1l[i] - a0l[i]);
                sg += a0l[i] * a0l[i] + a1l[i] * a1l[i];
            }
            float wave = 10.f * log10f(2.f * d / sg + 1e-20);
            float band = 0.f;
            for(int k = 0; k < 8; k++)
            {
                float fc = 63.f * (float)(1 << k);
                band += fabsf(BandDb(a1l, fc) - BandDb(a0l, fc));
            }
            band /= 8.f;
            bool w = band < 3.f && wave < -6.f;
            weak |= w;
            printf("   %5.1f / %5.1f%s", band, wave, w ? "*" : " ");
        }
        printf("%s\n", weak ? "  <- too subtle" : "");
        fails += weak;
    }

    // 4. MS-20 HPF: self-oscillates from silence at full RES with a bounded level and a pitch that follows
    //    the cutoff; stays quiet below the threshold; never blows up anywhere on the knobs.
    printf("\nMS-20 HPF\n");
    {
        std::vector<float> zl(48000 * 2, 0.f), zr(48000 * 2, 0.f);
        for(float cut : {0.3f, 0.5f, 0.7f})
            for(float res : {0.7f, 0.85f, 1.f})
            {
                Ms20Hpf f;
                ol.assign(zl.size(), 0.f);
                for(size_t i = 0; i < zl.size(); i++)
                    ol[i] = f.Process(0.f, CutoffToW(HpfHz(cut)), Ms20Feedback(res), 1.f, 0.f, false);
                float pk = 0.f;
                int   zc = 0;
                for(size_t i = 48000; i < ol.size(); i++)
                {
                    pk = fmaxf(pk, fabsf(ol[i]));
                    zc += (ol[i] >= 0.f) != (ol[i - 1] >= 0.f);
                }
                float hz = zc * 0.5f; // one second of crossings / 2
                bool  ok = res < 0.8f ? pk < 0.01f : (pk > 0.2f && pk < 1.2f && hz > HpfHz(cut) * 0.5f && hz < HpfHz(cut) * 1.6f);
                printf("cut %.1f (%5.0f Hz) res %.1f: peak %.3f, pitch %6.0f Hz %s\n", cut, HpfHz(cut), res, pk,
                       hz, ok ? "ok" : "FAIL");
                fails += !ok;
            }
        float worst = 0.f;
        bool  bad   = false;
        for(float cut = 0.f; cut <= 1.f; cut += 0.1f)
            for(float res : {0.f, 0.5f, 0.85f, 1.f})
                for(float drv : {0.f, 0.5f, 1.f})
                    for(int s24 : {0, 1})
                    {
                        ChainParams p;
                        p.hpfCut = cut;
                        p.hpfRes = res;
                        p.hpfDrive = drv;
                        p.hpf24  = s24;
                        p.squash.ceilingDb = 0.f; p.squash.limitDb = 0.f;
                        p.squash.clip      = CLIP_HARD;
                        p.squash.outDb     = -24.f; // look at the level before the converter clamp
                        Run(p, l, r, ol, orr);
                        for(float v : ol)
                        {
                            if(!std::isfinite(v))
                                bad = true;
                            worst = fmaxf(worst, fabsf(v));
                        }
                    }
        printf("sweep of cutoff x res x drive x slope: %s, peak %.2f (at -24 dB out)\n", bad ? "NaN FAIL" : "finite ok",
               worst);
        fails += bad;
    }

    // 5. MOTION and RESO: every type at a few settings stays finite and bounded, and does something.
    //    Levels measured before SQUASH (ceiling 0 dB, HARD clip, OUT -24 dB so nothing is clamped).
    printf("\nMOTION / RESO: RMS change vs off, peak (pre-squash), effect (difference vs off)\n");
    {
        auto runFx = [&](ChainParams p, float& rmsDb, float& peak, float& effDb) {
            p.squash.ceilingDb = 0.f; p.squash.limitDb = 0.f;
            p.squash.clip      = CLIP_HARD;
            p.squash.outDb     = -24.f;
            std::vector<float> ref_l, ref_r;
            ChainParams        q = p;
            q.motion.amount = 0.f;
            q.reso.amount   = 0.f;
            Run(q, l, r, ref_l, ref_r);
            Run(p, l, r, ol, orr);
            double e = 0, s0 = 0, s1 = 0;
            peak     = 0.f;
            bool nan = false;
            for(size_t i = 4800; i < ol.size(); i++)
            {
                if(!std::isfinite(ol[i]) || !std::isfinite(orr[i]))
                    nan = true;
                peak = fmaxf(peak, fmaxf(fabsf(ol[i]), fabsf(orr[i])) * 15.85f);
                e += (ol[i] - ref_l[i]) * (ol[i] - ref_l[i]);
                s0 += ref_l[i] * ref_l[i];
                s1 += ol[i] * ol[i];
            }
            rmsDb = 10.f * log10f((float)(s1 / s0));
            effDb = 10.f * log10f((float)(e / s0) + 1e-20f);
            return !nan;
        };
        for(int t = 0; t < MOTION_NUM_TYPES; t++)
            for(float amt : {0.5f, 1.f})
                for(float fb : {0.f, -1.f, 1.f})
                {
                    if(amt < 1.f && fb != 0.f)
                        continue;
                    ChainParams p;
                    p.motion.type     = t;
                    p.motion.amount   = amt;
                    p.motion.feedback = fb;
                    float rms, pk, eff;
                    bool  ok = runFx(p, rms, pk, eff);
                    ok       = ok && pk < 4.f && eff > -25.f;
                    printf("MOTION %-8s amt %.1f fb %+.0f: %+5.1f dB, peak %4.2f, effect %6.1f dB %s\n",
                           kMotionTypeNames[t], amt, fb, rms, pk, eff, ok ? "ok" : "FAIL");
                    fails += !ok;
                }
        for(int t = 0; t < RESO_NUM_TYPES; t++)
            for(float amt : {0.5f, 0.9f, 1.f})
                for(float note : {28.f, 48.f, 84.f})
                {
                    if(amt != 0.9f && note != 48.f)
                        continue;
                    ChainParams p;
                    p.reso.type   = t;
                    p.reso.amount = amt;
                    p.reso.note   = note;
                    float rms, pk, eff;
                    bool  ok = runFx(p, rms, pk, eff);
                    ok       = ok && pk < 4.f && eff > -25.f;
                    printf("RESO   %-8s amt %.1f note %2.0f: %+5.1f dB, peak %4.2f, effect %6.1f dB %s\n",
                           kResoTypeNames[t], amt, note, rms, pk, eff, ok ? "ok" : "FAIL");
                    fails += !ok;
                }
        // freeze: 2 s of loop, then 2 s of silence; the frozen ring must still be there in the last second
        std::vector<float> fl(l.begin(), l.begin() + 96000), fr(r.begin(), r.begin() + 96000);
        fl.resize(192000, 0.f);
        fr.resize(192000, 0.f);
        for(int t : {RESO_COMB, RESO_CHORD, RESO_MODAL, RESO_KARPLUS})
        {
            ChainParams p;
            p.reso.type        = t;
            p.reso.amount      = 0.9f;
            p.squash.ceilingDb = 0.f; p.squash.limitDb = 0.f;
            p.squash.clip      = CLIP_HARD;
            p.squash.outDb     = -24.f;
            // play at 0.9, then freeze for the silent half
            static Chain ch;
            ch = Chain();
            ch.Init();
            ChainMeters m;
            std::vector<float> o1(fl.size()), o2(fl.size());
            for(size_t i = 0; i < fl.size(); i += 48)
            {
                p.reso.freeze = i >= 90000;
                ch.Process(p, &fl[i], &fr[i], &o1[i], &o2[i], 48, m);
            }
            double e = 0;
            for(size_t i = 144000; i < fl.size(); i++)
                e += o1[i] * o1[i];
            float db = 10.f * log10f((float)(e / 48000.0) * 251.f + 1e-20f); // +24 dB back
            bool  ok = db > -40.f && std::isfinite(db) && db < 6.f;
            printf("RESO   %-8s freeze: last second of silence at %6.1f dB RMS %s\n", kResoTypeNames[t], db,
                   ok ? "ok" : "FAIL");
            fails += !ok;
        }
    }

    // 6. BYPASS: with everything cranked, bypass must land on the untouched input (SQUASH transparent).
    printf("\nBYPASS and output sources\n");
    {
        ChainParams p;
        p.hpfCut = 0.5f; p.hpfRes = 0.9f; p.lpfCut = 0.4f;
        p.drive[0].type = DRIVE_FUZZ; p.drive[0].amount = 0.9f;
        p.motion.amount = 0.8f; p.reso.amount = 0.8f; p.reso.type = RESO_KARPLUS;
        p.squash.ceilingDb = 0.f; p.squash.limitDb = 0.f; p.squash.clip = CLIP_HARD;
        p.bypass = true;
        Run(p, l, r, ol, orr);
        std::vector<float> dl(l.size(), 0.f); // the input, delayed by the chain latency and clamped like the DAC
        for(size_t i = Chain::kLatency; i < l.size(); i++)
            dl[i] = clampf(l[i - Chain::kLatency], -0.999f, 0.999f);
        double e = 0, sg = 0;
        for(size_t i = 9600; i < l.size(); i++)
        {
            e += (ol[i] - dl[i]) * (ol[i] - dl[i]);
            sg += dl[i] * dl[i];
        }
        float db = 10.f * log10f((float)(e / sg) + 1e-20f);
        bool  ok = db < -40.f;
        printf("bypass vs clean input: %.1f dB %s\n", db, ok ? "ok" : "FAIL");
        fails += !ok;

        OutSources o;
        OutParams  op;
        o.Configure(op);
        int   onsets = 0;
        float mn[SRC_NUM], mx[SRC_NUM];
        for(int k = 0; k < SRC_NUM; k++)
        {
            mn[k] = 9.f;
            mx[k] = -9.f;
        }
        for(size_t i = 0; i + 48 <= l.size(); i += 48)
        {
            o.ProcessBlock(&l[i], &r[i], 48, 0.3f, 4.f, 0.5f);
            onsets += o.Gate(GATE_TRANSIENT) ? 1 : 0;
            for(int k = 0; k < SRC_NUM; k++)
            {
                float v = o.Value(k);
                mn[k]   = fminf(mn[k], v);
                mx[k]   = fmaxf(mx[k], v);
            }
        }
        bool okr = true;
        for(int k = 1; k < SRC_NUM; k++)
        {
            bool inRange = mn[k] >= -1.f && mx[k] <= 1.f;
            bool moves   = mx[k] - mn[k] > 0.05f || k == SRC_BITE || k == SRC_GR || k == SRC_MOTION_LFO;
            okr &= inRange && moves;
            printf("  %-9s %+5.2f .. %+5.2f%s\n", kOutSourceNames[k], mn[k], mx[k], inRange && moves ? "" : "  FAIL");
        }
        printf("transient gate blocks over %.0f s of loop: %d %s\n", l.size() / 48000.f, onsets,
               onsets > 10 ? "ok" : "FAIL");
        fails += !okr + (onsets <= 10);
    }

    // 7. HPF audio FM and spread: finite and bounded everywhere; SELF on a mono input stays centred,
    //    SELF on an uneven input moves L and R apart; it changes the sound.
    printf("\nHPF audio FM\n");
    {
        auto run = [&](float fm, int src, float spr, const std::vector<float>& a, const std::vector<float>& b,
                       std::vector<float>& oa, std::vector<float>& ob) {
            ChainParams p;
            p.hpfCut = 0.35f; p.hpfRes = 0.7f; p.hpfFm = fm; p.hpfFmSrc = src; p.hpfSpread = spr;
            p.squash.ceilingDb = 0.f; p.squash.limitDb = 0.f; p.squash.clip = CLIP_HARD; p.squash.outDb = -24.f;
            Run(p, a, b, oa, ob);
        };
        bool bad = false;
        float pk = 0.f;
        for(float fm : {0.3f, 0.7f, 1.f})
            for(int src = 0; src < HPF_FM_NUM; src++)
                for(float spr : {-1.f, 0.f, 1.f})
                {
                    run(fm, src, spr, l, r, ol, orr);
                    for(size_t i = 4800; i < ol.size(); i++) // after SQUASH's output gain has settled
                    {
                        if(!std::isfinite(ol[i]) || !std::isfinite(orr[i]))
                            bad = true;
                        pk = fmaxf(pk, fmaxf(fabsf(ol[i]), fabsf(orr[i])) * 15.85f);
                    }
                }
        printf("sweep fm x src x spread: %s, peak %.2f (pre-squash)\n", bad ? "NaN FAIL" : "finite ok", pk);
        fails += bad || pk > 4.f;
        std::vector<float> m(l.size()), o0l, o0r;
        for(size_t i = 0; i < l.size(); i++)
            m[i] = 0.5f * (l[i] + r[i]);
        run(0.7f, HPF_FM_SELF, 0.f, m, m, ol, orr);
        double d = 0, sg = 0;
        for(size_t i = 4800; i < ol.size(); i++)
        {
            d += (ol[i] - orr[i]) * (ol[i] - orr[i]);
            sg += ol[i] * ol[i];
        }
        float monoDb = 10.f * log10f((float)(d / sg) + 1e-20f);
        std::vector<float> lr(l), rr2(r);
        for(size_t i = 0; i < l.size(); i++)
            rr2[i] = 0.8f * m[i]; // the same mix, right side 2 dB down: uneven
        for(size_t i = 0; i < l.size(); i++)
            lr[i] = m[i];
        run(0.7f, HPF_FM_SELF, 0.f, lr, rr2, ol, orr);
        d = sg = 0;
        for(size_t i = 4800; i < ol.size(); i++)
        {
            float e = ol[i] - orr[i] / 0.8f;
            d += e * e;
            sg += ol[i] * ol[i];
        }
        float unevenDb = 10.f * log10f((float)(d / sg) + 1e-20f);
        run(0.f, 0, 0.f, l, r, o0l, o0r);
        run(0.7f, HPF_FM_SELF, 0.f, l, r, ol, orr);
        d = sg = 0;
        for(size_t i = 4800; i < ol.size(); i++)
        {
            d += (ol[i] - o0l[i]) * (ol[i] - o0l[i]);
            sg += o0l[i] * o0l[i];
        }
        float effDb = 10.f * log10f((float)(d / sg) + 1e-20f);
        bool  ok    = monoDb < -60.f && unevenDb > -30.f && effDb > -15.f;
        printf("mono in: L-R %.1f dB (stays centred) | 2 dB uneven in: L vs R shape %.1f dB (pushed apart) | "
               "FM 70%% vs off: %.1f dB %s\n", monoDb, unevenDb, effDb, ok ? "ok" : "FAIL");
        fails += !ok;
    }

    // 8. Audio into SPREAD: a mono input comes out of the HPF as stereo (L and R pushed apart), stays
    //    finite and bounded for every source; with SIDE a mono input isn't moved.
    printf("\nHPF audio into SPREAD\n");
    {
        std::vector<float> m(l.size());
        for(size_t i = 0; i < l.size(); i++)
            m[i] = 0.5f * (l[i] + r[i]);
        float lrDb[2] = {0.f, 0.f}, pk = 0.f;
        bool  bad = false;
        for(int src = 0; src < HPF_SPR_NUM; src++)
            for(float amt : {0.4f, 1.f})
            {
                ChainParams p;
                p.hpfCut = 0.4f; p.hpfRes = 0.75f; p.hpfSprFm = amt; p.hpfSprSrc = src;
                p.squash.ceilingDb = 0.f; p.squash.limitDb = 0.f; p.squash.clip = CLIP_HARD; p.squash.outDb = -24.f;
                Run(p, m, m, ol, orr);
                double d = 0, sg = 0;
                for(size_t i = 4800; i < ol.size(); i++)
                {
                    if(!std::isfinite(ol[i]) || !std::isfinite(orr[i]))
                        bad = true;
                    pk = fmaxf(pk, fmaxf(fabsf(ol[i]), fabsf(orr[i])) * 15.85f);
                    d += (ol[i] - orr[i]) * (ol[i] - orr[i]);
                    sg += ol[i] * ol[i];
                }
                if(amt == 1.f)
                    lrDb[src] = 10.f * log10f((float)(d / sg) + 1e-20f);
                Run(p, l, r, ol, orr); // the real stereo loop too
                for(size_t i = 4800; i < ol.size(); i++)
                    if(!std::isfinite(ol[i]) || !std::isfinite(orr[i]))
                        bad = true;
            }
        bool ok = !bad && pk <= 4.f && lrDb[HPF_SPR_MONO] > -12.f && lrDb[HPF_SPR_SIDE] < -60.f;
        printf("mono in, MONO source: L-R %.1f dB (pushed apart) | SIDE source: L-R %.1f dB (untouched) | "
               "peak %.2f %s %s\n", lrDb[0], lrDb[1], pk, bad ? "NaN" : "finite", ok ? "ok" : "FAIL");
        fails += !ok;
    }

    // 9. MOTION SHIFT: a sine in each band comes out moved by that band's offset, the mirror image
    //    (moved the wrong way) at least 40 dB down, for both CHAOS ends; level kept within 2 dB.
    printf("\nMOTION SHIFT: sine in, shifted out (wanted vs mirror image)\n");
    {
        static float mem[2 * Motion::kLen];
        auto goertzel = [](const std::vector<float>& x, size_t from, float hz) {
            double w = 2.0 * M_PI * hz / 48000.0, c = 2.0 * cos(w), s1 = 0, s2 = 0;
            for(size_t i = from; i < x.size(); i++)
            {
                // Hann window to keep the leakage of the other bands' tones out
                double h  = 0.5 - 0.5 * cos(2.0 * M_PI * (double)(i - from) / (double)(x.size() - from));
                double s0 = x[i] * h + c * s1 - s2;
                s2        = s1;
                s1        = s0;
            }
            return (float)sqrt(s1 * s1 + s2 * s2 - c * s1 * s2);
        };
        struct Case { float in; float chaos; float shift; };
        const Case cases[] = {{100.f, 0.f, 90.f}, {1000.f, 0.f, -300.f}, {6000.f, 0.f, -1500.f},
                              {100.f, 1.f, -190.f}, {1000.f, 1.f, 900.f}, {6000.f, 1.f, 2500.f}};
        for(const Case& k : cases)
        {
            Motion m;
            m.Init(mem);
            MotionParams mp;
            mp.type = MOTION_SHIFT; mp.amount = 1.f; mp.chaos = k.chaos; mp.rate = 0.f; mp.spread = 0.f;
            m.Configure(mp);
            const int          n = 48000 * 2;
            std::vector<float> a(n), b(n);
            for(int i = 0; i < n; i++)
                a[i] = b[i] = 0.5f * sinf(2.f * kPi * k.in * i / 48000.f);
            std::vector<float> in = a;
            for(int i = 0; i < n; i += 48)
                m.ProcessBlock(&a[i], &b[i], 48);
            float want  = goertzel(a, 48000, fabsf(k.in + k.shift));
            float image = goertzel(a, 48000, fabsf(k.in - k.shift));
            float ref   = goertzel(in, 48000, k.in);
            float imgDb = 20.f * log10f(image / want + 1e-12f), lvlDb = 20.f * log10f(want / ref + 1e-12f);
            bool  ok    = imgDb < -40.f && fabsf(lvlDb) < 2.f;
            printf("%5.0f Hz, CHAOS %3.0f%%: -> %5.0f Hz at %+5.1f dB, image %6.1f dB %s\n", k.in, k.chaos * 100.f,
                   fabsf(k.in + k.shift), lvlDb, imgDb, ok ? "ok" : "FAIL");
            fails += !ok;
        }
    }

    // 10. HPF clicks: low sines in, the HPF knob stepped off -> 2% -> off (and to 250 Hz, as KILL LOWS does)
    //     with RES and DRIVE up. The >4 kHz content around each step must stay within 3 dB of the steady
    //     state (resonance used to snap on and off at 1% of the knob: 30-50 dB bursts).
    printf("\nHPF on/off clicks (>4 kHz burst at the step vs steady)\n");
    {
        static Chain ck;
        for(float res : {0.f, 0.5f, 0.9f})
            for(float drv : {0.f, 0.6f})
                for(float to : {0.02f, 0.38f})
                {
                    ChainParams a, b;
                    a.mix = b.mix = 1.f;
                    a.hpfRes = b.hpfRes = res;
                    a.hpfDrive = b.hpfDrive = drv;
                    a.hpfCut = 0.f;
                    b.hpfCut = to;
                    ck       = Chain();
                    ck.Init();
                    ChainMeters        m;
                    const int          N = 96000, on = 48000, off = 72000;
                    std::vector<float> in(N), cl(N), cr(N);
                    for(int i = 0; i < N; i++)
                        in[i] = 0.35f * sinf(2.f * kPi * 55.f * i / 48000.f) +
                                0.25f * sinf(2.f * kPi * 110.f * i / 48000.f + 1.f) +
                                0.15f * sinf(2.f * kPi * 330.f * i / 48000.f);
                    for(int i = 0; i < N; i += 48)
                        ck.Process(i >= on && i < off ? b : a, &in[i], &in[i], &cl[i], &cr[i], 48, m);
                    float       s1 = 0.f, s2 = 0.f, steady = 0.f, burst = 0.f;
                    const float g = tanf(kPi * 4000.f / 48000.f), k = 1.4142136f;
                    const float a1 = 1.f / (1.f + g * (g + k)), a2 = g * a1, a3 = g * a2;
                    for(int i = 0; i < N; i++)
                    {
                        float v3 = cl[i] - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3;
                        s1       = 2.f * v1 - s1;
                        s2       = 2.f * v2 - s2;
                        float e  = fabsf(cl[i] - k * v1 - v2);
                        // steady: both settled states (a self-oscillating HPF has its own harmonics up there)
                        if((i > 24000 && i < on - 2400) || (i > on + 9600 && i < off - 480))
                            steady = fmaxf(steady, e);
                        if((i >= on - 480 && i < on + 4800) || (i >= off - 480 && i < off + 4800))
                            burst = fmaxf(burst, e);
                    }
                    float d  = 20.f * log10f((burst + 1e-9f) / (steady + 1e-9f));
                    bool  ok = d < 3.f;
                    printf("off -> %s, RES %2.0f%% DRIVE %2.0f%%: %+5.1f dB %s\n", to < 0.1f ? "2%    " : "250 Hz",
                           res * 100.f, drv * 100.f, d, ok ? "ok" : "FAIL");
                    fails += !ok;
                }
    }

    // 11. MOTION HAVOC: FEEDBACK past unity keeps ringing after the input stops (and stays bounded), lower
    //     feedback dies away, CRUSH darkens the swept copy, and a sweep of every extreme stays finite.
    printf("\nMOTION HAVOC\n");
    {
        auto havoc = [](float amt, float fb, float rate, float chaos, float crush) {
            ChainParams p;
            p.motion.type      = MOTION_HAVOC;
            p.motion.amount    = amt;
            p.motion.feedback  = fb;
            p.motion.rate      = rate;
            p.motion.chaos     = chaos;
            p.motion.crush     = crush;
            p.squash.ceilingDb = 0.f; p.squash.limitDb = 0.f;
            p.squash.clip      = CLIP_HARD;
            p.squash.outDb     = -24.f;
            return p;
        };
        auto check = [](const std::vector<float>& a, const std::vector<float>& b, float& peak) {
            peak = 0.f;
            for(size_t i = 0; i < a.size(); i++)
            {
                if(!std::isfinite(a[i]) || !std::isfinite(b[i]))
                    return false;
                if(i >= 4800) // after OUT has glided down to -24 dB
                    peak = fmaxf(peak, fmaxf(fabsf(a[i]), fabsf(b[i])) * 15.85f);
            }
            return true;
        };
        // a noise burst, then silence
        const int          N = 4 * 48000;
        std::vector<float> bl(N, 0.f), br(N, 0.f);
        uint32_t           seed = 99;
        for(int i = 0; i < 24000; i++)
        {
            seed = seed * 1664525u + 1013904223u;
            bl[i] = br[i] = 0.3f * ((int32_t)seed * (1.f / 2147483648.f));
        }
        for(float fb : {1.f, -1.f, 0.5f})
            for(float crush : {0.f, 0.7f})
            {
                ChainParams p = havoc(0.4f, fb, 0.3f, 0.f, crush);
                Run(p, bl, br, ol, orr);
                float pk;
                bool  fin  = check(ol, orr, pk);
                float tail = gainToDb(Rms(ol, N - 48000) * 15.85f);
                bool  ok   = fin && pk < 4.f && (fabsf(fb) > 0.9f ? tail > -30.f : tail < -60.f);
                printf("FEEDBACK %+4.0f%% CRUSH %2.0f%%: last second %6.1f dB (%s), peak %4.2f %s\n", fb * 100.f,
                       crush * 100.f, tail, fabsf(fb) > 0.9f ? "rings on" : "dies away", pk, ok ? "ok" : "FAIL");
                fails += !ok;
            }
        // CRUSH: the swept copy loses its top end (its 8 kHz band, vs CRUSH off). Fully wet the output is
        // 0.7 x (dry + swept), so the swept copy is the output less 0.7 x dry.
        {
            float eff[2];
            for(int k = 0; k < 2; k++)
            {
                ChainParams q = havoc(0.f, 0.f, 0.3f, 0.f, 0.f), p = havoc(0.35f, 0.f, 0.3f, 0.f, k ? 0.6f : 0.f);
                std::vector<float> rl, rr;
                Run(q, l, r, rl, rr);
                Run(p, l, r, ol, orr);
                for(size_t i = 0; i < ol.size(); i++)
                    ol[i] -= 0.7f * rl[i];
                eff[k] = BandDb(ol, 8000.f);
            }
            bool ok = eff[0] - eff[1] > 15.f;
            printf("CRUSH 60%% (%.1f kHz clock): 8 kHz band of the swept copy %+.1f dB vs off %s\n",
                   HavocClock(0.6f) * 48.f, eff[1] - eff[0], ok ? "ok" : "FAIL");
            fails += !ok;
        }
        // every extreme together
        {
            bool  bad = false;
            float pk  = 0.f;
            for(float amt : {0.2f, 0.6f, 1.f})
                for(float fb : {-1.f, 1.f})
                    for(float rate : {0.f, 1.f})
                        for(float chaos : {0.f, 1.f})
                            for(float crush : {0.f, 1.f})
                            {
                                Run(havoc(amt, fb, rate, chaos, crush), l, r, ol, orr);
                                float p1;
                                bad |= !check(ol, orr, p1);
                                pk = fmaxf(pk, p1);
                            }
            bool ok = !bad && pk < 4.f;
            printf("sweep width x feedback x rate x chaos x crush: %s, peak %.2f %s\n", bad ? "NaN" : "finite", pk,
                   ok ? "ok" : "FAIL");
            fails += !ok;
        }
    }

    // 12. MOTION SHIFT never sticks: turned back down it leaves nothing behind, and a band that isn't shifting
    //     isn't phase-turned (no static L/R twist from SPREAD). (a) Up to full with slow glide and feedback,
    //     back to 2% (inside the dead zone): must null against SHIFT never touched. (b) Up, down to 0, up to
    //     30%: must null against going straight to 30% at the same moment (no stale glide or oscillator
    //     phase). (c) A mono sine in the low band with CHAOS where that band's offset is 0 Hz: L and R stay
    //     the same signal (side well below mid).
    {
        printf("\nMOTION SHIFT state:\n");
        static Chain       A, B;
        std::vector<float> sl, sr;
        MakeLoop(sl, sr, 8.f);
        auto shift = [](float fb) {
            ChainParams p;
            p.motion.type     = MOTION_SHIFT;
            p.motion.feedback = fb;
            p.motion.rate     = 1.f; // 2.4 s glide
            p.motion.spread   = 0.5f;
            p.motion.chaos    = 0.5f;
            return p;
        };
        // knob curves: t in seconds -> knob for A and for B
        auto nullDb = [&](float fb, float (*ka)(float), float (*kb)(float), float from) {
            A = Chain();
            A.Init();
            B = Chain();
            B.Init();
            ChainParams pa = shift(fb), pb = shift(fb);
            ChainMeters m;
            float       al[48], ar[48], bl[48], br[48];
            double      e = 0, s = 0;
            for(size_t i = 0; i + 48 <= sl.size(); i += 48)
            {
                float t           = i / 48000.f;
                pa.motion.amount  = ka(t);
                pb.motion.amount  = kb(t);
                A.Process(pa, &sl[i], &sr[i], al, ar, 48, m);
                B.Process(pb, &sl[i], &sr[i], bl, br, 48, m);
                if(t >= from)
                    for(int k = 0; k < 48; k++)
                    {
                        e += (al[k] - bl[k]) * (al[k] - bl[k]) + (ar[k] - br[k]) * (ar[k] - br[k]);
                        s += bl[k] * bl[k] + br[k] * br[k];
                    }
            }
            return 10.f * log10f((float)(e / s) + 1e-20f);
        };
        for(float fb : {0.f, 0.7f, -0.7f})
        {
            float db = nullDb(fb, [](float t) { return t < 1.f ? 0.f : t < 3.f ? 1.f : 0.02f; },
                              [](float) { return 0.f; }, 4.f);
            bool ok = db < -90.f;
            printf("FEEDBACK %+3.0f%%: full then down to 2%%, vs never touched %7.1f dB %s\n", fb * 100.f, db,
                   ok ? "ok" : "FAIL");
            fails += !ok;
            db = nullDb(fb, [](float t) { return t < 1.f ? 0.f : t < 3.f ? 1.f : t < 3.5f ? 0.f : 0.3f; },
                        [](float t) { return t < 3.5f ? 0.f : 0.3f; }, 3.5f);
            ok = db < -90.f;
            printf("FEEDBACK %+3.0f%%: full, off, then 30%%, vs straight to 30%% %7.1f dB %s\n", fb * 100.f, db,
                   ok ? "ok" : "FAIL");
            fails += !ok;
        }
        {
            std::vector<float> ml(4 * 48000), mr;
            for(size_t i = 0; i < ml.size(); i++)
                ml[i] = 0.3f * sinf(2.f * kPi * 80.f * i / 48000.f);
            mr = ml;
            ChainParams p   = shift(0.f);
            p.motion.rate   = 0.f;
            p.motion.chaos  = 90.f / 280.f; // low band offset 0 Hz
            p.motion.amount = 0.6f;
            Run(p, ml, mr, ol, orr);
            // at 80 Hz only (one DFT bin over 3 s): the mid band also catches some of the sine, but it is
            // shifting (to 130 Hz here), so SPREAD is meant to widen that part
            double mc = 0, ms = 0, sc = 0, ss = 0;
            for(size_t i = 48000; i < ol.size(); i++)
            {
                float w = 2.f * kPi * 80.f * i / 48000.f, m = 0.5f * (ol[i] + orr[i]), d = 0.5f * (ol[i] - orr[i]);
                mc += m * cosf(w);
                ms += m * sinf(w);
                sc += d * cosf(w);
                ss += d * sinf(w);
            }
            float db = 10.f * log10f((float)((sc * sc + ss * ss) / (mc * mc + ms * ms)) + 1e-20f);
            bool  ok = db < -40.f;
            printf("mono 80 Hz, low band at 0 Hz, SPREAD 90: side vs mid at 80 Hz %6.1f dB %s\n", db, ok ? "ok" : "FAIL");
            fails += !ok;
        }
    }

    // 13. SMASH release: no dip afterwards. SMASH drives SQUASH's compressor to full, so its detector sits far
    //     above the normal level when the button lets go; it used to release from there (up to -10 dB for a
    //     quarter second). After the first 50 ms (the gain glides back) no 50 ms window may dip more than 1 dB
    //     below a chain that never smashed (the next one can still carry a little of the SMASH tail: < +1.5).
    {
        printf("\nSMASH release:\n");
        static Chain       A, B;
        std::vector<float> sl, sr;
        MakeLoop(sl, sr, 6.f);
        struct Cfg
        {
            float a, b, sq;
            int   comp;
        } cfgs[] = {{0.2f, 0.f, 0.3f, COMP_GLUE}, {0.3f, 0.2f, 0.5f, COMP_GLUE}, {0.2f, 0.f, 0.3f, COMP_SLAM},
                    {0.f, 0.f, 0.1f, COMP_GLUE}};
        for(auto& c : cfgs)
        {
            A = Chain();
            A.Init();
            B = Chain();
            B.Init();
            ChainParams p;
            p.drive[0].type   = DRIVE_TANH;
            p.drive[1].type   = DRIVE_FOLD;
            p.drive[0].amount = c.a;
            p.drive[1].amount = c.b;
            p.squash.amount   = c.sq;
            p.squash.comp     = c.comp;
            ChainMeters m;
            float       al[48], ar[48], bl[48], br[48];
            double      e = 0, s = 0;
            int         w = 0, win = 0;
            float       lo = 0.f, hi = 0.f;
            for(size_t i = 0; i + 48 <= sl.size(); i += 48)
            {
                float       t = i / 48000.f;
                ChainParams q = p;
                if(t >= 2.f && t < 3.f) // what the firmware does while SMASH is held
                {
                    q.smash              = true;
                    q.drive[0].boostDb   = 18.f;
                    q.drive[0].amount    = fmaxf(q.drive[0].amount, 0.35f);
                    q.drive[1].amount    = 1.f;
                    q.squash.amount      = 1.f;
                }
                A.Process(q, &sl[i], &sr[i], al, ar, 48, m);
                B.Process(p, &sl[i], &sr[i], bl, br, 48, m);
                if(t >= 3.f && t < 4.f)
                {
                    for(int k = 0; k < 48; k++)
                    {
                        e += al[k] * al[k] + ar[k] * ar[k];
                        s += bl[k] * bl[k] + br[k] * br[k];
                    }
                    if(++w == 50)
                    {
                        float db = 10.f * log10f((float)(e / s));
                        if(win++ > 0)
                        {
                            lo = fminf(lo, db);
                            hi = fmaxf(hi, db);
                        }
                        e = s = 0;
                        w     = 0;
                    }
                }
            }
            bool ok = lo > -1.f && hi < 1.5f;
            printf("DRV A %2.0f B %2.0f SQ %2.0f %s: 50 ms windows after release %+5.1f .. %+4.1f dB %s\n", c.a * 100.f,
                   c.b * 100.f, c.sq * 100.f, kCompTypeNames[c.comp], lo, hi, ok ? "ok" : "FAIL");
            fails += !ok;
        }
    }

    // 14. SMASH from a gate in time with the music. The gate rises 20 ms into each hit (the compressor is already
    //     at the peak) and falls in the gap after it. The detector used to go back to that peak level and
    //     release slowly from there, so every gap ducked 5-7 dB. While the gate is low, no 20 ms window may sit
    //     more than 3 dB below a chain that never smashed, and less than 8% of that time may be over 1 dB down.
    {
        printf("\nSMASH from a rhythmic gate:\n");
        static Chain       A, B;
        std::vector<float> sl, sr;
        MakeLoop(sl, sr, 8.f);
        struct Cfg
        {
            float a, b, sq, per, len;
            int   comp;
        } cfgs[] = {{0.2f, 0.f, 0.5f, 0.5f, 0.125f, COMP_SLAM},
                    {0.2f, 0.f, 0.8f, 0.25f, 0.125f, COMP_SLAM},
                    {0.4f, 0.3f, 1.f, 0.5f, 0.06f, COMP_SLAM},
                    {0.2f, 0.f, 0.8f, 0.25f, 0.125f, COMP_GLUE}};
        for(auto& c : cfgs)
        {
            A = Chain();
            A.Init();
            B = Chain();
            B.Init();
            ChainParams p;
            p.drive[0].type   = DRIVE_TANH;
            p.drive[1].type   = DRIVE_FOLD;
            p.drive[0].amount = c.a;
            p.drive[1].amount = c.b;
            p.squash.amount   = c.sq;
            p.squash.comp     = c.comp;
            ChainMeters m;
            float       al[48], ar[48], bl[48], br[48];
            double      e = 0, s = 0;
            int         w = 0, wins = 0, down = 0;
            float       lo = 0.f;
            bool        gated = false;
            for(size_t i = 0; i + 48 <= sl.size(); i += 48)
            {
                float       t = i / 48000.f;
                bool        g = t > 1.f && t < 7.f && fmodf(t - 1.02f + 100.f * c.per, c.per) < c.len;
                ChainParams q = p;
                if(g) // what the firmware does while SMASH is held
                {
                    q.smash            = true;
                    q.drive[0].boostDb = 18.f;
                    q.drive[0].amount  = fmaxf(q.drive[0].amount, 0.35f);
                    q.drive[1].amount  = 1.f;
                    q.squash.amount    = 1.f;
                    gated              = true;
                    e = s = 0;
                    w     = 0;
                }
                A.Process(q, &sl[i], &sr[i], al, ar, 48, m);
                B.Process(p, &sl[i], &sr[i], bl, br, 48, m);
                if(!g && gated && t < 7.5f)
                {
                    for(int k = 0; k < 48; k++)
                    {
                        e += al[k] * al[k] + ar[k] * ar[k];
                        s += bl[k] * bl[k] + br[k] * br[k];
                    }
                    if(++w == 20)
                    {
                        wins++;
                        if(s / 1920. > 1e-6) // the reference is above -60 dBFS
                        {
                            float db = 10.f * log10f((float)(e / s) + 1e-12f);
                            lo       = fminf(lo, db);
                            down += db < -1.f;
                        }
                        e = s = 0;
                        w     = 0;
                    }
                }
            }
            float pct = 100.f * down / (float)wins;
            bool  ok  = lo > -3.f && pct < 8.f;
            printf("DRV A %2.0f B %2.0f SQ %3.0f %s, gate every %3.0f ms for %3.0f: worst %+5.1f dB, %4.1f%% of the gaps over 1 dB down %s\n",
                   c.a * 100.f, c.b * 100.f, c.sq * 100.f, kCompTypeNames[c.comp], c.per * 1000.f, c.len * 1000.f, lo,
                   pct, ok ? "ok" : "FAIL");
            fails += !ok;
        }
    }

    // 15. SMASH release with an offset on the drives. A crusher on Drive B after a stage with its OUTPUT up
    //     passes many times full scale, lopsided, while SMASH is held. When it lets go the DC blocker must not
    //     sit on that offset: SQUASH's gain turned it into an output stuck at the ceiling for 50-80 ms, which
    //     through the output's coupling is silence and then the sound snapping back. Measured the way the jack
    //     carries it (30 Hz high-pass), in 4 ms windows, against the same chain never smashed.
    {
        printf("\nSMASH release with an offset on the drives:\n");
        static Chain       A, B;
        std::vector<float> sl, sr;
        MakeLoop(sl, sr, 4.f);
        for(auto& v : sl)
            v *= 0.3f;
        for(auto& v : sr)
            v *= 0.3f;
        const int   types[] = {DRIVE_ULAW, DRIVE_JITTER, DRIVE_VINTAGE};
        const float trims[] = {24.f, 12.f};
        for(int ty : types)
            for(float trim : trims)
            {
                int worst = 0;
                for(float t1 = 2.6f; t1 < 3.3f; t1 += 0.07f)
                {
                    A = Chain();
                    A.Init();
                    B = Chain();
                    B.Init();
                    ChainParams p;
                    p.drive[0].type   = DRIVE_TANH;
                    p.drive[1].type   = ty;
                    p.drive[0].trimDb = trim;
                    p.drive[1].trimDb = 24.f;
                    p.squash.amount   = 0.73f;
                    p.squash.comp     = COMP_GLUE;
                    ChainMeters m;
                    float       al[48], ar[48], bl[48], br[48];
                    float       za = 0.f, zb = 0.f;
                    const float k = 1.f - expf(-2.f * kPi * 30.f / 48000.f);
                    double      e = 0, s = 0;
                    int         w = 0, run = 0;
                    for(size_t i = 0; i + 48 <= sl.size() && i / 48000.f < t1 + 0.2f; i += 48)
                    {
                        float       t = i / 48000.f;
                        ChainParams q = p;
                        if(t >= 2.1f && t < t1)
                        {
                            q.smash            = true;
                            q.drive[0].boostDb = 18.f;
                            q.drive[0].amount  = fmaxf(q.drive[0].amount, 0.35f);
                            q.drive[1].amount  = 1.f;
                            q.squash.amount    = 1.f;
                        }
                        A.Process(q, &sl[i], &sr[i], al, ar, 48, m);
                        B.Process(p, &sl[i], &sr[i], bl, br, 48, m);
                        for(int j = 0; j < 48; j++)
                        {
                            za += k * (al[j] - za);
                            zb += k * (bl[j] - zb);
                            float a = al[j] - za, b = bl[j] - zb;
                            e += a * a;
                            s += b * b;
                        }
                        if(++w == 4)
                        {
                            float da = 10.f * log10f((float)e / 192.f + 1e-12f);
                            float db = 10.f * log10f((float)s / 192.f + 1e-12f);
                            if(t >= t1 && da < -30.f && da < db - 12.f)
                            {
                                run += 4;
                                worst = run > worst ? run : worst;
                            }
                            else
                                run = 0;
                            e = s = 0;
                            w     = 0;
                        }
                    }
                }
                bool ok = worst <= 12;
                printf("Drive A TANH OUTPUT +%2.0f dB, Drive B %-5s OUTPUT +24 dB: longest silence after release %3d ms %s\n",
                       trim, kDriveTypeNames[ty], worst, ok ? "ok" : "FAIL");
                fails += !ok;
            }
    }

    // 23. The output never passes the safe level (kSafeOutDb), whatever is thrown at SQUASH. Hotter than that,
    //     SMASH with SHIFT up could tip one channel of the analog stage after the converter into a flipped,
    //     distorted state that held until it saw silence (the stereo image "caught"; on hardware: -1 dB hangs,
    //     -2 dB rarely, -3 dB never). Worst case here: SMASH held, SHIFT up, CEILING and OUT asked for more
    //     than is allowed. The last line shows the old behaviour, to prove the check can fail.
    {
        printf("\nSafe output level (%.0f dBFS):\n", kSafeOutDb);
        static Chain       A;
        std::vector<float> sl, sr;
        MakeLoop(sl, sr, 4.f);
        const float safe = dbToGain(kSafeOutDb);
        for(int mode = 0; mode < 3; mode++) // 0 = defaults, 1 = CEILING 0 and OUT +6 asked for, 2 = the old limits
            for(int clip = 0; clip < CLIP_NUM_TYPES; clip++)
            {
                if(mode == 2 && clip != CLIP_TANH)
                    continue;
                A = Chain();
                A.Init();
                ChainParams p;
                p.drive[0].type     = DRIVE_TANH;
                p.drive[1].type     = DRIVE_ULAW;
                p.drive[0].trimDb   = 24.f;
                p.drive[1].trimDb   = 18.f;
                p.drive[0].bias     = 0.83f;
                p.squash.amount     = 0.73f;
                p.squash.clip       = clip;
                p.motion.type       = MOTION_SHIFT;
                p.motion.feedback   = 0.56f;
                p.motion.spread     = 0.5f;
                p.motion.chaos      = 0.71f;
                if(mode == 1)
                {
                    p.squash.ceilingDb = 0.f;
                    p.squash.outDb     = 6.f;
                }
                if(mode == 2)
                {
                    p.squash.ceilingDb = -1.f;
                    p.squash.limitDb   = 0.f;
                }
                ChainMeters m;
                float       al[48], ar[48], pk = 0.f;
                for(size_t i = 0; i + 48 <= sl.size(); i += 48)
                {
                    float       t = i / 48000.f;
                    ChainParams q = p;
                    q.motion.amount = (t > 0.5f && t < 3.f) ? 0.5f : 0.f;
                    if(t > 1.f && t < 3.f) // SMASH held
                    {
                        q.smash           = true;
                        q.drive[0].boostDb = 18.f;
                        q.drive[0].amount  = fmaxf(q.drive[0].amount, 0.35f);
                        q.drive[1].amount  = 1.f;
                        q.squash.amount    = 1.f;
                    }
                    A.Process(q, &sl[i], &sr[i], al, ar, 48, m);
                    for(int j = 0; j < 48; j++)
                        pk = fmaxf(pk, fmaxf(fabsf(al[j]), fabsf(ar[j])));
                }
                bool ok = mode == 2 ? pk > safe : pk <= safe;
                printf("%-28s clip %-4s: peak %5.2f dBFS %s\n",
                       mode == 0 ? "defaults, SMASH + SHIFT" : mode == 1 ? "CEILING 0, OUT +6 asked for" : "old limits (must exceed)",
                       kClipTypeNames[clip], gainToDb(pk), ok ? "ok" : "FAIL");
                fails += !ok;
            }
    }

    // 24. The firmware runs the audio in 4-sample blocks (the CPU's power draw pulses at the block rate and
    //     leaked into the outputs as a 1 kHz whine at 48), with new settings once per 48 samples and the six
    //     reconfigurations spread one per block. That must sound like the 48-sample chain. Steady settings:
    //     bit-exact after start-up, every type but SHIFT (which works out its SPREAD angle and homing once per
    //     block, so at 4 those just update more often, about 65 dB down). Knobs moving, SMASH on a rhythm,
    //     SHIFT on: the level of every 50 ms stays within 0.5 dB.
    {
        printf("\nSmall audio blocks (4 vs 48 samples):\n");
        // one chain at a time: MOTION and RESO share one global delay memory, as on the module
        static Chain       A;
        std::vector<float> sl, sr;
        MakeLoop(sl, sr, 3.f);
        auto render = [&](const std::function<ChainParams(float)>& params, int blk, std::vector<float>& ol,
                          std::vector<float>& orr)
        {
            A = Chain();
            A.Init();
            ol.assign(sl.size(), 0.f);
            orr.assign(sl.size(), 0.f);
            ChainMeters m;
            ChainParams q;
            for(size_t i = 0; i + blk <= sl.size(); i += blk)
            {
                bool tick = i % 48 == 0; // new settings once per 48 samples, as the firmware's ControlTick
                if(tick)
                    q = params(i / 48000.f);
                A.Process(q, &sl[i], &sr[i], &ol[i], &orr[i], blk, m, tick, blk < 48);
            }
        };
        auto base = [](ChainParams& q)
        {
            q.drive[0].type   = DRIVE_TANH;
            q.drive[0].amount = 0.7f;
            q.drive[1].amount = 0.5f;
            q.drive[1].trimDb = 18.f;
            q.squash.amount   = 0.73f;
            q.reso.amount     = 0.3f;
            q.hpfCut          = 0.2f;
            q.lpfCut          = 0.7f;
        };
        // steady: each crusher and each MOTION type but SHIFT, against its own 48-sample render
        const int drv[3] = {DRIVE_ULAW, DRIVE_VINTAGE, DRIVE_JITTER};
        float     worst  = 0.f;
        for(int d = 0; d < 3; d++)
            for(int mt = 0; mt < MOTION_NUM_TYPES; mt++)
            {
                if(mt == MOTION_SHIFT)
                    continue;
                auto params = [&](float)
                {
                    ChainParams q;
                    base(q);
                    q.drive[1].type = drv[d];
                    q.motion.type   = mt;
                    q.motion.amount = 0.5f;
                    q.reso.type     = mt % RESO_NUM_TYPES;
                    return q;
                };
                std::vector<float> al, ar, bl, br;
                render(params, 48, al, ar);
                render(params, 4, bl, br);
                for(size_t i = 48000; i < sl.size(); i++)
                    worst = fmaxf(worst, fmaxf(fabsf(al[i] - bl[i]), fabsf(ar[i] - br[i])));
            }
        bool ok = worst == 0.f;
        printf("steady, every crusher/MOTION/RESO type but SHIFT: largest difference %.1f dBFS %s\n",
               gainToDb(worst + 1e-12f), ok ? "ok" : "FAIL");
        fails += !ok;
        // moving
        auto moving = [&](float t)
        {
            ChainParams q;
            base(q);
            q.drive[1].type   = DRIVE_ULAW;
            q.motion.type     = MOTION_SHIFT;
            q.drive[0].amount = 0.5f + 0.4f * sinf(t * 3.f); // knobs turning
            q.lpfCut          = 0.6f + 0.3f * sinf(t * 2.f);
            q.motion.amount   = 0.3f + 0.3f * sinf(t * 1.3f);
            q.smash           = fmodf(t, 0.5f) < 0.2f; // SMASH on a rhythm
            if(q.smash)
            {
                q.drive[0].boostDb = 18.f;
                q.drive[1].amount  = 1.f;
                q.squash.amount    = 1.f;
            }
            return q;
        };
        std::vector<float> al, ar, bl, br;
        render(moving, 48, al, ar);
        render(moving, 4, bl, br);
        float wd = 0.f;
        for(size_t w = 48000; w + 2400 <= sl.size(); w += 2400)
        {
            double ea = 0, eb = 0;
            for(size_t i = w; i < w + 2400; i++)
            {
                ea += (double)al[i] * al[i] + (double)ar[i] * ar[i];
                eb += (double)bl[i] * bl[i] + (double)br[i] * br[i];
            }
            wd = fmaxf(wd, fabsf(10.f * log10f((float)((ea + 1e-12) / (eb + 1e-12)))));
        }
        ok = wd < 0.5f;
        printf("knobs moving, SMASH rhythm, SHIFT on: largest 50 ms level difference %.2f dB %s\n", wd, ok ? "ok" : "FAIL");
        fails += !ok;
    }

    printf("\n%s (%d failures)\n", fails ? "FAILED" : "all tests pass", fails);
    return fails ? 1 : 0;
}

int main(int argc, char** argv)
{
    if(argc >= 2 && !strcmp(argv[1], "test"))
        return Test();
    if(argc >= 3 && !strcmp(argv[1], "make-loop"))
    {
        std::vector<float> l, r;
        MakeLoop(l, r);
        WriteWav(argv[2], l, r, 48000);
        return 0;
    }
    if(argc < 3)
    {
        fprintf(stderr, "usage: render test | make-loop out.wav | in.wav out.wav key=value...\n");
        return 2;
    }
    std::vector<float> l, r, ol, orr;
    int                sr = 48000;
    if(!ReadWav(argv[1], l, r, sr))
    {
        fprintf(stderr, "can't read %s\n", argv[1]);
        return 1;
    }
    if(sr != 48000)
        fprintf(stderr, "warning: %s is %d Hz; Kali runs at 48 kHz, so filter and time settings will be off\n",
                argv[1], sr);
    ChainParams p;
    for(int i = 3; i < argc; i++)
        SetParam(p, argv[i]);
    int clips = 0;
    Run(p, l, r, ol, orr, &clips);
    WriteWav(argv[2], ol, orr, sr);
    printf("%s: in %.1f dB RMS, out %.1f dB RMS, %d clipped blocks\n", argv[2], gainToDb(Rms(l)),
           gainToDb(Rms(ol)), clips);
    return 0;
}
