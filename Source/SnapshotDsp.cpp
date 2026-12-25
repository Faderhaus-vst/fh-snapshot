#include "SnapshotDsp.h"

namespace
{
    constexpr float pi = juce::MathConstants<float>::pi;
    constexpr float twoPi = juce::MathConstants<float>::twoPi;
    constexpr int sub = 32;   // Teilblock: Filterkoeffizienten werden je Teilblock nachgeführt

    inline float dbToGain (float db) noexcept { return std::pow (10.0f, db * 0.05f); }
    inline float lerp (float a, float b, float t) noexcept { return a + (b - a) * t; }

    /** Weiche Begrenzung oberhalb von 0,7 (darunter unverändert). */
    inline float knee (float x) noexcept
    {
        const float a = std::abs (x);
        if (a <= 0.7f) return x;
        return std::copysign (0.7f + 0.3f * std::tanh ((a - 0.7f) / 0.3f), x);
    }

    inline float quantise (float x, float bits) noexcept
    {
        if (bits >= 23.5f) return x;
        const float q = std::pow (2.0f, bits - 1.0f);
        return std::round (x * q) / q;
    }

    inline float coefMs (float ms, float sr) noexcept { return 1.0f - std::exp (-1.0f / (0.001f * ms * sr)); }
}

juce::StringArray SnapshotDsp::echoTimeNames()
{
    return { "1/16", "1/8", "1/8.", "1/4", "1/4.", "1/2" };
}

float SnapshotDsp::echoTimeBeats (int index)
{
    static const float beats[] { 0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f };
    return beats[juce::jlimit (0, 5, index)];
}

//==============================================================================
float SnapshotDsp::random01() noexcept
{
    seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
    return (float) (seed & 0xffffff) / (float) 0xffffff;
}

float SnapshotDsp::nextWalk (Walk& w, float minPeriod, float maxPeriod) noexcept
{
    if (w.pos >= 1.0f)
    {
        w.from = w.to;
        w.to = random01() * 2.0f - 1.0f;
        w.pos = 0.0f;
        w.step = 1.0f / (lerp (minPeriod, maxPeriod, random01()) * sr);
    }
    w.pos = juce::jmin (1.0f, w.pos + w.step);
    return w.from + (w.to - w.from) * (0.5f - 0.5f * std::cos (pi * w.pos));
}

float SnapshotDsp::readLine (const std::vector<float>& line, int write, float d) const noexcept
{
    const int size = (int) line.size();
    d = juce::jlimit (0.0f, (float) (size - 3), d);
    const int i0 = (int) d;
    const float f = d - (float) i0;
    int a = write - i0;     if (a < 0) a += size;
    int b = a - 1;          if (b < 0) b += size;
    return line[(size_t) a] + (line[(size_t) b] - line[(size_t) a]) * f;
}

//==============================================================================
void SnapshotDsp::prepare (double newSampleRate, int maxBlockSize, int numChannels)
{
    sampleRate = newSampleRate;
    sr = (float) newSampleRate;
    juce::ignoreUnused (numChannels);

    auto initLin = [this] (Lin& v, float ms, float value) { v.reset (sampleRate, ms * 0.001); v.setCurrentAndTargetValue (value); };
    for (auto& a : amount) initLin (a, 30.0f, 0.0f);
    initLin (inGain, 20.0f, 1.0f);   initLin (outGain, 20.0f, 1.0f);  initLin (mixW, 20.0f, 1.0f);
    initLin (dustPostW, 30.0f, 0.0f); initLin (echoMixW, 30.0f, 0.0f); initLin (echoFb, 30.0f, 0.0f);
    initLin (glueW, 30.0f, 0.0f);    initLin (clipW, 30.0f, 0.0f);    initLin (widthW, 30.0f, 1.0f);
    initLin (toneW, 30.0f, 0.0f);
    for (auto* v : { &swayWow, &swayFlutter, &swayStereo, &warmDrive, &warmBias, &warmMix, &crunchRate, &crunchBits,
                     &crunchSmooth, &glowDecay, &glowPre, &glowWidth, &fadeWear, &fadeDrops, &fadeBlur, &dustTone,
                     &dustFollow, &dustDuck })
        initLin (*v, 30.0f, 0.0f);
    initLin (echoTimeS, 120.0f, 0.5f);

    const int swaySize = (int) ((swayMaxWowMs * 1.6f + swayMaxFlutterMs * 2.0f) * 0.001f * sr) + 8;
    const int preSize = (int) (0.16f * sr) + 8;
    const int echoSize = (int) (maxEchoSeconds * sr) + 8;
    for (auto& c : chans)
    {
        c.swayLine.assign ((size_t) swaySize, 0.0f);
        c.preLine.assign ((size_t) preSize, 0.0f);
        c.echoLine.assign ((size_t) echoSize, 0.0f);
    }
    glowL.assign ((size_t) sub, 0.0f);
    glowR.assign ((size_t) sub, 0.0f);
    dry.setSize (2, juce::jmax (1, maxBlockSize));

    noise.prepare (sampleRate);
    reverb.setSampleRate (sampleRate);
    prepared = true;
    reset();
}

