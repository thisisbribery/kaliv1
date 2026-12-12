// KALI SMASH DSP: the whole phase-1 chain.
//
//   IN -> HPF -> (MOTION, RESO if PRE) -> [4x up] -> DRIVE A -> DRIVE B -> [4x down] -> LPF
//      -> (MOTION, RESO if POST) -> MIX -> SQUASH -> OUT
//                 \__ dry branch (delayed by the oversampler latency, gets its own LPF when FILTERS = ALL)
#pragma once
#include "drive.h"
#include "motion.h"
#include "reso.h"
#include "oversampler.h"
#include "squash.h"
#include "svf.h"

// Big delay memory. The firmware defines KS_BIG_BUFFER as DSY_SDRAM_BSS to put it in SDRAM.
#ifndef KS_BIG_BUFFER
#define KS_BIG_BUFFER
#endif

namespace ks
{
enum HpfFmSource
{
    HPF_FM_SELF,  // L audio moves the L cutoff, R the R: an uneven stereo input pushes them apart
    HPF_FM_CROSS, // L moves R and R moves L: wilder
    HPF_FM_MONO,  // the sum moves both: stays centred
    HPF_FM_NUM
};
static const char* const kHpfFmNames[HPF_FM_NUM] = {"SELF", "CROSS", "MONO"};

enum HpfSpreadSource
{
    HPF_SPR_MONO, // the sum: throws the stereo field around even on a mono mix
    HPF_SPR_SIDE, // the stereo difference: only the wide parts move it
    HPF_SPR_NUM
};
static const char* const kHpfSprNames[HPF_SPR_NUM] = {"MONO", "SIDE"};

KS_BIG_BUFFER static float g_ksMotionMem[2 * Motion::kLen];
KS_BIG_BUFFER static float g_ksResoMem[Reso::kMemLen];

struct ChainParams
{
    // filters (cutoffs are 0..1 knob positions)
    float hpfCut    = 0.f; // 20 Hz (off) .. 16 kHz, silent at the very end
    float hpfRes    = 0.f;
    float hpfDrive  = 0.f; // 0..1: 0 to +24 dB into the MS-20 HPF
    float hpfFm     = 0.f; // 0..1: the input audio into the HPF cutoff, up to +-6 octaves at full scale
    int   hpfFmSrc  = 0;   // HPF_FM_SELF / CROSS / MONO
    float hpfSpread = 0.f; // -1..1: L cutoff down and R up (or the reverse), up to 2 octaves each way
    float hpfSprFm  = 0.f; // 0..1: the input audio into the spread: L and R cutoffs pushed in opposite
                           // directions, up to +-4 octaves each per full-scale swing (Dual Dagger style)
    int   hpfSprSrc = 0;   // HPF_SPR_MONO / HPF_SPR_SIDE
    bool  hpf24     = false;
    bool  filtersAll = true; // dry path gets the filters too
    float lpfCut    = 1.f;
    float lpfRes    = 0.f;
    bool  lpf24     = false;

    DriveParams drive[2];
    bool        oversample = true;

    float mix      = 1.f;   // 0 dry .. 1 wet
    bool  mixEqPow = false; // linear by default: no level bump when the drives are clean

    MotionParams motion;
    bool         motionPre = false; // MOTION before the drives (else after the LPF)
    ResoParams   reso;
    bool         resoPre = false;

    float inTrimDb = 0.f;
    SquashParams squash;

    bool smash  = false; // SMASH held (the firmware also pushes the drives and SQUASH); SQUASH uses the edges
    bool bypass = false; // crossfade to the untouched input (still through SQUASH, so levels compare)
    bool mute   = false;
};

// Knob position to cutoff. Both filters close all the way: the last 3% of travel fades to silence.
inline float HpfHz(float knob) { return 20.f * powf(16000.f / 20.f, clampf(knob, 0.f, 1.f)); }
inline float LpfHz(float knob) { return 20.f * powf(20000.f / 20.f, clampf(knob, 0.f, 1.f)); }
inline float HpfClose(float knob) { return clampf((1.f - knob) / 0.03f, 0.f, 1.f); }
inline float LpfClose(float knob) { return clampf(knob / 0.03f, 0.f, 1.f); }

#ifdef KS_DEBUG
// Diagnostic build only: L/R sums at six points down the chain (0 input, 1 into the drives, 2 after drives
// + DC + LPF, 3 after MOTION POST, 4 after RESO POST, 5 output) and a few internal values, read over USB.
struct ChainDebug
{
    float ll[6] = {}, rr[6] = {}, lr[6] = {};
    float motWet = 0.f, motWetT = 0.f, motFb = 0.f, motShift[3] = {}, motAng[3] = {};
    int   motActive = 0;
    float drvWet[2] = {}, drvGain[2] = {}, sqGain = 0.f, sqEnv = 0.f;
};
#endif

struct ChainMeters
{
    float bite      = 0.f; // 0..1
    float grDb      = 0.f;
    float lfo       = 0.f; // MOTION's LFO, -1..1
};

#ifdef KS_DEBUG
#define KS_TAP(k, l, r) Tap(k, l, r, n)
#else
#define KS_TAP(k, l, r)
#endif

class Chain
{
  public:
    static constexpr int kMaxBlock = Oversampler4x::kMaxBlock;
    static constexpr int kLatency  = Oversampler4x::kLatency;

