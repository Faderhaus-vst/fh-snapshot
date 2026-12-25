// Messprogramm für FH Snapshot - läuft im Release-CI, Release nur wenn alles grün ist.
#include "SnapshotDsp.h"
#include "PbTest.h"

namespace
{
    constexpr double sr = 48000.0;
    using S = SnapshotDsp::Settings;

    /** Alles aus, Module mit Menge 0: Ausgang = Eingang. */
    S neutral()
    {
        S s;
        for (auto& m : s.m) { m.on = true; m.amount = 0.0f; }
        return s;
    }

    pbtest::Buffer run (const S& s, pbtest::Buffer x, int block = 512)
    {
        SnapshotDsp dsp;
        dsp.prepare (sr, block, 2);
        for (int start = 0; start < x.getNumSamples(); start += block)
        {
            const int len = juce::jmin (block, x.getNumSamples() - start);
            juce::AudioBuffer<float> view (x.getArrayOfWritePointers(), 2, start, len);
            dsp.process (view, s);
        }
        return x;
    }

    float diffDb (const pbtest::Buffer& a, const pbtest::Buffer& b)
    {
        float m = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < a.getNumSamples(); ++i)
                m = juce::jmax (m, std::abs (a.getSample (ch, i) - b.getSample (ch, i)));
        return pbtest::toDb (m);
    }
}