void SnapshotDsp::reset()
{
    for (auto& c : chans)
    {
        for (auto& b : c.band) { b.hp.reset(); b.lp.reset(); }
        std::fill (c.swayLine.begin(), c.swayLine.end(), 0.0f);
        std::fill (c.preLine.begin(), c.preLine.end(), 0.0f);
        std::fill (c.echoLine.begin(), c.echoLine.end(), 0.0f);
        c.warmTone.z = 0.0f;
        c.holdValue = 0.0f; c.holdPhase = 1.0f;
        for (auto* f : { &c.crunchLp, &c.phoneHp, &c.phoneLp, &c.glowHp, &c.fadeLp, &c.echoLp, &c.echoHp, &c.lowCut, &c.highCut })
            f->reset();
        c.toneSplit.z = 0.0f;
        c.dustTone.z = 0.0f;
        c.codecHold = 0.0f;
    }
    noise.reset();
    reverb.reset();
    swayWrite = preWrite = echoWrite = 0;
    wowPhase = flutterPhase = 0.0;
    env = dustEnv = 0.0f;
    dropGain = dropTarget = 1.0f;
    dropRemaining = 0;
    compGain = 1.0f; compEnv = 0.0f;
    matchIn = matchOut = 0.0f; matchGain = 1.0f;
    for (auto& s : shown) s.store (0.0f);
    fresh = true;
}

void SnapshotDsp::updateBands (const Settings& s)
{
    for (int m = 0; m < numModules; ++m)
    {
        const auto& ms = s.m[(size_t) m];
        const bool full = ms.lo <= 0.001f && ms.hi >= 0.999f;
        const float lo = rangeToHz (juce::jmin (ms.lo, ms.hi - 0.02f));
        const float hi = rangeToHz (juce::jmax (ms.hi, ms.lo + 0.02f));
        for (auto& c : chans)
        {
            auto& b = c.band[(size_t) m];
            b.active = ! full;
            b.hp.set (juce::jmax (20.0f, lo), sr, 0.7071f);
            b.lp.set (juce::jmin (20000.0f, hi), sr, 0.7071f);
        }
    }
}

