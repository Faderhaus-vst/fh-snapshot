#pragma once

// Rauschquellen und Grundbausteine, übernommen aus FH Heirloom (HeirloomDsp, Stand 0.1.0).

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <vector>


namespace snapnoise
{
    /** Rauschquellen, alle prozedural erzeugt (keine Samples). */
    enum class Noise
    {
        cassette1, cassette2, reel1, reel2, vinyl1, vinyl2, shellac,
        hum50, hum60, tubeAmp, amRadio, shortwave, roomTone, count
    };

    juce::StringArray noiseNames();

    /** Zustandsvariablen-Filter (TPT/SVF), stabil bei moduliertem Cutoff. */
    struct Svf
    {
        float a1 = 1, a2 = 0, a3 = 0, k = 1.414f, ic1 = 0, ic2 = 0;
        void set (float fc, float sr, float q) noexcept;
        void reset() noexcept { ic1 = ic2 = 0; }
        inline void tick (float x, float& lp, float& bp, float& hp) noexcept
        {
            const float v3 = x - ic2;
            const float v1 = a1 * ic1 + a2 * v3;
            const float v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1;
            ic2 = 2.0f * v2 - ic2;
            lp = v2; bp = v1; hp = x - k * v1 - v2;
        }
        inline float lp (float x) noexcept { float l, b, h; tick (x, l, b, h); return l; }
        inline float hp (float x) noexcept { float l, b, h; tick (x, l, b, h); return h; }
        inline float bp (float x) noexcept { float l, b, h; tick (x, l, b, h); return b; }
    };

    struct OnePole
    {
        float a = 0, z = 0;
        void set (float fc, float sr) noexcept { a = std::exp (-juce::MathConstants<float>::twoPi * fc / sr); }
        inline float lp (float x) noexcept { z = x + a * (z - x); return z; }
        inline float hp (float x) noexcept { return x - lp (x); }
    };

    /** Langsamer Zufallsverlauf: weich (Kosinus) zwischen Zufallszielen in -1..1. */
    struct Walk
    {
        float from = 0, to = 0, pos = 1, step = 0;
    };

    /** Prozeduraler Rauschgenerator, Stereo. Jede Quelle ist auf ca. -20 dBFS RMS normiert. */
    class NoiseGen
    {
    public:
        void prepare (double sampleRate);
        void reset();
        void setType (Noise t) noexcept { type = t; }
        void next (float& l, float& r) noexcept;

    private:
        float raw (int ch) noexcept;
        float white (int ch) noexcept;
        float pink (int ch) noexcept;
        float crackle (int ch, float perSecond, float popsPerSecond) noexcept;
        float monoRandom() noexcept;
        float walk (int idx, float minPeriod, float maxPeriod) noexcept;

        Noise type = Noise::cassette1;
        float sr = 44100.0f;
        std::array<float, (size_t) Noise::count> norm {};

        struct Channel
        {
            uint32_t seed = 1;
            float p0 = 0, p1 = 0, p2 = 0, brown = 0;
            Svf f1, f2, f3, crackleBp, popBp;
            OnePole o1, o2;
            float crackleEnv = 0;
        };
        std::array<Channel, 2> ch;

        // gemeinsam für beide Kanäle (Brummen, langsame Modulation)
        double humPhase = 0.0, whistlePhase = 0.0;
        std::array<Walk, 4> walks;
        float shared[4] {};
        uint32_t monoSeed = 0x9e3779b9u;
    };
}