int main()
{
    pbtest::Report r ("FH Snapshot");

    // 1. Neutral: Ausgang = Eingang
    {
        const auto in = pbtest::sine (440.0, 1.0, sr, 0.5f);
        const auto out = run (neutral(), in);
        r.check (diffDb (in, out) < -100.0f, "neutral (alle Mengen 0): Ausgang = Eingang (" + juce::String (diffDb (in, out), 1) + " dB Abweichung)");
    }

    // 2. Jahrgang 0 = trocken, auch wenn alle Module voll aufgedreht sind
    {
        auto s = neutral();
        for (auto& m : s.m) m.amount = 1.0f;
        s.year = 0.0f;
        const auto in = pbtest::sine (440.0, 1.0, sr, 0.5f);
        const auto out = run (s, in);
        r.check (diffDb (in, out) < -90.0f, "Jahrgang heute: trocken trotz voller Module (" + juce::String (diffDb (in, out), 1) + " dB)");
    }

    // 3. Stille bleibt still, solange Dust aus ist (alle anderen Module voll)
    {
        auto s = neutral();
        for (auto& m : s.m) m.amount = 1.0f;
        s.m[SnapshotDsp::dust].on = false;
        const auto out = run (s, pbtest::silence (1.0, sr));
        r.check (pbtest::peak (out) < 1.0e-6f, "Stille bleibt still (Dust aus)");
    }

    // 4. Dust fügt Rauschen hinzu, und Folgen = 100 % hält es bei Stille fast still
    {
        auto s = neutral();
        s.m[SnapshotDsp::dust].amount = 1.0f;
        s.m[SnapshotDsp::dust].p2 = 0.0f;
        s.m[SnapshotDsp::dust].p3 = 0.0f;
        const auto out = run (s, pbtest::silence (1.0, sr));
        const float lvl = pbtest::rmsDb (out, (int) sr / 2);
        r.check (lvl > -40.0f && lvl < -6.0f, "Dust 100 %: Rauschen hörbar (" + juce::String (lvl, 1) + " dBFS RMS)");

        s.m[SnapshotDsp::dust].p2 = 1.0f;
        const auto quiet = run (s, pbtest::silence (1.0, sr));
        r.check (pbtest::rmsDb (quiet, (int) sr / 2) < -80.0f, "Dust mit Folgen 100 %: bei Stille kein Rauschen");
    }

    // 5. Sway verändert die Tonhöhe hörbar, aber nur leicht (kein Aussetzer)
    {
        auto s = neutral();
        s.m[SnapshotDsp::sway].amount = 1.0f;
        s.m[SnapshotDsp::sway].p1 = 1.0f;
        const auto in = pbtest::sine (1000.0, 2.0, sr, 0.5f);
        const auto out = run (s, in);
        const float d = diffDb (in, out);
        const float lvl = pbtest::rmsDb (out, (int) sr);
        r.check (d > -30.0f && lvl > -10.0f, "Sway: Signal schwankt (" + juce::String (d, 1) + " dB Abweichung), Pegel bleibt ("
                                              + juce::String (lvl, 1) + " dBFS)");
    }

    // 6. Warmth erzeugt Obertöne
    {
        auto s = neutral();
        s.m[SnapshotDsp::warmth].amount = 1.0f;
        s.m[SnapshotDsp::warmth].p1 = 0.8f;
        s.m[SnapshotDsp::warmth].p3 = 1.0f;
        const auto out = run (s, pbtest::sine (200.0, 1.0, sr, 0.5f));
        const float h3 = pbtest::toDb (pbtest::magnitudeAt (out, 600.0, sr, 0, (int) sr / 2));
        const float h1 = pbtest::toDb (pbtest::magnitudeAt (out, 200.0, sr, 0, (int) sr / 2));
        r.check (h3 - h1 > -40.0f, "Warmth: 3. Oberton deutlich (" + juce::String (h3 - h1, 1) + " dB unter dem Grundton)");
    }

    // 7. Crunch: niedrige Sample-Rate nimmt Höhen weg
    {
        auto s = neutral();
        s.m[SnapshotDsp::crunch].amount = 1.0f;
        s.m[SnapshotDsp::crunch].p1 = 1.0f;
        s.m[SnapshotDsp::crunch].p3 = 1.0f;
        const auto out = run (s, pbtest::sine (8000.0, 1.0, sr, 0.5f));
        const float lvl = pbtest::toDb (pbtest::magnitudeAt (out, 8000.0, sr, 0, (int) sr / 2));
        r.check (lvl < -20.0f, "Crunch voll: 8 kHz stark gedämpft (" + juce::String (lvl, 1) + " dB)");
    }

    // 8. Glow: Hallfahne nach einem Impuls
    {
        auto s = neutral();
        s.m[SnapshotDsp::glow].amount = 1.0f;
        s.m[SnapshotDsp::glow].p2 = 0.0f;
        auto x = pbtest::impulse ((int) sr, 100);
        const auto out = run (s, x);
        const float tail = pbtest::rmsDb (out, (int) (0.2 * sr), (int) (0.3 * sr));
        r.check (tail > -70.0f, "Glow: Hallfahne nach 200 ms (" + juce::String (tail, 1) + " dBFS)");
    }

    // 9. Fade: Aussetzer senken den Pegel stellenweise
    {
        auto s = neutral();
        s.m[SnapshotDsp::fade].amount = 1.0f;
        s.m[SnapshotDsp::fade].p2 = 1.0f;
        s.m[SnapshotDsp::fade].p3 = 0.0f;
        const auto out = run (s, pbtest::sine (500.0, 3.0, sr, 0.5f));
        float minBlock = 1.0f;
        for (int start = (int) sr / 4; start + 480 < out.getNumSamples(); start += 480)
            minBlock = juce::jmin (minBlock, pbtest::rms (out, start, 480));
        r.check (pbtest::toDb (minBlock) < -15.0f, "Fade: Aussetzer vorhanden (tiefster Pegel " + juce::String (pbtest::toDb (minBlock), 1) + " dBFS)");
    }

    // 10. Echo: Wiederholung nach einer Viertel bei 120 BPM (500 ms)
    {
        auto s = neutral();
        s.echoOn = true;
        s.echoTime = 3;
        s.echoMix = 1.0f;
        s.echoFeedback = 0.3f;
        s.bpm = 120.0;
        auto x = pbtest::impulse ((int) sr, 1000);
        auto out = run (s, x);
        juce::AudioBuffer<float> later (out.getArrayOfWritePointers(), 2, 1000 + 1000, out.getNumSamples() - 2000);
        const int at = pbtest::indexOfPeak (later) + 2000;
        r.check (std::abs (at - (1000 + 24000)) < 30, "Echo 1/4 bei 120 BPM: Wiederholung nach " + juce::String ((at - 1000) / 48.0, 1) + " ms");
    }

    // 11. Master: Output +6 dB, Mix 0 = trocken
    {
        auto s = neutral();
        s.outputDb = 6.0f;
        const auto out = run (s, pbtest::sine (1000.0, 0.5, sr, 0.25f));
        r.check (pbtest::near (pbtest::peakDb (out, (int) sr / 4), pbtest::toDb (0.5f), 0.1f), "Output +6 dB");

        auto t = neutral();
        for (auto& m : t.m) m.amount = 1.0f;
        t.m[SnapshotDsp::dust].on = false;
        t.mix = 0.0f;
        const auto in = pbtest::sine (440.0, 1.0, sr, 0.5f);
        const auto o2 = run (t, in);
        r.check (diffDb (in, o2) < -90.0f, "Mix 0 %: trocken");
    }

    // 12. Alles voll, lautes Rauschen: keine ungültigen Werte, kein Überlaufen
    {
        auto s = neutral();
        for (auto& m : s.m) { m.amount = 1.0f; m.p1 = m.p2 = m.p3 = 1.0f; m.flicker = 1.0f; m.lo = 0.2f; m.hi = 0.8f; }
        s.echoOn = true; s.echoFeedback = 0.95f; s.echoMix = 1.0f; s.echoPing = true;
        s.glue = 1.0f; s.clip = 1.0f; s.width = 2.0f; s.tone = 1.0f; s.lowCutHz = 200.0f; s.highCutHz = 5000.0f;
        s.loudnessMatch = true; s.inputDb = 12.0f;
        for (int type = 0; type < 4; ++type)
        {
            for (auto& m : s.m) m.type = type;
            s.m[SnapshotDsp::dust].type = type * 3;
            const auto out = run (s, pbtest::noise (2.0, sr, 1.0f));
            r.check (pbtest::allFinite (out) && pbtest::peak (out) < 16.0f,
                     "Typ " + juce::String (type) + " voll: keine ungültigen Werte, Spitze " + juce::String (pbtest::peakDb (out), 1) + " dBFS");
        }
    }

    // 13. Keine Knackser, wenn die Menge springt (geglättet)
    {
        SnapshotDsp dsp;
        dsp.prepare (sr, 256, 2);
        auto s = neutral();
        auto x = pbtest::sine (100.0, 1.0, sr, 0.3f);
        for (int start = 0; start < x.getNumSamples(); start += 256)
        {
            s.m[SnapshotDsp::warmth].amount = (start / 256) % 20 < 10 ? 0.0f : 1.0f;
            juce::AudioBuffer<float> view (x.getArrayOfWritePointers(), 2, start, juce::jmin (256, x.getNumSamples() - start));
            dsp.process (view, s);
        }
        r.check (pbtest::maxStep (x) < 0.08f, "Menge springt: keine Knackser (größter Sprung " + juce::String (pbtest::maxStep (x), 3) + ")");
    }

    // 14. Mono (1 Kanal) läuft
    {
        SnapshotDsp dsp;
        dsp.prepare (sr, 512, 1);
        auto s = neutral();
        for (auto& m : s.m) m.amount = 0.6f;
        auto x = pbtest::sine (440.0, 0.5, sr, 0.5f, 1);
        dsp.process (x, s);
        r.check (pbtest::allFinite (x), "Mono: keine ungültigen Werte");
    }

    return r.finish();
}