//==============================================================================
void SnapshotDsp::process (juce::AudioBuffer<float>& buffer, const Settings& s)
{
    jassert (prepared);
    const int n = buffer.getNumSamples();
    const int numCh = juce::jmin (2, buffer.getNumChannels());
    if (n == 0 || numCh == 0) return;

    if (dry.getNumSamples() < n) dry.setSize (2, n, false, false, true);
    for (int c = 0; c < numCh; ++c) dry.copyFrom (c, 0, buffer, c, 0, n);

    // --- Ziele ---------------------------------------------------------------------
    const float year = juce::jlimit (0.0f, 1.0f, s.year);
    for (int m = 0; m < numModules; ++m)
    {
        const auto& ms = s.m[(size_t) m];
        amount[(size_t) m].setTargetValue (ms.on ? juce::jlimit (0.0f, 1.0f, ms.amount) * year : 0.0f);
    }
    inGain.setTargetValue (dbToGain (s.inputDb));
    outGain.setTargetValue (dbToGain (s.outputDb));
    mixW.setTargetValue (juce::jlimit (0.0f, 1.0f, s.mix));
    dustPostW.setTargetValue (s.dustPost);
    echoMixW.setTargetValue (s.echoOn ? s.echoMix * year : 0.0f);
    echoFb.setTargetValue (s.echoOn ? juce::jlimit (0.0f, 0.95f, s.echoFeedback) : 0.0f);
    echoTimeS.setTargetValue (juce::jmin (maxEchoSeconds - 0.01f, echoTimeBeats (s.echoTime) * 60.0f / (float) juce::jmax (20.0, s.bpm)));
    glueW.setTargetValue (s.glue);
    clipW.setTargetValue (s.clip);
    widthW.setTargetValue (s.width);
    toneW.setTargetValue (s.tone);

    const auto& d = s.m[dust]; const auto& w = s.m[sway]; const auto& h = s.m[warmth];
    const auto& k = s.m[crunch]; const auto& g = s.m[glow]; const auto& f = s.m[fade];
    dustTone.setTargetValue (d.p1); dustFollow.setTargetValue (d.p2); dustDuck.setTargetValue (d.p3);
    swayWow.setTargetValue (w.p1); swayFlutter.setTargetValue (w.p2); swayStereo.setTargetValue (w.p3);
    warmDrive.setTargetValue (h.p1); warmBias.setTargetValue (h.p2); warmMix.setTargetValue (h.p3);
    crunchRate.setTargetValue (k.p1); crunchBits.setTargetValue (k.p2); crunchSmooth.setTargetValue (k.p3);
    glowDecay.setTargetValue (g.p1); glowPre.setTargetValue (g.p2); glowWidth.setTargetValue (g.p3);
    fadeWear.setTargetValue (f.p1); fadeDrops.setTargetValue (f.p2); fadeBlur.setTargetValue (f.p3);

    if (fresh)   // erster Block nach reset: ohne Rampe auf die Zielwerte
    {
        for (auto& a : amount) a.setCurrentAndTargetValue (a.getTargetValue());
        for (auto* v : { &inGain, &outGain, &mixW, &dustPostW, &echoMixW, &echoFb, &glueW, &clipW, &widthW, &toneW,
                         &swayWow, &swayFlutter, &swayStereo, &warmDrive, &warmBias, &warmMix, &crunchRate, &crunchBits,
                         &crunchSmooth, &glowDecay, &glowPre, &glowWidth, &fadeWear, &fadeDrops, &fadeBlur, &dustTone,
                         &dustFollow, &dustDuck, &echoTimeS })
            v->setCurrentAndTargetValue (v->getTargetValue());
        fresh = false;
    }

    if (d.type != currentNoise)
    {
        noise.setType ((snapnoise::Noise) juce::jlimit (0, (int) snapnoise::Noise::count - 1, d.type));
        currentNoise = d.type;
    }
    updateBands (s);

    const float envAtt = coefMs (5.0f, sr), envRel = coefMs (150.0f, sr);
    const float dropCoef = coefMs (4.0f, sr);
    const float matchCoef = coefMs (400.0f, sr);

    float* outL = buffer.getWritePointer (0);
    float* outR = numCh > 1 ? buffer.getWritePointer (1) : nullptr;
    const float* dryL = dry.getReadPointer (0);
    const float* dryR = dry.getReadPointer (numCh > 1 ? 1 : 0);

    float L[sub], R[sub], nL[sub], nR[sub], bL[sub], bR[sub], rL[sub], rR[sub];
    float amt[numModules][sub];

    for (int start = 0; start < n; start += sub)
    {
        const int len = juce::jmin (sub, n - start);

        // Mengen inkl. Flimmern
        for (int m = 0; m < numModules; ++m)
        {
            const float fl = s.m[(size_t) m].flicker;
            for (int i = 0; i < len; ++i)
            {
                const float wv = nextWalk (flickerWalk[(size_t) m], 0.25f, 1.6f);
                amt[m][i] = amount[(size_t) m].getNextValue() * (1.0f - fl * 0.85f * (0.5f + 0.5f * wv));
            }
            shown[(size_t) m].store (amt[m][len - 1]);
        }

        for (int i = 0; i < len; ++i)
        {
            const float gi = inGain.getNextValue();
            L[i] = outL[start + i] * gi;
            R[i] = (outR != nullptr ? outR[start + i] : outL[start + i]) * gi;
        }

        // Teilblock-Koeffizienten
        const float aWarm = amt[warmth][len - 1], aCrunch = amt[crunch][len - 1], aFade = amt[fade][len - 1];
        const float crunchTop = juce::jmin (sr, 44100.0f);
        const float crRateHz = k.type == 2 ? lerp (crunchTop, 8000.0f, juce::jmin (1.0f, aCrunch * 2.0f)) * std::pow (0.5f, aCrunch * k.p1 * 2.0f)
                                           : crunchTop * std::pow (2000.0f / crunchTop, aCrunch * k.p1);
        const float crSmoothHz = lerp (20000.0f, juce::jmax (300.0f, crRateHz * 0.45f), k.p3);
        const float fadeBlurHz = 20000.0f * std::pow (f.type == 1 ? 1200.0f / 20000.0f : 1800.0f / 20000.0f, aFade * f.p3);
        const float echoLpHz = lerp (12000.0f, 2500.0f, s.echoColour);
        for (auto& c : chans)
        {
            c.warmTone.set (lerp (20000.0f, 6000.0f, aWarm * (h.type == 1 ? 1.0f : 0.4f)), sr);
            c.crunchLp.set (juce::jmin (0.45f * sr, crSmoothHz), sr, 0.7071f);
            c.phoneHp.set (300.0f, sr, 0.9f);
            c.phoneLp.set (3400.0f, sr, 0.9f);
            c.glowHp.set (500.0f, sr, 0.7071f);
            c.fadeLp.set (juce::jmin (0.45f * sr, fadeBlurHz), sr, 0.7071f);
            c.echoLp.set (echoLpHz, sr, 0.7071f);
            c.echoHp.set (140.0f, sr, 0.7071f);
            c.lowCut.set (juce::jmax (20.0f, s.lowCutHz), sr, 0.7071f);
            c.highCut.set (juce::jmin (20000.0f, s.highCutHz), sr, 0.7071f);
            c.toneSplit.set (800.0f, sr);
            c.dustTone.set (2000.0f, sr);
        }

        // Hilfen: Bereich anwenden (Focus/Cut) um eine Verarbeitung herum
        auto withBand = [&] (int m, auto&& fx)
        {
            auto& b0 = chans[0].band[(size_t) m];
            auto& b1 = chans[1].band[(size_t) m];
            if (! b0.active)
            {
                fx (L, R);
                return;
            }
            for (int i = 0; i < len; ++i)
            {
                bL[i] = b0.lp.lp (b0.hp.hp (L[i]));
                bR[i] = b1.lp.lp (b1.hp.hp (R[i]));
                rL[i] = L[i] - bL[i];
                rR[i] = R[i] - bR[i];
            }
            fx (bL, bR);
            const bool cut = s.m[(size_t) m].cut;
            for (int i = 0; i < len; ++i)
            {
                L[i] = bL[i] + (cut ? 0.0f : rL[i]);
                R[i] = bR[i] + (cut ? 0.0f : rR[i]);
            }
        };

        // --- Dust: Rauschen erzeugen ------------------------------------------------
        for (int i = 0; i < len; ++i)
        {
            const float in = juce::jmax (std::abs (L[i]), std::abs (R[i]));
            env += (in - env) * (in > env ? envAtt : envRel);
            const float a = amt[dust][i];
            float l = 0.0f, r = 0.0f;
            if (a > 0.0f)
            {
                noise.next (l, r);
                const float tone = dustTone.getNextValue();
                const float lowL = chans[0].dustTone.lp (l), lowR = chans[1].dustTone.lp (r);
                const float gl = 1.0f + (0.5f - tone) * 1.6f, gh = 1.0f + (tone - 0.5f) * 1.6f;
                l = lowL * gl + (l - lowL) * gh;
                r = lowR * gl + (r - lowR) * gh;
                const float e = juce::jmin (1.0f, env * 4.0f);
                const float gain = a * a * 1.6f * lerp (1.0f, e, dustFollow.getNextValue())
                                 * (1.0f - dustDuck.getNextValue() * juce::jmin (1.0f, env * 3.0f) * 0.9f);
                l *= gain; r *= gain;
                auto& b0 = chans[0].band[dust]; auto& b1 = chans[1].band[dust];
                if (b0.active) { l = b0.lp.lp (b0.hp.hp (l)); r = b1.lp.lp (b1.hp.hp (r)); }
            }
            else
            {
                dustTone.skip (1); dustFollow.skip (1); dustDuck.skip (1);
            }
            const float post = dustPostW.getNextValue();
            nL[i] = l * post;  nR[i] = r * post;
            L[i] += l * (1.0f - post);
            R[i] += r * (1.0f - post);
        }

        // --- Sway: Wow & Flutter -------------------------------------------------
        if (amount[sway].isSmoothing() || amount[sway].getCurrentValue() > 0.0f)
        {
            withBand (sway, [&] (float* xl, float* xr)
            {
                const float wowHz = w.type == 1 ? 0.45f : (w.type == 2 ? 0.55f : (w.type == 3 ? 0.8f : 0.6f));
                for (int i = 0; i < len; ++i)
                {
                    const float a = amt[sway][i];
                    auto& c0 = chans[0]; auto& c1 = chans[1];
                    c0.swayLine[(size_t) swayWrite] = xl[i];
                    c1.swayLine[(size_t) swayWrite] = xr[i];

                    wowPhase += wowHz / sampleRate;       wowPhase -= std::floor (wowPhase);
                    flutterPhase += 9.5 / sampleRate;    flutterPhase -= std::floor (flutterPhase);
                    const float wobble = w.type == 1 ? nextWalk (wowWalk, 0.6f, 2.5f) : 0.0f;
                    const float fj = nextWalk (flutterWalk, 0.05f, 0.2f);
                    const float st = swayStereo.getNextValue() * pi * 0.5f;
                    const float wowDepth = a * swayWow.getNextValue() * swayMaxWowMs * (w.type == 1 ? 1.5f : 1.0f) * 0.001f * sr;
                    const float flDepth = a * swayFlutter.getNextValue() * swayMaxFlutterMs * 0.001f * sr;
                    const float p = twoPi * (float) wowPhase, q = twoPi * (float) flutterPhase;
                    const float wl = w.type == 1 ? wobble : std::sin (p);
                    const float wr = w.type == 1 ? wobble * std::cos (st) + std::sin (p) * std::sin (st) : std::sin (p + st);
                    const float fl = 0.7f * std::sin (q) + 0.3f * fj;
                    const float dl = wowDepth * (0.5f + 0.5f * wl) + flDepth * (0.5f + 0.5f * fl);
                    const float dr = wowDepth * (0.5f + 0.5f * juce::jlimit (-1.0f, 1.0f, wr)) + flDepth * (0.5f + 0.5f * fl);
                    const float yl = readLine (c0.swayLine, swayWrite, dl);
                    const float yr = readLine (c1.swayLine, swayWrite, dr);
                    if (++swayWrite >= (int) c0.swayLine.size()) swayWrite = 0;
                    if (w.type == 3) { xl[i] = 0.5f * (xl[i] + yl); xr[i] = 0.5f * (xr[i] + yr); }
                    else             { xl[i] = yl; xr[i] = yr; }
                }
            });
        }
        else
        {
            swayWow.skip (len); swayFlutter.skip (len); swayStereo.skip (len);
            for (int i = 0; i < len; ++i)
            {
                chans[0].swayLine[(size_t) swayWrite] = L[i];
                chans[1].swayLine[(size_t) swayWrite] = R[i];
                if (++swayWrite >= (int) chans[0].swayLine.size()) swayWrite = 0;
            }
        }

        // --- Warmth: Sättigung ------------------------------------------------------
        withBand (warmth, [&] (float* xl, float* xr)
        {
            for (int i = 0; i < len; ++i)
            {
                const float a = amt[warmth][i];
                const float drive = warmDrive.getNextValue(), biasP = warmBias.getNextValue(), mixP = warmMix.getNextValue();
                if (a <= 0.0f) continue;
                const float gdrv = 1.0f + a * (0.5f + drive * 1.5f) * 8.0f;
                const float bias = (biasP - 0.5f) * 0.6f * a;
                const float comp = 1.0f / std::pow (gdrv, 0.75f);
                const float wet = mixP * juce::jmin (1.0f, a * 3.0f);
                for (int ch = 0; ch < 2; ++ch)
                {
                    float* x = ch == 0 ? xl : xr;
                    const float v = x[i] * gdrv + bias;
                    float y;
                    switch (h.type)
                    {
                        case 1:  y = v / (1.0f + std::abs (v)) - bias / (1.0f + std::abs (bias)); break;           // Band
                        case 2:  y = v / std::pow (1.0f + v * v * v * v, 0.25f) - bias; break;                     // Transistor
                        case 3:  y = std::copysign (1.0f - std::exp (-2.0f * std::abs (v)), v)
                                   - std::copysign (1.0f - std::exp (-2.0f * std::abs (bias)), bias); break;     // Fuzz
                        default: y = std::tanh (v) - std::tanh (bias); break;                                      // Röhre
                    }
                    y = chans[(size_t) ch].warmTone.lp (y * comp);
                    x[i] = lerp (x[i], y, wet);
                }
            }
        });

        // --- Crunch: Sample-Rate & Bits ---------------------------------------------
        withBand (crunch, [&] (float* xl, float* xr)
        {
            for (int i = 0; i < len; ++i)
            {
                const float a = amt[crunch][i];
                const float bitsP = crunchBits.getNextValue();
                crunchRate.skip (1); crunchSmooth.skip (1);
                if (a <= 0.0f) continue;
                const float bits = k.type == 1 ? 24.0f - a * bitsP * 20.0f : 24.0f - a * bitsP * 14.0f;
                const bool hold = crRateHz < sr * 0.995f;
                bool tick = false;
                if (hold)
                {
                    chans[0].holdPhase += crRateHz / sr;
                    tick = chans[0].holdPhase >= 1.0f;
                    if (tick) chans[0].holdPhase -= 1.0f;
                }
                for (int ch = 0; ch < 2; ++ch)
                {
                    float* x = ch == 0 ? xl : xr;
                    auto& c = chans[(size_t) ch];
                    float v = x[i];
                    if (k.type == 2) v = lerp (v, c.phoneLp.lp (c.phoneHp.hp (v)) * 1.6f, juce::jmin (1.0f, a * 2.0f));
                    if (hold)
                    {
                        if (tick) c.holdValue = quantise (v, bits);
                        v = c.holdValue;
                    }
                    else
                    {
                        v = quantise (v, bits);
                    }
                    x[i] = c.crunchLp.lp (v);
                }
            }
        });

        // --- Glow: Raum & Federhall ---------------------------------------------------
        if (amount[glow].isSmoothing() || amount[glow].getCurrentValue() > 0.0f)
        {
            if (g.type != currentGlowType)
            {
                reverb.reset();
                currentGlowType = g.type;
            }
            juce::Reverb::Parameters rp;
            rp.roomSize = 0.3f + 0.68f * glowDecay.getTargetValue();
            rp.damping = g.type == 0 ? 0.25f : (g.type == 1 ? 0.1f : 0.55f);
            rp.width = glowWidth.getTargetValue();
            rp.wetLevel = 1.0f;
            rp.dryLevel = 0.0f;
            rp.freezeMode = 0.0f;
            reverb.setParameters (rp);
            glowDecay.skip (len); glowWidth.skip (len);

            withBand (glow, [&] (float* xl, float* xr)
            {
                for (int i = 0; i < len; ++i)
                {
                    auto& c0 = chans[0]; auto& c1 = chans[1];
                    c0.preLine[(size_t) preWrite] = xl[i];
                    c1.preLine[(size_t) preWrite] = xr[i];
                    const float pre = glowPre.getNextValue() * 0.15f * sr;
                    glowL[(size_t) i] = readLine (c0.preLine, preWrite, pre);
                    glowR[(size_t) i] = readLine (c1.preLine, preWrite, pre);
                    if (++preWrite >= (int) c0.preLine.size()) preWrite = 0;
                }
                reverb.processStereo (glowL.data(), glowR.data(), len);
                for (int i = 0; i < len; ++i)
                {
                    const float a = amt[glow][i];
                    float wl = glowL[(size_t) i], wr = glowR[(size_t) i];
                    if (g.type == 0)   // Feder: etwas mittiger und drahtiger
                    {
                        wl = chans[0].glowHp.hp (wl) * 0.6f + wl * 0.4f;
                        wr = chans[1].glowHp.hp (wr) * 0.6f + wr * 0.4f;
                    }
                    xl[i] = xl[i] * (1.0f - 0.35f * a) + wl * 0.8f * a;
                    xr[i] = xr[i] * (1.0f - 0.35f * a) + wr * 0.8f * a;
                }
            });
        }
        else
        {
            glowDecay.skip (len); glowPre.skip (len); glowWidth.skip (len);
            for (int i = 0; i < len; ++i)
            {
                chans[0].preLine[(size_t) preWrite] = L[i];
                chans[1].preLine[(size_t) preWrite] = R[i];
                if (++preWrite >= (int) chans[0].preLine.size()) preWrite = 0;
            }
        }

        // --- Fade: Bandverschleiß / Codec -------------------------------------------
        withBand (fade, [&] (float* xl, float* xr)
        {
            for (int i = 0; i < len; ++i)
            {
                const float a = amt[fade][i];
                const float wear = fadeWear.getNextValue(), drops = fadeDrops.getNextValue();
                fadeBlur.skip (1);
                const float wv = nextWalk (wearWalk, 0.6f, 3.0f);
                if (a <= 0.0f) { dropGain = 1.0f; dropTarget = 1.0f; dropRemaining = 0; continue; }

                // Aussetzer: zufällige Einbrüche
                if (dropRemaining > 0)
                {
                    if (--dropRemaining == 0) dropTarget = 1.0f;
                }
                else if (random01() < a * drops * 3.0f / sr)
                {
                    dropRemaining = (int) (lerp (0.02f, 0.18f, random01()) * sr);
                    dropTarget = f.type == 1 ? 0.0f : dbToGain (-lerp (12.0f, 36.0f, random01()));
                }
                dropGain += (dropTarget - dropGain) * dropCoef;

                float gain = dropGain;
                if (f.type == 0)   // Magnetband: langsames Pumpen und schnelles Zittern
                {
                    gain *= dbToGain (-a * wear * 8.0f * (0.5f + 0.5f * wv));
                    gain *= 1.0f - a * wear * 0.06f * (0.5f + 0.5f * std::sin (twoPi * (float) flutterPhase * 1.2f));
                }
                for (int ch = 0; ch < 2; ++ch)
                {
                    float* x = ch == 0 ? xl : xr;
                    auto& c = chans[(size_t) ch];
                    float v = c.fadeLp.lp (x[i]);
                    if (f.type == 1)   // Codec: grobe, verlustbehaftete Auflösung
                    {
                        const float bits = 16.0f - a * wear * 10.0f;
                        const float mu = 255.0f;
                        float e = std::copysign (std::log1p (mu * juce::jmin (1.0f, std::abs (v))) / std::log1p (mu), v);
                        e = quantise (e, bits);
                        v = std::copysign ((std::pow (1.0f + mu, std::abs (e)) - 1.0f) / mu, e);
                        if (dropTarget < 0.5f) v = c.codecHold * 0.9f;   // Paket fehlt: letzter Wert klingt nach
                        else c.codecHold = v;
                    }
                    x[i] = v * gain;
                }
            }
        });

        // --- Dust nach den Modulen ---------------------------------------------------
        for (int i = 0; i < len; ++i) { L[i] += nL[i]; R[i] += nR[i]; }

        // --- Double Exposure: Echo ---------------------------------------------------
        for (int i = 0; i < len; ++i)
        {
            const float mix = echoMixW.getNextValue(), fb = echoFb.getNextValue();
            const float ds = echoTimeS.getNextValue() * sr;
            auto& c0 = chans[0]; auto& c1 = chans[1];
            const float el = readLine (c0.echoLine, echoWrite, ds);
            const float er = readLine (c1.echoLine, echoWrite, ds);
            auto colour = [&] (Channel& c, float v)
            {
                v = c.echoLp.lp (c.echoHp.hp (v));
                const float drv = 1.0f + 2.0f * s.echoColour;
                return std::tanh (v * drv) / drv;
            };
            const float fl = colour (c0, el) * fb, fr = colour (c1, er) * fb;
            if (s.echoPing)
            {
                c0.echoLine[(size_t) echoWrite] = 0.5f * (L[i] + R[i]) * (mix > 0.0f ? 1.0f : 0.0f) + fr;
                c1.echoLine[(size_t) echoWrite] = fl;
            }
            else
            {
                c0.echoLine[(size_t) echoWrite] = (mix > 0.0f ? L[i] : 0.0f) + fl;
                c1.echoLine[(size_t) echoWrite] = (mix > 0.0f ? R[i] : 0.0f) + fr;
            }
            if (++echoWrite >= (int) c0.echoLine.size()) echoWrite = 0;
            L[i] = L[i] * (1.0f - 0.4f * mix) + el * mix;
            R[i] = R[i] * (1.0f - 0.4f * mix) + er * mix;
        }

        // --- Master -----------------------------------------------------------------
        const bool lowOn = s.lowCutHz > 20.5f, highOn = s.highCutHz < 19900.0f;
        const float threshDb = -6.0f - 18.0f * s.glue;
        for (int i = 0; i < len; ++i)
        {
            float l = L[i], r = R[i];
            auto& c0 = chans[0]; auto& c1 = chans[1];
            if (lowOn)  { l = c0.lowCut.hp (l);  r = c1.lowCut.hp (r); }
            if (highOn) { l = c0.highCut.lp (l); r = c1.highCut.lp (r); }

            const float t = toneW.getNextValue();
            if (std::abs (t) > 0.001f)
            {
                const float gl = dbToGain (-6.0f * t), gh = dbToGain (6.0f * t);
                const float ll = c0.toneSplit.lp (l), lr = c1.toneSplit.lp (r);
                l = ll * gl + (l - ll) * gh;
                r = lr * gl + (r - lr) * gh;
            }
            else
            {
                c0.toneSplit.lp (l); c1.toneSplit.lp (r);
            }

            const float glue = glueW.getNextValue();
            if (glue > 0.0f)
            {
                const float lvl = juce::jmax (std::abs (l), std::abs (r));
                compEnv += (lvl - compEnv) * (lvl > compEnv ? coefMs (10.0f, sr) : coefMs (180.0f, sr));
                const float over = juce::Decibels::gainToDecibels (compEnv, -120.0f) - threshDb;
                const float grDb = over > 0.0f ? -over * 0.5f : 0.0f;
                const float target = dbToGain (grDb + glue * 4.0f);
                compGain += (target - compGain) * coefMs (20.0f, sr);
                l *= lerp (1.0f, compGain, juce::jmin (1.0f, glue * 4.0f));
                r *= lerp (1.0f, compGain, juce::jmin (1.0f, glue * 4.0f));
            }

            const float cl = clipW.getNextValue();
            if (cl > 0.0f)
            {
                const float drv = dbToGain (cl * 12.0f);
                const float comp = 1.0f / std::sqrt (drv);
                l = lerp (l, knee (l * drv) * comp, juce::jmin (1.0f, cl * 5.0f));
                r = lerp (r, knee (r * drv) * comp, juce::jmin (1.0f, cl * 5.0f));
            }

            const float wd = widthW.getNextValue();
            const float mid = 0.5f * (l + r), side = 0.5f * (l - r) * wd;
            l = mid + side; r = mid - side;

            L[i] = l; R[i] = r;
        }

        // --- Loudness-Match, Mix, Output ---------------------------------------------
        for (int i = 0; i < len; ++i)
        {
            const float dl = dryL[start + i], dr = dryR[start + i];
            if (s.loudnessMatch)
            {
                matchIn += (0.5f * (dl * dl + dr * dr) - matchIn) * matchCoef;
                matchOut += (0.5f * (L[i] * L[i] + R[i] * R[i]) - matchOut) * matchCoef;
                const float target = matchOut > 1.0e-9f && matchIn > 1.0e-9f
                                         ? juce::jlimit (0.25f, 4.0f, std::sqrt (matchIn / matchOut)) : matchGain;
                matchGain += (target - matchGain) * coefMs (60.0f, sr);
            }
            else
            {
                matchGain += (1.0f - matchGain) * coefMs (60.0f, sr);
            }
            const float mx = mixW.getNextValue(), go = outGain.getNextValue();
            const float yl = (dl * (1.0f - mx) + L[i] * matchGain * mx) * go;
            const float yr = (dr * (1.0f - mx) + R[i] * matchGain * mx) * go;
            outL[start + i] = yl;
            if (outR != nullptr) outR[start + i] = yr;
        }
    }
}
