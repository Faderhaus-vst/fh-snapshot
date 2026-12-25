#include "SnapshotProcessor.h"
#include "SnapshotEditor.h"

using namespace juce;

namespace
{
    String hzText (float hz)
    {
        if (hz >= 1000.0f) return String (hz / 1000.0f, hz >= 10000.0f ? 1 : 2) + " kHz";
        return String (roundToInt (hz)) + " Hz";
    }

    struct Preset
    {
        const char* name;
        std::vector<std::pair<const char*, float>> values;   // Werte wie im Parameter (0..1 bei Prozent, Index bei Auswahl)
    };

    const std::vector<Preset>& snapshotPresets()
    {
        static const std::vector<Preset> list {
            { "Init", {} },
            { "Summer '77", { { "dustAmt", 0.45f }, { "dustType", 1 }, { "swayAmt", 0.4f }, { "swayP1", 0.5f },
                              { "warmAmt", 0.5f }, { "warmType", 1 }, { "fadeAmt", 0.3f }, { "fadeP3", 0.4f },
                              { "glowAmt", 0.15f }, { "tone", -0.25f }, { "glue", 0.25f } } },
            { "Basement Tape", { { "dustAmt", 0.55f }, { "dustType", 2 }, { "swayAmt", 0.55f }, { "swayType", 1 },
                                 { "warmAmt", 0.6f }, { "warmType", 1 }, { "fadeAmt", 0.55f }, { "fadeP2", 0.35f },
                                 { "fadeP3", 0.55f }, { "highCut", 9000.0f } } },
            { "Dusty Keys", { { "dustAmt", 0.5f }, { "dustType", 4 }, { "dustP2", 0.6f }, { "swayAmt", 0.35f },
                              { "swayP3", 0.6f }, { "warmAmt", 0.35f }, { "glowAmt", 0.25f }, { "glowType", 1 } } },
            { "Lo-Fi Drums", { { "dustAmt", 0.4f }, { "dustType", 5 }, { "dustP2", 1.0f }, { "warmAmt", 0.6f },
                               { "warmType", 2 }, { "warmLo", 0.35f }, { "crunchAmt", 0.5f }, { "crunchP1", 0.45f },
                               { "crunchP2", 0.5f }, { "glue", 0.5f }, { "clip", 0.4f }, { "lowCut", 40.0f } } },
            { "Old Radio", { { "dustAmt", 0.45f }, { "dustType", 10 }, { "crunchAmt", 0.7f }, { "crunchType", 2 },
                             { "warmAmt", 0.5f }, { "fadeAmt", 0.35f }, { "fadeType", 1 }, { "width", 0.0f } } },
            { "Wobbly Cassette", { { "dustAmt", 0.35f }, { "dustType", 1 }, { "swayAmt", 0.8f }, { "swayType", 1 },
                                   { "swayP2", 0.5f }, { "fadeAmt", 0.45f }, { "fadeP1", 0.7f }, { "fadeP2", 0.2f } } },
            { "Warm Vocal", { { "warmAmt", 0.4f }, { "warmType", 0 }, { "warmP3", 0.6f }, { "glowAmt", 0.25f },
                              { "glowType", 1 }, { "glowP2", 0.3f }, { "glue", 0.35f }, { "tone", -0.15f } } },
            { "Crushed Sampler", { { "crunchAmt", 0.8f }, { "crunchType", 1 }, { "crunchP1", 0.6f }, { "crunchP2", 0.7f },
                                   { "warmAmt", 0.3f }, { "warmType", 3 }, { "dustAmt", 0.2f } } },
            { "Spring Dream", { { "glowAmt", 0.7f }, { "glowType", 0 }, { "glowP1", 0.75f }, { "swayAmt", 0.45f },
                                { "swayType", 3 }, { "echoOn", 1 }, { "echoTime", 4 }, { "echoFb", 0.45f }, { "echoMix", 0.3f } } },
            { "Faded Postcard", { { "fadeAmt", 0.7f }, { "fadeP1", 0.6f }, { "fadeP3", 0.7f }, { "dustAmt", 0.3f },
                                  { "dustType", 6 }, { "tone", -0.4f }, { "highCut", 7000.0f } } },
            { "Telephone Call", { { "crunchAmt", 1.0f }, { "crunchType", 2 }, { "fadeAmt", 0.4f }, { "fadeType", 1 },
                                  { "fadeP2", 0.3f }, { "width", 0.0f } } },
            { "Double Exposure", { { "echoOn", 1 }, { "echoTime", 2 }, { "echoFb", 0.6f }, { "echoColour", 0.7f },
                                   { "echoMix", 0.4f }, { "echoPing", 1 }, { "swayAmt", 0.3f }, { "dustAmt", 0.2f } } },
        };
        return list;
    }