    // Call once after the memory is up (SDRAM on the module)
    void Init()
    {
        motion_.Init(g_ksMotionMem);
        reso_.Init(g_ksResoMem);
    }

    void Process(const ChainParams& p, const float* inL, const float* inR, float* outL, float* outR,
                 int n, ChainMeters& m, bool configure = true, bool spread = false)
    {
        // Configuration. The firmware runs the audio in small blocks (a few samples) so the CPU's power
        // draw pulses above hearing. New settings arrive once a millisecond (configure = true); everything
        // below glides per sample towards them anyway. With spread, the six parts are reconfigured one per
        // block instead of all in one, so no single short block has to carry all of it.
        const int os = p.oversample ? 4 : 1;
        // SMASH letting go. While it's held the drives can sit on a large offset (a crusher after a stage with
        // its OUTPUT up passes many times full scale), which the DC blocker takes out. On release that offset
        // fades with the drives, but the blocker remembers it for another 100 ms and SQUASH's gain turns what
        // is left into an output stuck at the ceiling: silence, then the sound snapping back. So for 12 ms the
        // drives glide back ten times faster and the blocker forgets ten times faster, wet and dry alike.
        if(smashWas_ && !p.smash)
            relFast_ = (int)(0.012f * kSampleRate);
        if(p.smash)
            relFast_ = 0;
        smashWas_       = p.smash;
        const bool fast = relFast_ > 0;
        relFast_        = relFast_ > n ? relFast_ - n : 0;
        const float dcTarget = fast ? DcBlock::kFast : DcBlock::kSlow;
        if(configure)
            pending_ = kCfgAll;
        if(fast != fastWas_)
            pending_ |= kCfgDrvA | kCfgDrvB;
        fastWas_       = fast;
        // the lowest pending part, or all of them; the very first configuration is always done in full, so
        // every part starts on the same sample whatever the block size (MOTION's oscillators and the crush
        // clocks would otherwise run a few samples out of step for good)
        const int todo = spread && started_ ? (pending_ & -pending_) : pending_;
        started_       = true;
        pending_ &= ~todo;
        if(todo & kCfgDrvA)
            drv_[0].Configure(p.drive[0], os, fast);
        if(todo & kCfgDrvB)
            drv_[1].Configure(p.drive[1], os, fast);
        if(todo & kCfgSquash)
            squash_.Configure(p.squash);
        squash_.SetSmash(p.smash);
        if(todo & kCfgMotion)
            motion_.Configure(p.motion);
        if(todo & kCfgReso)
            reso_.Configure(p.reso);
        if(todo & kCfgChain)
        {
        Cfg& c = cfg_;
        const bool  hpfOff = p.hpfCut < 0.01f;
        c.hpfW   = CutoffToW(hpfOff ? 10.f : HpfHz(p.hpfCut));
        c.fmOct  = 6.f * p.hpfFm * p.hpfFm; // octaves per unit of audio
        c.sprOct = 2.f * clampf(p.hpfSpread, -1.f, 1.f);
        c.sprFm  = 4.f * p.hpfSprFm * p.hpfSprFm; // octaves per unit of audio, each way
        // resonance fades in over the bottom 3% of the knob (it used to snap on at 1% and click); the filter
        // also glides it per sample, so RES turns and button jumps don't step either
        c.hpfR   = Ms20Feedback(p.hpfRes) * clampf(p.hpfCut / 0.03f, 0.f, 1.f);
        c.hpfDrv = dbToGain(24.f * clampf(p.hpfDrive, 0.f, 1.f));
        // the output soft clip comes in with DRIVE, and with audio FM (swept resonance throws big peaks)
        c.hpfSat = clampf(fmaxf(p.hpfDrive, fmaxf(p.hpfFm, p.hpfSprFm)) * 4.f, 0.f, 1.f);
        const bool  lpfOff = p.lpfCut > 0.99f;
        c.lpfG   = CutoffToG(lpfOff ? 22000.f : LpfHz(p.lpfCut));
        c.lres   = lpfOff ? 0.f : p.lpfRes;
        c.closeTarget = HpfClose(p.hpfCut) * LpfClose(p.lpfCut);
        c.inTrim = dbToGain(p.inTrimDb);
        if(p.mixEqPow)
        {
            c.dryG = cosf(p.mix * 0.5f * kPi);
            c.wetG = sinf(p.mix * 0.5f * kPi);
        }
        else
        {
            c.dryG = 1.f - p.mix;
            c.wetG = p.mix;
        }
        }
        const Cfg&  c      = cfg_;
        const float hpfW = c.hpfW, fmOct = c.fmOct, sprOct = c.sprOct, sprFm = c.sprFm, hpfR = c.hpfR,
                    hpfDrv = c.hpfDrv, hpfSat = c.hpfSat, lpfG = c.lpfG, lres = c.lres,
                    closeTarget = c.closeTarget, inTrim = c.inTrim, dryG = c.dryG, wetG = c.wetG;

        float hl[kMaxBlock], hr[kMaxBlock], dl[kMaxBlock], dr[kMaxBlock], rl[kMaxBlock], rr[kMaxBlock];
        float ul[4 * kMaxBlock], ur[4 * kMaxBlock];
        KS_TAP(0, inL, inR);

        // HPF (fully CCW sits at 10 Hz: effectively off, and no click when it comes in), dry branch
        for(int i = 0; i < n; i++)
        {
            float xl = inL[i] * inTrim, xr = inR[i] * inTrim;
            // cutoff offsets in octaves: SPREAD (+ audio into it, L and R opposite), then AUDIO FM
            float spr = sprOct;
            if(sprFm > 0.f)
            {
                float sa = p.hpfSprSrc == HPF_SPR_SIDE ? 0.5f * (xl - xr) : 0.5f * (xl + xr);
                spr += clampf(sprFm * sa, -4.f, 4.f);
            }
            float el = -spr, er = spr;
            if(fmOct > 0.f)
            {
                float a = xl, b = xr;
                if(p.hpfFmSrc == HPF_FM_CROSS)
                {
                    a = xr;
                    b = xl;
                }
                else if(p.hpfFmSrc == HPF_FM_MONO)
                    a = b = 0.5f * (xl + xr);
                el += clampf(fmOct * a, -5.f, 5.f); // at most +-5 octaves
                er += clampf(fmOct * b, -5.f, 5.f);
            }
            float ml = 1.f, mr = 1.f;
            if(el != 0.f || er != 0.f)
            {
                ml = fastExp2(clampf(el, -7.f, 7.f));
                mr = fastExp2(clampf(er, -7.f, 7.f));
            }
            hl[i]    = hpf_[0].Process(xl, hpfW, hpfR, hpfDrv, hpfSat, p.hpf24, ml);
            hr[i]    = hpf_[1].Process(xr, hpfW, hpfR, hpfDrv, hpfSat, p.hpf24, mr);
            rl[i]    = rawDelay_[0].Process(xl, kLatency); // the untouched input, for BYPASS
            rr[i]    = rawDelay_[1].Process(xr, kLatency);
            float a  = p.filtersAll ? hl[i] : xl, b = p.filtersAll ? hr[i] : xr;
            dcDryR_ += (dcTarget - dcDryR_) * 0.02f;
            dl[i]    = dcDry_[0].Process(dryDelay_[0].Process(a, kLatency), dcDryR_); // same DC blocker as wet: no
            dr[i]    = dcDry_[1].Process(dryDelay_[1].Process(b, kLatency), dcDryR_); // low-end phase shift between them
        }

        // MOTION / RESO set to PRE: on the wet path only, before the drives
        if(p.motionPre)
            motion_.ProcessBlock(hl, hr, n);
        if(p.resoPre)
            reso_.ProcessBlock(hl, hr, n);

        KS_TAP(1, hl, hr);
        // wet: drives, 4x oversampled (or at 1x with the same delay, so the blend never shifts)
        if(p.oversample)
        {
            os_.Up(hl, hr, ul, ur, n);
            drv_[0].ProcessBlock(ul, ur, 4 * n);
            drv_[1].ProcessBlock(ul, ur, 4 * n);
            os_.Down(ul, ur, hl, hr, n);
        }
        else
        {
            drv_[0].ProcessBlock(hl, hr, n);
            drv_[1].ProcessBlock(hl, hr, n);
            for(int i = 0; i < n; i++)
            {
                hl[i] = wetDelay_[0].Process(hl[i], kLatency);
                hr[i] = wetDelay_[1].Process(hr[i], kLatency);
            }
        }

        // DC blocker and LPF on wet, LPF on dry too when FILTERS = ALL
        for(int i = 0; i < n; i++)
        {
            dcR_ += (dcTarget - dcR_) * 0.02f;
            hl[i] = lpf_[0].Process(dc_[0].Process(hl[i], dcR_), lpfG, lres, p.lpf24, false);
            hr[i] = lpf_[1].Process(dc_[1].Process(hr[i], dcR_), lpfG, lres, p.lpf24, false);
            if(p.filtersAll)
            {
                dl[i] = lpfDry_[0].Process(dl[i], lpfG, lres, p.lpf24, false);
                dr[i] = lpfDry_[1].Process(dr[i], lpfG, lres, p.lpf24, false);
            }
        }

        // MOTION / RESO set to POST
        KS_TAP(2, hl, hr);
        if(!p.motionPre)
            motion_.ProcessBlock(hl, hr, n);
        KS_TAP(3, hl, hr);
        if(!p.resoPre)
            reso_.ProcessBlock(hl, hr, n);
        KS_TAP(4, hl, hr);

        for(int i = 0; i < n; i++)
        {
            float wl = hl[i], wr = hr[i], al = dl[i], ar = dr[i];

            // filters fully closed = silence (smoothed so it never clicks)
            close_ += (closeTarget - close_) * 0.002f;
            wl *= close_;
            wr *= close_;
            if(p.filtersAll)
            {
                al *= close_;
                ar *= close_;
            }

            // MIX, then SQUASH
            mixDry_ += (dryG - mixDry_) * 0.002f;
            mixWet_ += (wetG - mixWet_) * 0.002f;
            float ol  = al * mixDry_ + wl * mixWet_;
            float orr = ar * mixDry_ + wr * mixWet_;
            byp_ += ((p.bypass ? 1.f : 0.f) - byp_) * 0.004f;
            ol += byp_ * (rl[i] - ol);
            orr += byp_ * (rr[i] - orr);
            squash_.Process(ol, orr);
            mute_ += ((p.mute ? 0.f : 1.f) - mute_) * 0.004f;
            outL[i] = ol * mute_;
            outR[i] = orr * mute_;
        }
        float b = fmaxf(drv_[0].TakeBite(), drv_[1].TakeBite());
        bite_ += (b - bite_) * 0.2f * (float)n * (1.f / 48.f); // same speed whatever the block size
        m.bite = bite_;
        m.grDb = squash_.GainReductionDb();
        m.lfo  = motion_.Lfo();
        KS_TAP(5, outL, outR);
#ifdef KS_DEBUG
        motion_.Debug(dbg.motWet, dbg.motWetT, dbg.motFb, dbg.motShift, dbg.motAng);
        dbg.motActive = motion_.Active();
        for(int s = 0; s < 2; s++)
        {
            dbg.drvWet[s]  = drv_[s].DbgWet();
            dbg.drvGain[s] = drv_[s].DbgGain();
        }
        dbg.sqGain = squash_.DbgGain();
        dbg.sqEnv  = squash_.DbgEnv();
#endif
    }

#ifdef KS_DEBUG
    ChainDebug dbg;
    inline void Tap(int k, const float* l, const float* r, int n)
    {
        float a = 0.f, b = 0.f, c = 0.f;
        for(int i = 0; i < n; i++)
        {
            a += l[i] * l[i];
            b += r[i] * r[i];
            c += l[i] * r[i];
        }
        dbg.ll[k] += a;
        dbg.rr[k] += b;
        dbg.lr[k] += c;
    }
#endif

