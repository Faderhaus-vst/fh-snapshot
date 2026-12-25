#include "SnapshotNoise.h"

using namespace snapnoise;

namespace
{
    constexpr float pi = juce::MathConstants<float>::pi;
    constexpr float twoPi = juce::MathConstants<float>::twoPi;

    inline uint32_t xorshift (uint32_t& s) noexcept
    {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        return s;
    }

    inline float walkValue (const Walk& w) noexcept
    {
        return w.from + (w.to - w.from) * (0.5f - 0.5f * std::cos (pi * w.pos));
    }

    bool isCrackly (Noise t) noexcept
    {
        return t == Noise::vinyl1 || t == Noise::vinyl2 || t == Noise::shellac;
    }
}

juce::StringArray snapnoise::noiseNames()
{
    return { "Cassette 1", "Cassette 2", "Reel to Reel 1", "Reel to Reel 2", "Vinyl 1", "Vinyl 2", "Shellac",
             "Mains Hum 50 Hz", "Mains Hum 60 Hz", "Tube Amp", "AM Radio", "Shortwave", "Room Tone" };
}

//==============================================================================
void Svf::set (float fc, float sr, float q) noexcept
{
    fc = juce::jlimit (5.0f, 0.49f * sr, fc);
    const float g = std::tan (pi * fc / sr);
    k = 1.0f / q;
    a1 = 1.0f / (1.0f + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
}

//==============================================================================
// Rauschquellen

void NoiseGen::prepare (double sampleRate)
{
    sr = (float) sampleRate;

    // Jede Quelle einmal laufen lassen und auf ihren Ziel-Pegel normieren (Knistern leiser, sonst zu hohe Spitzen).
    const auto keep = type;
    const int warm = (int) (0.2f * sr), len = (int) (1.0f * sr);
    for (int t = 0; t < (int) Noise::count; ++t)
    {
        type = (Noise) t;
        norm[(size_t) t] = 1.0f;
        reset();
        double sum = 0.0;
        for (int i = 0; i < warm + len; ++i)
        {
            float l, r;
            next (l, r);
            if (i >= warm) sum += (double) l * l;
        }
        const float rms = (float) std::sqrt (sum / len);
        const float target = isCrackly ((Noise) t) ? 0.04f : 0.1f;   // -28 / -20 dBFS
        norm[(size_t) t] = rms > 1.0e-9f ? target / rms : 0.0f;
    }
    type = keep;
    reset();
}

void NoiseGen::reset()
{
    const uint32_t seeds[2] = { 0x2545f491u, 0x6c8e9cf5u };
    for (int c = 0; c < 2; ++c)
    {
        auto& s = ch[(size_t) c];
        s = Channel();
        s.seed = seeds[c];
        s.crackleBp.set (2600.0f, sr, 0.9f);
        s.popBp.set (700.0f, sr, 1.2f);

        switch (type)
        {
            case Noise::cassette1: s.f1.set (1200.0f, sr, 0.6f);  s.f2.set (11000.0f, sr, 0.7f); break;
            case Noise::cassette2: s.f1.set (1500.0f, sr, 0.6f);  s.f2.set (8500.0f, sr, 0.7f);  s.o1.set (60.0f, sr); break;
            case Noise::reel1:     s.f1.set (150.0f, sr, 0.6f);   s.f2.set (13000.0f, sr, 0.7f); break;
            case Noise::reel2:     s.f1.set (200.0f, sr, 0.6f);   s.f2.set (7000.0f, sr, 0.7f);  break;
            case Noise::vinyl1:    s.f1.set (300.0f, sr, 0.6f);   s.f2.set (5000.0f, sr, 0.7f);  break;
            case Noise::vinyl2:    s.f1.set (250.0f, sr, 0.6f);   s.f2.set (4500.0f, sr, 0.7f);  s.o1.set (35.0f, sr); break;
            case Noise::shellac:   s.f1.set (500.0f, sr, 0.7f);   s.f2.set (4500.0f, sr, 0.8f);  break;
            case Noise::hum50:
            case Noise::hum60:     s.f2.set (9000.0f, sr, 0.7f);  break;
            case Noise::tubeAmp:   s.f1.set (2000.0f, sr, 0.6f);  s.f2.set (12000.0f, sr, 0.7f); s.f3.set (1800.0f, sr, 0.7f); break;
            case Noise::amRadio:   s.f1.set (300.0f, sr, 0.7f);   s.f2.set (3000.0f, sr, 0.9f);  break;
            case Noise::shortwave: s.f1.set (250.0f, sr, 0.7f);   s.f2.set (2800.0f, sr, 0.9f);  break;
            case Noise::roomTone:  s.o1.set (350.0f, sr);         s.f2.set (6000.0f, sr, 0.7f);  break;
            case Noise::count:     break;
        }
    }
    humPhase = whistlePhase = 0.0;
    monoSeed = 0x9e3779b9u;
    for (auto& w : walks) w = Walk();
    for (auto& v : shared) v = 0.0f;
}

float NoiseGen::white (int c) noexcept
{
    return (float) (int32_t) xorshift (ch[(size_t) c].seed) * (1.0f / 2147483648.0f);
}

float NoiseGen::pink (int c) noexcept
{
    auto& s = ch[(size_t) c];
    const float w = white (c);
    s.p0 = 0.99765f * s.p0 + w * 0.0990460f;
    s.p1 = 0.96300f * s.p1 + w * 0.2965164f;
    s.p2 = 0.57000f * s.p2 + w * 1.0526913f;
    return (s.p0 + s.p1 + s.p2 + w * 0.1848f) * 0.25f;
}

float NoiseGen::monoRandom() noexcept
{
    return (float) (xorshift (monoSeed) >> 8) * (1.0f / 16777216.0f);
}

float NoiseGen::walk (int idx, float minPeriod, float maxPeriod) noexcept
{
    auto& w = walks[(size_t) idx];
    w.pos += w.step;
    if (w.pos >= 1.0f)
    {
        w.from = w.to;
        w.to = monoRandom() * 2.0f - 1.0f;
        w.pos = 0.0f;
        w.step = 1.0f / ((minPeriod + (maxPeriod - minPeriod) * monoRandom()) * sr);
    }
    return walkValue (w);
}

float NoiseGen::crackle (int c, float perSecond, float popsPerSecond) noexcept
{
    auto& s = ch[(size_t) c];
    float tick = 0.0f, pop = 0.0f;
    const float u = 0.5f + 0.5f * white (c);
    if (u < perSecond / sr)
    {
        const float a = 0.5f + 0.5f * white (c);
        tick = (white (c) < 0.0f ? -1.0f : 1.0f) * (0.15f + 0.85f * a * a * a) * 6.0f;
    }
    if (popsPerSecond > 0.0f && (0.5f + 0.5f * white (c)) < popsPerSecond / sr)
        pop = (white (c) < 0.0f ? -1.0f : 1.0f) * (2.5f + 2.5f * (0.5f + 0.5f * white (c)));
    return s.crackleBp.bp (tick) + s.popBp.bp (pop);
}

float NoiseGen::raw (int c) noexcept
{
    auto& s = ch[(size_t) c];
    switch (type)
    {
        case Noise::cassette1: return s.f2.lp (s.f1.hp (white (c)));
        case Noise::cassette2:
        {
            s.brown = 0.995f * s.brown + 0.05f * white (c);
            return s.f2.lp (s.f1.hp (white (c))) * (1.0f + 0.35f * shared[0]) + 2.0f * s.o1.lp (s.brown);
        }
        case Noise::reel1:     return s.f2.lp (s.f1.hp (pink (c)));
        case Noise::reel2:     return s.f2.lp (s.f1.hp (pink (c))) * (1.0f + 0.3f * shared[1]);
        case Noise::vinyl1:    return 0.12f * s.f2.lp (s.f1.hp (pink (c))) + crackle (c, 7.0f, 0.2f);
        case Noise::vinyl2:
        {
            s.brown = 0.997f * s.brown + 0.05f * white (c);
            return 0.2f * s.f2.lp (s.f1.hp (pink (c))) + crackle (c, 22.0f, 0.7f) + 1.5f * s.o1.lp (s.brown);
        }
        case Noise::shellac:   return 0.5f * s.f2.lp (s.f1.hp (white (c))) + crackle (c, 45.0f, 1.2f);
        case Noise::hum50:
        case Noise::hum60:     return shared[2] + 0.004f * s.f2.lp (white (c));
        case Noise::tubeAmp:   return s.f3.lp (shared[2]) + 0.06f * s.f2.lp (s.f1.hp (pink (c)));
        case Noise::amRadio:   return s.f2.lp (s.f1.hp (white (c))) * (0.55f + 0.45f * shared[3]) + 0.3f * crackle (c, 9.0f, 0.0f);
        case Noise::shortwave: return s.f2.lp (s.f1.hp (white (c))) * (0.5f + 0.45f * shared[1]) + 0.12f * shared[3];
        case Noise::roomTone:
        {
            s.brown = 0.998f * s.brown + 0.04f * white (c);
            return s.o1.lp (s.brown) + 0.05f * s.f2.lp (pink (c));
        }
        case Noise::count: break;
    }
    return 0.0f;
}

void NoiseGen::next (float& l, float& r) noexcept
{
    // gemeinsame (mono) Anteile: Bandmodulation, Brummen, Pfeifton
    switch (type)
    {
        case Noise::cassette2: shared[0] = walk (0, 0.3f, 1.5f); break;
        case Noise::reel2:     shared[1] = walk (1, 0.02f, 0.06f); break;
        case Noise::hum50:
        case Noise::hum60:
        {
            humPhase += (type == Noise::hum50 ? 50.0 : 60.0) / sr;
            humPhase -= std::floor (humPhase);
            const float p = twoPi * (float) humPhase;
            shared[2] = std::sin (p) + 0.45f * std::sin (2.0f * p) + 0.3f * std::sin (3.0f * p)
                      + 0.12f * std::sin (4.0f * p) + 0.15f * std::sin (5.0f * p);
            break;
        }
        case Noise::tubeAmp:
        {
            // Netzteil-Restwelligkeit: zweiweggleichgerichteter 50-Hz-Sinus (100 Hz und Obertöne)
            humPhase += 50.0 / sr;
            humPhase -= std::floor (humPhase);
            shared[2] = std::abs (std::sin (twoPi * (float) humPhase)) - 0.63662f;
            break;
        }
        case Noise::amRadio:
        {
            const float b = walk (3, 0.004f, 0.03f);
            shared[3] = b * b * b;
            break;
        }
        case Noise::shortwave:
        {
            shared[1] = walk (1, 1.5f, 5.0f);                                  // Schwund
            whistlePhase += (1100.0 + 500.0 * walk (0, 2.0f, 6.0f)) / sr;   // wandernder Überlagerungston
            whistlePhase -= std::floor (whistlePhase);
            shared[3] = std::sin (twoPi * (float) whistlePhase);
            break;
        }
        default: break;
    }

    const float n = norm[(size_t) type];
    // weiche Begrenzung bei ca. -3 dBFS: einzelne laute Knackser übersteuern nicht
    l = 0.7f * std::tanh (raw (0) * n * (1.0f / 0.7f));
    r = 0.7f * std::tanh (raw (1) * n * (1.0f / 0.7f));
}