    // Typen je Modul (Schlüssel im Wörterbuch); Dust nutzt die Rauschquellen aus Heirloom
    StringArray typeKeys (int module)
    {
        switch (module)
        {
            case SnapshotDsp::dust:   return snapnoise::noiseNames();
            case SnapshotDsp::sway:   return { "type.sway.cosy", "type.sway.worn", "type.sway.turntable", "type.sway.chorus" };
            case SnapshotDsp::warmth: return { "type.warm.tube", "type.warm.tape", "type.warm.transistor", "type.warm.fuzz" };
            case SnapshotDsp::crunch: return { "type.crunch.sampler", "type.crunch.bit8", "type.crunch.phone" };
            case SnapshotDsp::glow:   return { "type.glow.spring", "type.glow.plate", "type.glow.room" };
            case SnapshotDsp::fade:   return { "type.fade.tape", "type.fade.codec" };
            default: break;
        }
        return {};
    }

    std::unique_ptr<AudioParameterFloat> rangeParam (const String& id, float def)
    {
        return std::make_unique<pb::Translated<AudioParameterFloat>> (
            ParameterID { id, 1 }, "param." + id, NormalisableRange<float> (0.0f, 1.0f), def,
            AudioParameterFloatAttributes()
                .withStringFromValueFunction ([] (float v, int) { return hzText (SnapshotDsp::rangeToHz (v)); }));
    }
}

const char* SnapshotProcessor::modulePrefix (int module)
{
    static const char* names[] { "dust", "sway", "warm", "crunch", "glow", "fade" };
    return names[jlimit (0, 5, module)];
}

SnapshotProcessor::SnapshotProcessor() : pb::Processor (createLayout())
{
    params.state.setProperty ("dusk", false, nullptr);
}

pb::Layout SnapshotProcessor::createLayout()
{
    pb::Layout layout;
    layout.add (pb::percentParam ("year", "param.year", 1.0f));
    layout.add (pb::dbParam ("input", "param.input", -12.0f, 12.0f, 0.0f));

    for (int m = 0; m < SnapshotDsp::numModules; ++m)
    {
        auto id = [m] (const char* s) { return moduleId (m, s); };
        layout.add (pb::boolParam (id ("On"), "param." + id ("On"), true));
        layout.add (pb::percentParam (id ("Amt"), "param." + id ("Amt"), 0.0f));
        layout.add (pb::choiceParam (id ("Type"), "param." + id ("Type"), typeKeys (m), 0));
        const float d3 = m == SnapshotDsp::warmth ? 1.0f : (m == SnapshotDsp::sway ? 0.0f : 0.5f);
        layout.add (pb::percentParam (id ("P1"), "param." + id ("P1"), 0.5f));
        layout.add (pb::percentParam (id ("P2"), "param." + id ("P2"), m == SnapshotDsp::dust ? 0.0f : 0.3f));
        layout.add (pb::percentParam (id ("P3"), "param." + id ("P3"), m == SnapshotDsp::dust ? 0.0f : d3));
        layout.add (rangeParam (id ("Lo"), 0.0f));
        layout.add (rangeParam (id ("Hi"), 1.0f));
        layout.add (pb::boolParam (id ("Cut"), "param." + id ("Cut"), false));
        layout.add (pb::percentParam (id ("Flick"), "param." + id ("Flick"), 0.0f));
    }
    layout.add (pb::percentParam ("dustPost", "param.dustPost", 0.0f));

    layout.add (pb::boolParam ("echoOn", "param.echoOn", false));
    layout.add (pb::choiceParam ("echoTime", "param.echoTime", SnapshotDsp::echoTimeNames(), 3));
    layout.add (pb::percentParam ("echoFb", "param.echoFb", 0.4f));
    layout.add (pb::percentParam ("echoColour", "param.echoColour", 0.5f));
    layout.add (pb::percentParam ("echoMix", "param.echoMix", 0.25f));
    layout.add (pb::boolParam ("echoPing", "param.echoPing", false));

    layout.add (pb::hzParam ("lowCut", "param.lowCut", 20.0f, 1000.0f, 20.0f));
    layout.add (pb::hzParam ("highCut", "param.highCut", 1000.0f, 20000.0f, 20000.0f));
    layout.add (pb::floatParam ("tone", "param.tone", -1.0f, 1.0f, 0.0f, {}, 0.0f, 2));
    layout.add (pb::percentParam ("glue", "param.glue", 0.0f));
    layout.add (pb::percentParam ("clip", "param.clip", 0.0f));
    layout.add (pb::floatParam ("width", "param.width", 0.0f, 2.0f, 1.0f, {}, 0.0f, 2));
    layout.add (pb::boolParam ("match", "param.match", false));
    layout.add (pb::percentParam ("mix", "param.mix", 1.0f));
    layout.add (pb::dbParam ("output", "param.output", -24.0f, 12.0f, 0.0f));
    return layout;
}