  private:
    Ms20Hpf       hpf_[2];
    ResFilter     lpf_[2], lpfDry_[2];
    Oversampler4x os_;
    DriveStage    drv_[2];
    Delay<64>     dryDelay_[2], wetDelay_[2], rawDelay_[2];
    DcBlock       dc_[2], dcDry_[2];
    float         dcR_ = DcBlock::kSlow, dcDryR_ = DcBlock::kSlow;
    int           relFast_  = 0;
    bool          smashWas_ = false, fastWas_ = false;
    enum
    {
        kCfgDrvA = 1, kCfgDrvB = 2, kCfgSquash = 4, kCfgMotion = 8, kCfgReso = 16, kCfgChain = 32, kCfgAll = 63
    };
    int  pending_ = kCfgAll;
    bool started_ = false;
    struct Cfg
    {
        float hpfW = 0.f, fmOct = 0.f, sprOct = 0.f, sprFm = 0.f, hpfR = 0.f, hpfDrv = 1.f, hpfSat = 0.f;
        float lpfG = 0.f, lres = 0.f, closeTarget = 1.f, inTrim = 1.f, dryG = 0.f, wetG = 1.f;
    } cfg_;
    Squash        squash_;
    Motion        motion_;
    Reso          reso_;
    float         mixDry_ = 0.f, mixWet_ = 1.f, bite_ = 0.f, close_ = 1.f, byp_ = 0.f, mute_ = 1.f;
};

} // namespace ks
