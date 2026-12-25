#pragma once

// Oberfläche von FH Snapshot: Urlaubsfotos aus den 70ern. Sechs Module als Fotoabzüge mit Washi-Tape,
// Echo als Filmstreifen, unten die Ablage mit dem Jahrgang-Zählwerk. Zwei Ansichten: Sonne (hell) und Abend (dunkel).
// Gezeichnet in Entwurfskoordinaten 1280 x 840 (Design-Handoff "FH Snapshot – Entwurf"), skaliert auf die Fenstergröße.

#include "SnapshotProcessor.h"

namespace snapui
{
    struct Palette
    {
        juce::Colour bg, line, paper, ink, soft, label, dim, acc, mus, teal, pink, tape1, tape2, tray, trayEdge, tile, tileText,
                     track;
        static const Palette& get (bool dusk);
        juce::Colour module (int m) const;
    };

    struct Fonts
    {
        juce::Typeface::Ptr handFace, logoFace, sansFace;
        static const Fonts& get();
        static juce::Font hand (float h)  { return juce::Font (juce::FontOptions (get().handFace).withHeight (h)); }
        static juce::Font logo (float h)  { return juce::Font (juce::FontOptions (get().logoFace).withHeight (h)); }
        static juce::Font sans (float h)  { return juce::Font (juce::FontOptions (get().sansFace).withHeight (h)); }
    };

    /** Alles, was die Ansicht (hell/dunkel) kennt. */
    class Themed
    {
    public:
        virtual ~Themed() = default;
        bool dusk = false;
        const Palette& pal() const { return Palette::get (dusk); }
    };

    //==============================================================================
    /** Waagrechter Regler mit eigener Zeichnung (Menge, Feinschliff-Streifen, Flimmern, Echo, Jahrgang). */
    class Strip : public juce::Slider, public Themed
    {
    public:
        enum class Look { amount, steps, thin, year };
        Strip (juce::RangedAudioParameter&, Look, int module = 0, juce::String labelKey = {});
        void paint (juce::Graphics&) override;
        juce::Colour colour;
        juce::String labelKey;

    private:
        Look look;
        juce::SliderParameterAttachment attachment;
    };

    /** Drehregler der Ablage. */
    class Knob : public juce::Slider, public Themed
    {
    public:
        Knob (juce::RangedAudioParameter&, juce::String labelKey, bool big, juce::Colour);
        void paint (juce::Graphics&) override;
        void setValueText (std::function<juce::String (double)> f) { valueText = std::move (f); }

    private:
        juce::RangedAudioParameter& parameter;
        juce::String labelKey;
        bool big;
        juce::Colour colour;
        std::function<juce::String (double)> valueText;
        juce::SliderParameterAttachment attachment;
    };

    /** Kleiner Schiebeschalter mit Beschriftung. */
    class Switch : public juce::Button, public Themed
    {
    public:
        Switch (juce::RangedAudioParameter&, juce::String onKey, juce::String offKey, juce::Colour);
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
        bool onPaper = true;
        bool inkText = false;   // Beschriftung dunkel, obwohl ohne Pille (auf den Karten)
        bool stacked = false;   // Schalter oben, Beschriftung darunter (schmale Plätze)

    private:
        juce::String onKey, offKey;
        juce::Colour colour;
        juce::ButtonParameterAttachment attachment;
    };

    /** Auswahl ‹ Wert › (Klick links/rechts). */
    class Stepper : public juce::Component, public Themed
    {
    public:
        Stepper (juce::RangedAudioParameter&, juce::Colour);
        void paint (juce::Graphics&) override;
        void mouseUp (const juce::MouseEvent&) override;
        bool onPaper = true;

    private:
        juce::RangedAudioParameter& parameter;
        juce::Colour colour;
        juce::ParameterAttachment attachment;
        int index = 0;
    };

    /** Bereich: zwei Griffe (lo, hi) auf einer Bahn. */
    class RangeBar : public juce::Component, public Themed
    {
    public:
        RangeBar (juce::RangedAudioParameter& lo, juce::RangedAudioParameter& hi, juce::Colour);
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;

    private:
        float toX (float v) const;
        float fromX (float x) const;
        juce::RangedAudioParameter &lo, &hi;
        juce::Colour colour;
        juce::ParameterAttachment loAtt, hiAtt;
        float loV = 0.0f, hiV = 1.0f;
        int dragging = -1;
    };

    /** Textknopf (Kopfzeile). */
    class Pill : public juce::Button, public Themed
    {
    public:
        enum class Style { paper, filled, outline };
        Pill (juce::String textKey, Style, juce::Colour fill = {});
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
        juce::String textKey;
        Style style;
        juce::Colour fill;
        bool selected = false;
    };

    //==============================================================================
    /** Ein Modul als Fotoabzug. */
    class Card : public juce::Component, public Themed
    {
    public:
        Card (SnapshotProcessor&, int module);
        void paint (juce::Graphics&) override;
        void resized() override;
        void setTheme (bool dusk);
        void setShownAmount (float a);
        int paperHeight() const;

    private:
        void paintImage (juce::Graphics&, juce::Rectangle<float>, float amount) const;
        SnapshotProcessor& proc;
        int module;
        float shown = 0.0f;
        Switch onSwitch;
        Stepper type;
        Strip amount;
        std::vector<std::unique_ptr<Strip>> fine;
        RangeBar range;
        Switch cut;
        Strip flicker;
    };
}

//==============================================================================
class SnapshotEditor : public juce::AudioProcessorEditor,
                       private juce::Timer,
                       private pb::i18n::Listener,
                       private juce::ValueTree::Listener
{
public:
    explicit SnapshotEditor (SnapshotProcessor&);
    ~SnapshotEditor() override;

    void paint (juce::Graphics&) override {}
    void resized() override;

    /** Fläche in Entwurfskoordinaten (1280 x 840). */
    class Board : public juce::Component
    {
    public:
        explicit Board (SnapshotEditor& e) : editor (e) {}
        void paint (juce::Graphics&) override;
        SnapshotEditor& editor;
    };

private:
    friend class Board;
    void timerCallback() override;
    void languageChanged() override { board.repaint(); for (auto* c : board.getChildren()) c->repaint(); }
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { applyTheme(); }
    void applyTheme();
    void stepPreset (int delta);
    void showAlbum();
    float value (const juce::String& id) const;
    bool dusk() const;

    SnapshotProcessor& proc;
    Board board { *this };

    snapui::Pill prev { "<", snapui::Pill::Style::paper }, next { ">", snapui::Pill::Style::paper };
    snapui::Pill album { "ui.album", snapui::Pill::Style::paper };
    snapui::Pill surprise { "ui.surprise", snapui::Pill::Style::filled };
    snapui::Pill slotA { "A", snapui::Pill::Style::outline }, slotB { "B", snapui::Pill::Style::outline };
    snapui::Pill theme { "ui.sun", snapui::Pill::Style::outline };
    snapui::Pill bypass { "ui.bypass", snapui::Pill::Style::outline };

    std::vector<std::unique_ptr<snapui::Card>> cards;

    snapui::Switch echoOn;
    snapui::Stepper echoTime;
    snapui::Strip echoFb, echoColour, echoMix;
    snapui::Switch echoPing;

    snapui::Knob input, lowCut, highCut, tone, glue, clip, width, mix, output;
    snapui::Switch match;
    snapui::Strip year;

    juce::ParameterAttachment bypassAtt;
    juce::String shownPreset;
    float shownFb = -1.0f, shownYear = -1.0f;
    juce::TooltipWindow tooltips { this, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SnapshotEditor)
};