StringArray SnapshotProcessor::getEditorParameters() const
{
    return { "year", "input", "mix", "output" };
}

AudioProcessorEditor* SnapshotProcessor::createEditor() { return new SnapshotEditor (*this); }

void SnapshotProcessor::prepareDsp (double newSampleRate, int maxBlockSize, int numChannels)
{
    dsp.prepare (newSampleRate, maxBlockSize, numChannels);
}

void SnapshotProcessor::processDsp (AudioBuffer<float>& buffer)
{
    SnapshotDsp::Settings s;
    s.year = param ("year");
    s.inputDb = param ("input");
    for (int m = 0; m < SnapshotDsp::numModules; ++m)
    {
        auto& ms = s.m[(size_t) m];
        ms.on = param (moduleId (m, "On")) > 0.5f;
        ms.amount = param (moduleId (m, "Amt"));
        ms.type = roundToInt (param (moduleId (m, "Type")));
        ms.p1 = param (moduleId (m, "P1"));
        ms.p2 = param (moduleId (m, "P2"));
        ms.p3 = param (moduleId (m, "P3"));
        ms.lo = param (moduleId (m, "Lo"));
        ms.hi = param (moduleId (m, "Hi"));
        ms.cut = param (moduleId (m, "Cut")) > 0.5f;
        ms.flicker = param (moduleId (m, "Flick"));
    }
    s.dustPost = param ("dustPost");
    s.echoOn = param ("echoOn") > 0.5f;
    s.echoTime = roundToInt (param ("echoTime"));
    s.echoFeedback = param ("echoFb");
    s.echoColour = param ("echoColour");
    s.echoMix = param ("echoMix");
    s.echoPing = param ("echoPing") > 0.5f;
    s.lowCutHz = param ("lowCut");
    s.highCutHz = param ("highCut");
    s.tone = param ("tone");
    s.glue = param ("glue");
    s.clip = param ("clip");
    s.width = param ("width");
    s.loudnessMatch = param ("match") > 0.5f;
    s.mix = param ("mix");
    s.outputDb = param ("output");

    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto bpm = pos->getBpm())
                s.bpm = *bpm;

    dsp.process (buffer, s);
}

int SnapshotProcessor::getNumPrograms() { return (int) snapshotPresets().size(); }

const String SnapshotProcessor::getProgramName (int index)
{
    return isPositiveAndBelow (index, (int) snapshotPresets().size()) ? String (snapshotPresets()[(size_t) index].name) : String();
}

void SnapshotProcessor::setCurrentProgram (int index)
{
    if (! isPositiveAndBelow (index, (int) snapshotPresets().size())) return;
    currentProgram = index;

    // erst alles auf Standard, dann die Werte des Presets
    for (auto* p : getParameters())
        if (auto* r = dynamic_cast<RangedAudioParameter*> (p))
            if (r->getParameterID() != "bypass" && r->getParameterID() != "mix" && r->getParameterID() != "output")
                r->setValueNotifyingHost (r->getDefaultValue());

    for (auto& [id, value] : snapshotPresets()[(size_t) index].values)
        if (auto* r = params.getParameter (id))
            r->setValueNotifyingHost (r->convertTo0to1 (value));
}

void SnapshotProcessor::switchAB (int slot)
{
    slot = jlimit (0, 1, slot);
    if (slot == abSlot) return;
    abStates[(size_t) abSlot] = params.copyState();
    abSlot = slot;
    if (abStates[(size_t) slot].isValid())
    {
        // nur Parameterwerte übernehmen, Ansicht (hell/dunkel) bleibt
        const auto dusk = params.state.getProperty ("dusk");
        params.replaceState (abStates[(size_t) slot].createCopy());
        params.state.setProperty ("dusk", dusk, nullptr);
    }
}

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SnapshotProcessor(); }
