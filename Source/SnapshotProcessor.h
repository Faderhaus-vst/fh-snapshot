#pragma once

#include "PbPlugin.h"
#include "SnapshotDsp.h"

/** FH Snapshot: Retro-Farbe im Stil alter Urlaubsfotos. Kit-Prozessor (Bypass, Speichern, Busse) mit eigener
    Oberfläche und Presets ("Rollen"). */
class SnapshotProcessor : public pb::Processor
{
public:
    SnapshotProcessor();

    static pb::Layout createLayout();

    /** Präfix der Parameter-IDs je Modul ("dust", "sway" ...). */
    static const char* modulePrefix (int module);
    static juce::String moduleId (int module, const char* suffix) { return juce::String (modulePrefix (module)) + suffix; }

    juce::StringArray getEditorParameters() const override;
    juce::Point<int> getEditorSize() const override { return { 1120, 735 }; }
    juce::AudioProcessorEditor* createEditor() override;
    double getTailLengthSeconds() const override { return 4.0; }
    juce::Colour getPluginColour() const override { return juce::Colour (0xffe0672f); }

    void prepareDsp (double sampleRate, int maxBlockSize, int numChannels) override;
    void resetDsp() override { dsp.reset(); }
    void processDsp (juce::AudioBuffer<float>&) override;

    // Werks-Presets ("Rollen")
    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;

    /** Für die Oberfläche: aktuelle Menge je Modul inkl. Jahrgang und Flimmern. */
    float shownAmount (int module) const noexcept { return dsp.shownAmount (module); }

    /** A/B-Vergleich: aktuelle Einstellung in den Platz des aktiven Slots legen und den anderen laden. */
    void switchAB (int slot);
    int getABSlot() const noexcept { return abSlot; }

private:
    SnapshotDsp dsp;
    int currentProgram = 0;
    int abSlot = 0;
    std::array<juce::ValueTree, 2> abStates;
};
