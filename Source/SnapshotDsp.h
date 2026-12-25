#pragma once

#include "SnapshotNoise.h"

/** DSP von FH Snapshot (Retro-Farbe) - ohne JUCE-Processor, damit der Test ihn direkt messen kann.

    Kette (Latenz 0):
      Input -> Dust (vor, Anteil 1 - Post) -> Sway -> Warmth -> Crunch -> Glow -> Fade -> Dust (nach, Anteil Post)
      -> Double Exposure (Echo, Färbung im Rückweg) -> Low/High Cut -> Ton -> Glue -> Clip -> Breite
      -> Loudness-Match -> Mix (gegen den unbearbeiteten Eingang) -> Output

    Jahrgang skaliert die Menge aller Module und des Echos (0 = heute, trocken; 1 = 1950, volle Menge).
    Jedes Modul hat An/Aus, Menge, Typ, drei Feinregler, einen Bereich (Focus: nur dieser Bereich wird bearbeitet,
    der Rest bleibt; Cut: nur der Bereich bleibt) und Flimmern (langsame, zufällige Schwankung der Menge).
*/
class SnapshotDsp
{
public:
    enum Module { dust, sway, warmth, crunch, glow, fade, numModules };

    struct ModuleSettings
    {
        bool on = true;
        float amount = 0.0f;           // 0..1
        int type = 0;
        float p1 = 0.5f, p2 = 0.5f, p3 = 0.5f;
        float lo = 0.0f, hi = 1.0f;    // Bereich, 0..1 auf der Log-Skala 20 Hz .. 20 kHz
        bool cut = false;              // false = Focus, true = Cut
        float flicker = 0.0f;          // 0..1
    };

    struct Settings
    {
        float year = 1.0f;                       // Jahrgang 0..1
        float inputDb = 0.0f;
        std::array<ModuleSettings, numModules> m;
        float dustPost = 0.0f;                   // 0 = Rauschen vor den Modulen, 1 = danach

        bool echoOn = false;
        int echoTime = 3;                        // Index in echoTimeNames()
        float echoFeedback = 0.4f, echoColour = 0.5f, echoMix = 0.25f;
        bool echoPing = false;

        float lowCutHz = 20.0f, highCutHz = 20000.0f;
        float tone = 0.0f;                       // -1 (dunkler) .. +1 (heller)
        float glue = 0.0f, clip = 0.0f;          // 0..1
        float width = 1.0f;                      // 0..2
        bool loudnessMatch = false;
        float mix = 1.0f;
        float outputDb = 0.0f;
        double bpm = 120.0;
    };

    static juce::StringArray echoTimeNames();      // "1/16" ... "1/2"
    static float echoTimeBeats (int index);        // Länge in Vierteln
    static float rangeToHz (float v)               { return 20.0f * std::pow (1000.0f, juce::jlimit (0.0f, 1.0f, v)); }

    // Kennwerte (auch für den Test)
    static constexpr float swayMaxWowMs = 6.0f, swayMaxFlutterMs = 0.6f, swayBaseMs = 8.0f;
    static constexpr float maxEchoSeconds = 2.5f;

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset();

    /** Verarbeitet den Block an Ort und Stelle. Einstellungen werden pro Block übernommen und geglättet. */
    void process (juce::AudioBuffer<float>&, const Settings&);

    /** Aktuelle Menge je Modul inkl. Jahrgang und Flimmern (für die Anzeige, 0..1). */
    float shownAmount (int module) const noexcept   { return shown[(size_t) module].load(); }

private:
    using Svf = snapnoise::Svf;
    using OnePole = snapnoise::OnePole;
    using Walk = snapnoise::Walk;
    using Lin = juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>;

    struct Band   // Bereich eines Moduls: Hochpass bei lo, Tiefpass bei hi
    {
        Svf hp, lp;
        bool active = false;
    };

    struct Channel
    {
        std::array<Band, numModules> band;
        // Sway
        std::vector<float> swayLine;
        // Warmth
        OnePole warmTone;
        // Crunch
        float holdValue = 0.0f, holdPhase = 1.0f;
        Svf crunchLp, phoneHp, phoneLp, glowHp;
        // Glow
        std::vector<float> preLine;
        // Fade
        Svf fadeLp;
        float codecHold = 0.0f;
        // Echo
        std::vector<float> echoLine;
        Svf echoLp, echoHp;
        // Master
        Svf lowCut, highCut;
        OnePole toneSplit;
        // Dust
        OnePole dustTone;
    };

    float random01() noexcept;
    float nextWalk (Walk&, float minPeriod, float maxPeriod) noexcept;
    float readLine (const std::vector<float>& line, int write, float delaySamples) const noexcept;
    void updateBands (const Settings&);

    double sampleRate = 44100.0;
    float sr = 44100.0f;
    bool prepared = false, fresh = true;
    uint32_t seed = 0x1234567u;

    std::array<Channel, 2> chans;
    snapnoise::NoiseGen noise;
    int currentNoise = -1;
    juce::Reverb reverb;
    int currentGlowType = -1;

    std::array<Lin, numModules> amount;   // Menge inkl. Jahrgang
    std::array<Walk, numModules> flickerWalk;
    std::array<std::atomic<float>, numModules> shown {};
    Lin inGain, outGain, mixW, dustPostW, echoMixW, echoFb, glueW, clipW, widthW, toneW;
    Lin swayWow, swayFlutter, swayStereo, warmDrive, warmBias, warmMix, crunchRate, crunchBits, crunchSmooth,
        glowDecay, glowPre, glowWidth, fadeWear, fadeDrops, fadeBlur, dustTone, dustFollow, dustDuck, echoTimeS;

    int swayWrite = 0, preWrite = 0, echoWrite = 0;
    double wowPhase = 0.0, flutterPhase = 0.0;
    Walk wowWalk, flutterWalk, wearWalk;
    float env = 0.0f, dustEnv = 0.0f;
    float dropGain = 1.0f, dropTarget = 1.0f;
    int dropRemaining = 0;
    float compGain = 1.0f, compEnv = 0.0f;
    float matchIn = 0.0f, matchOut = 0.0f, matchGain = 1.0f;
    std::vector<float> glowL, glowR;
    juce::AudioBuffer<float> dry;
};
