#include "SnapshotEditor.h"
#include "SnapshotData.h"

using namespace juce;
using namespace snapui;

namespace
{
    Colour hex (uint32 rgb) { return Colour (0xff000000 | rgb); }

    constexpr float boardW = 1280.0f, boardH = 840.0f;
    constexpr int cardW = 180;
    constexpr int trayTop = 722;
    const float cardRotation[] { -2.2f, 1.6f, -1.0f, 1.3f, -1.5f, 1.0f };
    const int cardDrop[] { 16, 26, 12, 24, 14, 22 };

    const char* fineKeys[6][3] {
        { "lab.dust.p1", "lab.dust.p2", "lab.dust.p3" },
        { "lab.sway.p1", "lab.sway.p2", "lab.sway.p3" },
        { "lab.warm.p1", "lab.warm.p2", "lab.warm.p3" },
        { "lab.crunch.p1", "lab.crunch.p2", "lab.crunch.p3" },
        { "lab.glow.p1", "lab.glow.p2", "lab.glow.p3" },
        { "lab.fade.p1", "lab.fade.p2", "lab.fade.p3" },
    };

    String upper (const String& key) { return pb::tr (key).toUpperCase(); }

    // Kontrast: Schrift und Bahnen auf dem Fotopapier (in beiden Ansichten hell)
    const Colour cardInk  { 0xff57443a };   // kleine Beschriftungen und Werte
    const Colour cardSoft { 0xff6b5545 };   // Zwischenüberschriften
    const Colour cardTrack { 0xffe6d5b7 };  // leere Bahnen
    const Colour cardCell { 0xffe0ceae };   // leere Stufen

    float luminance (Colour c)
    {
        const auto lin = [] (float v) { return v <= 0.04045f ? v / 12.92f : std::pow ((v + 0.055f) / 1.055f, 2.4f); };
        return 0.2126f * lin (c.getFloatRed()) + 0.7152f * lin (c.getFloatGreen()) + 0.0722f * lin (c.getFloatBlue());
    }

    float contrast (Colour a, Colour b)
    {
        const float la = luminance (a), lb = luminance (b);
        return (jmax (la, lb) + 0.05f) / (jmin (la, lb) + 0.05f);
    }

    /** Dunkelt eine Modulfarbe ab, bis sie auf dem Papier mindestens das Kontrastverhältnis erreicht. */
    Colour readable (Colour c, Colour bg, float minRatio = 3.0f)
    {
        for (int i = 0; i < 12 && contrast (c, bg) < minRatio; ++i)
            c = c.darker (0.12f);
        return c;
    }

    void drawTxt (Graphics& g, const String& s, Rectangle<float> r, Font f, Colour c, Justification j = Justification::centredLeft)
    {
        g.setColour (c);
        g.setFont (f);
        g.drawFittedText (s, r.toNearestInt(), j, 1, 0.8f);
    }

    void tape (Graphics& g, Rectangle<float> r, Colour c, float angleDeg)
    {
        Graphics::ScopedSaveState s (g);
        g.addTransform (AffineTransform::rotation (degreesToRadians (angleDeg), r.getCentreX(), r.getCentreY()));
        g.setColour (c);
        g.fillRect (r);
        g.setColour (c.brighter (0.25f).withAlpha (0.35f));
        for (float x = r.getX() + 4.0f; x < r.getRight(); x += 8.0f)
            g.fillRect (x, r.getY(), 3.0f, r.getHeight());
    }

    void sun (Graphics& g, Point<float> c, float r, Colour col)
    {
        g.setColour (col);
        g.fillEllipse (c.x - r, c.y - r, 2 * r, 2 * r);
    }
}

//==============================================================================
const Palette& Palette::get (bool dusk)
{
    static const Palette sunP {
        hex (0xf6ecd9), hex (0xd9c6a3), hex (0xfffdf8), hex (0x3d2f28), hex (0x5a4839), hex (0x3d2f28), hex (0x54433a),
        hex (0xe0672f), hex (0xe7ae3f), hex (0x3f8f86), hex (0xee9a8a), Colour (0xbf78beaf), Colour (0xbff0a08c),
        hex (0xefe2c8), hex (0xd8c4a0), hex (0x4a3a32), hex (0xfff4dc), hex (0xf1e4cc) };
    static const Palette duskP {
        hex (0x33293d), hex (0x5a4a63), hex (0xfff8ee), hex (0x3d2f28), hex (0x5a4839), hex (0xfff0dc), hex (0xf0dac8),
        hex (0xf07a3c), hex (0xf0bb4c), hex (0x5fb0a5), hex (0xf2a596), Colour (0xcc78beaf), Colour (0xccf0a08c),
        hex (0x42354d), hex (0x5e4d6a), hex (0xfff4dc), hex (0x3d2f28), hex (0xf1e4cc) };
    return dusk ? duskP : sunP;
}

Colour Palette::module (int m) const
{
    switch (m)
    {
        case 0: return acc;
        case 1: return teal;
        case 2: return acc;
        case 3: return mus;
        case 4: return pink;
        default: return teal;
    }
}

const Fonts& Fonts::get()
{
    static const Fonts f {
        Typeface::createSystemTypefaceFor (SnapshotData::CaveatBrushRegular_ttf, SnapshotData::CaveatBrushRegular_ttfSize),
        Typeface::createSystemTypefaceFor (SnapshotData::ShrikhandRegular_ttf, SnapshotData::ShrikhandRegular_ttfSize),
        Typeface::createSystemTypefaceFor (SnapshotData::VarelaRoundRegular_ttf, SnapshotData::VarelaRoundRegular_ttfSize) };
    return f;
}

//==============================================================================
Strip::Strip (RangedAudioParameter& p, Look l, int module, String key)
    : labelKey (std::move (key)), look (l), attachment (p, *this, nullptr)
{
    setSliderStyle (LinearHorizontal);
    setTextBoxStyle (NoTextBox, true, 0, 0);
    colour = Palette::get (false).module (module);
    setDoubleClickReturnValue (true, p.convertFrom0to1 (p.getDefaultValue()));
    setMouseCursor (MouseCursor::PointingHandCursor);
    onValueChange = [this] { repaint(); };
}

void Strip::paint (Graphics& g)
{
    const auto& p = pal();
    auto r = getLocalBounds().toFloat();
    const float v = (float) valueToProportionOfLength (getValue());
    const auto track = cardTrack;

    if (look == Look::amount || look == Look::year)
    {
        const float knobD = look == Look::amount ? 24.0f : 26.0f;
        auto t = r.withSizeKeepingCentre (r.getWidth() - knobD, look == Look::amount ? 14.0f : 12.0f);
        g.setColour (track);
        g.fillRoundedRectangle (t, t.getHeight() * 0.5f);
        g.setColour (colour);
        g.fillRoundedRectangle (t.withWidth (jmax (t.getHeight(), t.getWidth() * v)), t.getHeight() * 0.5f);
        const float cx = t.getX() + t.getWidth() * v;
        auto k = Rectangle<float> (knobD, knobD).withCentre ({ cx, r.getCentreY() });
        g.setColour (Colours::black.withAlpha (0.18f));
        g.fillEllipse (k.translated (0, 2));
        g.setColour (p.paper);
        g.fillEllipse (k);
        g.setColour (colour);
        g.drawEllipse (k.reduced (1.5f), 3.0f);
        return;
    }

    if (look == Look::steps)
    {
        // Beschriftung links, acht Stufen, Wert rechts
        auto labelR = r.removeFromLeft (72.0f);
        auto valueR = r.removeFromRight (22.0f);
        drawTxt (g, upper (labelKey), labelR, Fonts::sans (12.0f), cardInk);
        drawTxt (g, String (roundToInt (v * 100.0f)), valueR, Fonts::sans (12.0f), cardInk, Justification::centredRight);
        auto t = r.withSizeKeepingCentre (r.getWidth(), 11.0f);
        g.setColour (hex (0xf1e5cf));
        g.fillRoundedRectangle (t, 4.0f);
        t = t.reduced (2.0f);
        const int steps = 8;
        const float w = (t.getWidth() - (steps - 1)) / steps;
        const int on = roundToInt (v * steps);
        for (int i = 0; i < steps; ++i)
        {
            auto cell = Rectangle<float> (t.getX() + i * (w + 1.0f), t.getY(), w, t.getHeight());
            g.setColour (i < on ? colour.interpolatedWith (readable (colour, hex (0xfffdf8), 2.4f), (float) i / (steps - 1.0f)) : cardCell);
            g.fillRoundedRectangle (cell, 2.0f);
        }
        return;
    }

    // thin: Beschriftung, dünne Bahn, Wert (Flimmern, Echo-Regler)
    const bool onPaper = labelKey.startsWith ("ui.flicker") || labelKey.startsWith ("ui.post");
    const auto labelC = onPaper ? cardInk : p.dim;
    auto head = r.removeFromTop (12.0f);
    drawTxt (g, upper (labelKey), head, Fonts::sans (11.5f), labelC);
    drawTxt (g, String (roundToInt (v * 100.0f)) + " %", head, Fonts::sans (11.5f), labelC, Justification::centredRight);
    auto t = r.withSizeKeepingCentre (r.getWidth() - 12.0f, 6.0f);
    g.setColour (onPaper ? cardTrack : p.trayEdge);
    g.fillRoundedRectangle (t, 3.0f);
    g.setColour (colour);
    g.fillRoundedRectangle (t.withWidth (jmax (6.0f, t.getWidth() * v)), 3.0f);
    auto k = Rectangle<float> (12.0f, 12.0f).withCentre ({ t.getX() + t.getWidth() * v, t.getCentreY() });
    g.setColour (hex (0xfffdf8));
    g.fillEllipse (k);
    g.setColour (colour);
    g.drawEllipse (k.reduced (1.0f), 2.0f);
}

//==============================================================================
Knob::Knob (RangedAudioParameter& p, String key, bool b, Colour c)
    : parameter (p), labelKey (std::move (key)), big (b), colour (c), attachment (p, *this, nullptr)
{
    setSliderStyle (RotaryHorizontalVerticalDrag);
    setTextBoxStyle (NoTextBox, true, 0, 0);
    setDoubleClickReturnValue (true, p.convertFrom0to1 (p.getDefaultValue()));
    setMouseCursor (MouseCursor::UpDownResizeCursor);
    onValueChange = [this] { repaint(); };
}

void Knob::paint (Graphics& g)
{
    const auto& p = pal();
    auto r = getLocalBounds().toFloat();
    const float d = big ? 58.0f : 34.0f;
    auto k = Rectangle<float> (d, d).withCentre ({ r.getCentreX(), r.getY() + d * 0.5f + 2.0f });
    const float v = (float) valueToProportionOfLength (getValue());
    const float a0 = MathConstants<float>::pi * 1.25f, a1 = a0 + MathConstants<float>::pi * 1.5f * v;
    const float rad = d * 0.5f - 3.0f, stroke = big ? 5.0f : 4.0f;

    Path bg; bg.addCentredArc (k.getCentreX(), k.getCentreY(), rad, rad, 0, a0, a0 + MathConstants<float>::pi * 1.5f, true);
    g.setColour (p.trayEdge);
    g.strokePath (bg, PathStrokeType (stroke, PathStrokeType::curved, PathStrokeType::rounded));
    Path arc; arc.addCentredArc (k.getCentreX(), k.getCentreY(), rad, rad, 0, a0, a1, true);
    g.setColour (colour);
    g.strokePath (arc, PathStrokeType (stroke, PathStrokeType::curved, PathStrokeType::rounded));

    auto cap = k.reduced (d * 0.2f);
    g.setColour (Colours::black.withAlpha (0.15f));
    g.fillEllipse (cap.translated (0, 1.5f));
    g.setColour (hex (0xfffaf0));
    g.fillEllipse (cap);
    const auto c = cap.getCentre();
    const float len = cap.getWidth() * 0.42f;
    g.setColour (hex (0x3d2f28));
    g.drawLine (c.x, c.y, c.x + len * std::sin (a1), c.y - len * std::cos (a1), big ? 3.0f : 2.4f);

    auto lab = Rectangle<float> (r.getX(), k.getBottom() + 4.0f, r.getWidth(), big ? 14.0f : 14.0f);
    drawTxt (g, upper (labelKey), lab, Fonts::sans (big ? 13.0f : 12.0f), big ? p.label : p.dim, Justification::centred);
    const String vt = valueText ? valueText (getValue()) : parameter.getCurrentValueAsText();
    drawTxt (g, vt, lab.translated (0, lab.getHeight() + 1.0f), Fonts::sans (big ? 12.5f : 12.0f), p.dim, Justification::centred);
}

//==============================================================================
Switch::Switch (RangedAudioParameter& p, String on, String off, Colour c)
    : Button ({}), onKey (std::move (on)), offKey (std::move (off)), colour (c), attachment (p, *this, nullptr)
{
    setClickingTogglesState (true);
    setMouseCursor (MouseCursor::PointingHandCursor);
}

void Switch::paintButton (Graphics& g, bool, bool)
{
    const auto& p = pal();
    auto r = getLocalBounds().toFloat();
    const bool on = getToggleState();
    const String label = upper (on ? onKey : offKey);

    if (onPaper)   // Pille auf dem Foto: [Schalter AN]
    {
        g.setColour (p.paper);
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
    }
    const auto ink = (onPaper || inkText) ? p.ink : p.label;
    if (stacked)
    {
        auto sw = Rectangle<float> (24.0f, 14.0f).withCentre ({ r.getCentreX(), r.getY() + 9.0f });
        g.setColour (on ? colour : hex (0xb3a088));
        g.fillRoundedRectangle (sw, 7.0f);
        g.setColour (Colours::white);
        g.fillEllipse (Rectangle<float> (10.0f, 10.0f).withCentre ({ on ? sw.getRight() - 7.0f : sw.getX() + 7.0f, sw.getCentreY() }));
        if (label.isNotEmpty())
            drawTxt (g, label, r.withTrimmedTop (20.0f), Fonts::sans (11.5f), ink, Justification::centredTop);
        return;
    }
    auto sw = Rectangle<float> (24.0f, 14.0f).withCentre ({ r.getX() + (onPaper ? 16.0f : 13.0f), r.getCentreY() });
    g.setColour (on ? colour : hex (0xb3a088));
    g.fillRoundedRectangle (sw, 7.0f);
    g.setColour (Colours::white);
    g.fillEllipse (Rectangle<float> (10.0f, 10.0f).withCentre ({ on ? sw.getRight() - 7.0f : sw.getX() + 7.0f, sw.getCentreY() }));
    if (label.isNotEmpty())
        drawTxt (g, label, r.withTrimmedLeft (sw.getRight() - r.getX() + 4.0f).withTrimmedRight (onPaper ? 6.0f : 0.0f), Fonts::sans (11.5f), ink);
}

//==============================================================================
Stepper::Stepper (RangedAudioParameter& p, Colour c)
    : parameter (p), colour (c),
      attachment (p, [this] (float v) { index = roundToInt (v); repaint(); }, nullptr)
{
    attachment.sendInitialUpdate();
    setMouseCursor (MouseCursor::PointingHandCursor);
}

void Stepper::paint (Graphics& g)
{
    const auto& p = pal();
    auto r = getLocalBounds().toFloat();
    g.setColour (onPaper ? Colours::white.interpolatedWith (colour, 0.16f) : p.trayEdge.withAlpha (0.6f));
    g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
    const auto ink = onPaper ? p.ink : p.label;
    String name;
    if (auto* c = dynamic_cast<AudioParameterChoice*> (&parameter))
        name = pb::tr (c->choices[jlimit (0, c->choices.size() - 1, index)]);
    drawTxt (g, CharPointer_UTF8 ("\xe2\x80\xb9"), r.removeFromLeft (20.0f), Fonts::sans (15.0f), ink, Justification::centred);
    drawTxt (g, CharPointer_UTF8 ("\xe2\x80\xba"), r.removeFromRight (20.0f), Fonts::sans (15.0f), ink, Justification::centred);
    drawTxt (g, name, r, Fonts::sans (12.0f), ink, Justification::centred);
}

void Stepper::mouseUp (const MouseEvent& e)
{
    auto* c = dynamic_cast<AudioParameterChoice*> (&parameter);
    if (c == nullptr || ! getLocalBounds().contains (e.getPosition())) return;
    const int n = c->choices.size();
    const int next = (index + (e.x < getWidth() / 2 ? n - 1 : 1)) % n;
    attachment.setValueAsCompleteGesture ((float) next);
}

//==============================================================================
RangeBar::RangeBar (RangedAudioParameter& l, RangedAudioParameter& h, Colour c)
    : lo (l), hi (h), colour (c),
      loAtt (l, [this] (float v) { loV = v; repaint(); }, nullptr),
      hiAtt (h, [this] (float v) { hiV = v; repaint(); }, nullptr)
{
    loAtt.sendInitialUpdate();
    hiAtt.sendInitialUpdate();
    setMouseCursor (MouseCursor::LeftRightResizeCursor);
}

float RangeBar::toX (float v) const   { return 5.0f + v * ((float) getWidth() - 10.0f); }
float RangeBar::fromX (float x) const { return jlimit (0.0f, 1.0f, (x - 5.0f) / ((float) getWidth() - 10.0f)); }

void RangeBar::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().withSizeKeepingCentre ((float) getWidth(), 10.0f);
    g.setColour (cardTrack);
    g.fillRoundedRectangle (r, 5.0f);
    const float x0 = toX (loV), x1 = toX (hiV);
    g.setColour (hex (0xfbe9c4).interpolatedWith (colour, 0.8f));
    g.fillRoundedRectangle (Rectangle<float> (x0, r.getY() + 2.0f, jmax (2.0f, x1 - x0), r.getHeight() - 4.0f), 4.0f);
    for (float x : { x0, x1 })
    {
        auto h = Rectangle<float> (7.0f, 14.0f).withCentre ({ x, r.getCentreY() });
        g.setColour (hex (0xfffdf8));
        g.fillRoundedRectangle (h, 3.0f);
        g.setColour (colour);
        g.drawRoundedRectangle (h.reduced (1.0f), 3.0f, 2.0f);
    }
}

void RangeBar::mouseDown (const MouseEvent& e)
{
    const float x = (float) e.x;
    dragging = std::abs (x - toX (loV)) <= std::abs (x - toX (hiV)) ? 0 : 1;
    (dragging == 0 ? loAtt : hiAtt).beginGesture();
    mouseDrag (e);
}

void RangeBar::mouseDrag (const MouseEvent& e)
{
    const float v = fromX ((float) e.x);
    if (dragging == 0) loAtt.setValueAsPartOfGesture (jmin (v, hiV - 0.02f));
    else if (dragging == 1) hiAtt.setValueAsPartOfGesture (jmax (v, loV + 0.02f));
}

void RangeBar::mouseUp (const MouseEvent&)
{
    if (dragging == 0) loAtt.endGesture();
    else if (dragging == 1) hiAtt.endGesture();
    dragging = -1;
}

void RangeBar::mouseDoubleClick (const MouseEvent&)
{
    loAtt.setValueAsCompleteGesture (0.0f);
    hiAtt.setValueAsCompleteGesture (1.0f);
}

//==============================================================================
Pill::Pill (String key, Style s, Colour f) : Button ({}), textKey (std::move (key)), style (s), fill (f)
{
    setMouseCursor (MouseCursor::PointingHandCursor);
}

void Pill::paintButton (Graphics& g, bool highlighted, bool down)
{
    const auto& p = pal();
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    const float rad = r.getHeight() * 0.5f;
    Colour bg, ink;
    switch (style)
    {
        case Style::paper:  bg = p.paper; ink = p.ink; break;
        case Style::filled: bg = p.mus; ink = p.ink; break;
        case Style::outline:
            bg = selected ? p.teal : Colours::transparentBlack;
            ink = selected ? Colours::white : p.label;
            break;
    }
    if (highlighted) bg = bg.isTransparent() ? p.line.withAlpha (0.25f) : bg.brighter (0.06f);
    if (down) bg = bg.darker (0.06f);
    g.setColour (bg);
    g.fillRoundedRectangle (r, rad);
    if (style == Style::outline)
    {
        g.setColour (p.line);
        g.drawRoundedRectangle (r.reduced (1.0f), rad, 2.0f);
    }
    if (textKey == "<" || textKey == ">")
    {
        drawTxt (g, CharPointer_UTF8 (textKey == "<" ? "\xe2\x80\xb9" : "\xe2\x80\xba"), r, Fonts::sans (18.0f), ink, Justification::centred);
        return;
    }
    drawTxt (g, textKey.length() == 1 ? textKey : upper (textKey), r, Fonts::sans (12.0f), ink, Justification::centred);
}

//==============================================================================
Card::Card (SnapshotProcessor& p, int m)
    : proc (p), module (m),
      onSwitch (*p.params.getParameter (SnapshotProcessor::moduleId (m, "On")), "ui.on", "ui.off", Palette::get (false).module (m)),
      type (*p.params.getParameter (SnapshotProcessor::moduleId (m, "Type")), Palette::get (false).module (m)),
      amount (*p.params.getParameter (SnapshotProcessor::moduleId (m, "Amt")), Strip::Look::amount, m),
      range (*p.params.getParameter (SnapshotProcessor::moduleId (m, "Lo")), *p.params.getParameter (SnapshotProcessor::moduleId (m, "Hi")),
             Palette::get (false).module (m)),
      cut (*p.params.getParameter (SnapshotProcessor::moduleId (m, "Cut")), "ui.cut", "ui.focus", Palette::get (false).module (m)),
      flicker (*p.params.getParameter (SnapshotProcessor::moduleId (m, "Flick")), Strip::Look::thin, m, "ui.flicker")
{
    for (int i = 0; i < 3; ++i)
    {
        const char* suffix[] { "P1", "P2", "P3" };
        fine.push_back (std::make_unique<Strip> (*p.params.getParameter (SnapshotProcessor::moduleId (m, suffix[i])),
                                                 Strip::Look::steps, m, fineKeys[m][i]));
    }
    if (m == SnapshotDsp::dust)
        fine.push_back (std::make_unique<Strip> (*p.params.getParameter ("dustPost"), Strip::Look::steps, m, "ui.post"));

    cut.onPaper = false;
    cut.inkText = true;
    for (auto* c : std::initializer_list<Component*> { &onSwitch, &type, &amount, &range, &cut, &flicker })
        addAndMakeVisible (c);
    for (auto& f : fine) addAndMakeVisible (*f);
    setTheme (false);
}

int Card::paperHeight() const { return 402 + (module == SnapshotDsp::dust ? 18 : 0); }

void Card::setTheme (bool d)
{
    dusk = d;
    const auto c = pal().module (module);
    onSwitch.dusk = type.dusk = amount.dusk = range.dusk = cut.dusk = flicker.dusk = d;
    amount.colour = flicker.colour = c;
    for (auto& f : fine) { f->dusk = d; f->colour = c; }
    repaint();
    for (auto* ch : getChildren()) ch->repaint();
}

void Card::setShownAmount (float a)
{
    if (std::abs (a - shown) < 0.002f) return;
    shown = a;
    repaint (10, 24, cardW - 20, 96);
}

void Card::resized()
{
    onSwitch.setBounds (16, 30, 60, 20);
    type.setBounds (10, 176, cardW - 20, 26);
    amount.setBounds (8, 236, cardW - 16, 28);
    int y = 290;
    for (auto& f : fine) { f->setBounds (12, y, cardW - 24, 14); y += 18; }
    y += 2;
    cut.setBounds (cardW - 12 - 64, y - 3, 64, 16);
    range.setBounds (12, y + 14, cardW - 24, 16);
    flicker.setBounds (12, y + 36, cardW - 24, 26);
}

void Card::paint (Graphics& g)
{
    const auto& p = pal();
    const auto c = p.module (module);
    auto paper = Rectangle<float> (0.0f, 14.0f, (float) cardW, (float) paperHeight());

    // Schatten, Papier, Tape
    for (int i = 6; i > 0; --i)
    {
        g.setColour (Colour (0x0b502814));
        g.fillRoundedRectangle (paper.translated (0.0f, 4.0f).expanded ((float) i * 0.9f), 6.0f);
    }
    g.setColour (p.paper);
    g.fillRoundedRectangle (paper, 4.0f);
    tape (g, Rectangle<float> (cardW * 0.5f - 32.0f, 2.0f, 64.0f, 22.0f), module % 2 == 0 ? p.tape1 : p.tape2,
          -cardRotation[module] * 2.0f);

    // Foto
    auto img = Rectangle<float> (10.0f, 24.0f, cardW - 20.0f, 96.0f);
    {
        Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (img.toNearestInt());
        g.setOpacity (0.4f + 0.6f * shown);
        paintImage (g, img, shown);
    }

    // Titel, Untertitel
    drawTxt (g, pb::tr ("mod." + String (SnapshotProcessor::modulePrefix (module)) + ".title"), { 12.0f, 126.0f, 160.0f, 32.0f },
          Fonts::hand (31.0f), p.ink);
    drawTxt (g, pb::tr ("mod." + String (SnapshotProcessor::modulePrefix (module)) + ".sub"), { 12.0f, 157.0f, 160.0f, 14.0f },
          Fonts::sans (12.0f), p.soft);

    // Menge
    const float a = (float) amount.valueToProportionOfLength (amount.getValue());
    drawTxt (g, upper ("ui.amount"), { 12.0f, 212.0f, 80.0f, 20.0f }, Fonts::sans (13.0f), p.ink);
    drawTxt (g, String (roundToInt (a * 100.0f)) + " %", { 80.0f, 206.0f, 88.0f, 28.0f }, Fonts::sans (24.0f), readable (c, p.paper), Justification::centredRight);

    // Feinschliff
    const float dashY = 272.0f;
    g.setColour (hex (0xd3c09f));
    for (float x = 12.0f; x < cardW - 12.0f; x += 6.0f)
        g.fillRect (x, dashY, 3.0f, 1.0f);
    drawTxt (g, upper ("ui.fine"), { 12.0f, 274.0f, 140.0f, 14.0f }, Fonts::sans (11.0f), cardSoft);
    drawTxt (g, upper ("ui.range"), { 12.0f, (float) cut.getY(), 100.0f, 16.0f }, Fonts::sans (12.0f), cardInk);
}

void Card::paintImage (Graphics& g, Rectangle<float> r, float a) const
{
    const float x = r.getX(), y = r.getY(), w = r.getWidth(), h = r.getHeight();
    switch (module)
    {
        case SnapshotDsp::dust:
        {
            g.setColour (hex (0x9fd0d6)); g.fillRect (r.withHeight (h * 0.64f));
            g.setColour (hex (0xf2d49b)); g.fillRect (r.withTrimmedTop (h * 0.64f));
            sun (g, { x + w * 0.74f, y + h * 0.27f }, 13.0f, hex (0xf7c54f));
            g.setColour (hex (0x3f8f86)); g.fillEllipse (x + w * 0.12f, y + h * 0.56f, 22.0f, 14.0f);
            Random rng (7);
            g.setColour (hex (0x5a4030).withAlpha (0.55f));
            const int dots = (int) (40 + 900 * a);
            for (int i = 0; i < dots; ++i)
                g.fillRect (x + rng.nextFloat() * w, y + rng.nextFloat() * h, 1.2f, 1.2f);
            break;
        }
        case SnapshotDsp::sway:
        {
            g.setColour (hex (0xbfe3e0)); g.fillRect (r);
            sun (g, { x + w * 0.25f, y + h * 0.25f }, 11.0f, hex (0xf7c54f));
            const Colour cs[] { hex (0x3f8f86), hex (0x5fb0a5), hex (0x2f7a72), hex (0x7cc3ba), hex (0x3f8f86) };
            for (int k = 0; k < 5; ++k)
            {
                Path p;
                const float by = y + h * 0.44f + k * 11.0f, amp = 2.0f + 8.0f * a;
                p.startNewSubPath (x, by);
                p.cubicTo (x + w * 0.25f, by - amp, x + w * 0.5f, by + amp, x + w, by - amp * 0.4f);
                g.setColour (cs[k]);
                g.strokePath (p, PathStrokeType (4.5f, PathStrokeType::curved, PathStrokeType::rounded));
            }
            break;
        }
        case SnapshotDsp::warmth:
        {
            const auto top = hex (0xf6d9a8).interpolatedWith (hex (0xe0672f), 0.3f + 0.5f * a);
            g.setColour (top); g.fillRect (r);
            g.setColour (hex (0xf2b880).interpolatedWith (hex (0xc9452a), 0.2f + 0.5f * a)); g.fillRect (r.withTrimmedTop (h * 0.5f));
            sun (g, { x + w * 0.5f, y + h * 0.56f }, 24.0f, hex (0xfff1c9));
            g.setColour (hex (0xe8a26a).interpolatedWith (hex (0xa83c2a), 0.3f + 0.4f * a)); g.fillRect (r.withTrimmedTop (h * 0.67f));
            break;
        }
        case SnapshotDsp::crunch:
        {
            const Colour pal[] { hex (0xf7c54f), hex (0xe0672f), hex (0xee9a8a), hex (0x3f8f86), hex (0x9fd0d6), hex (0xfbe9c4) };
            const float cell = 6.0f + 18.0f * a;   // gröber mit mehr Menge
            int ix = 0;
            for (float cx = x; cx < r.getRight(); cx += cell, ++ix)
            {
                int iy = 0;
                for (float cy = y; cy < r.getBottom(); cy += cell, ++iy)
                {
                    g.setColour (pal[(ix * 3 + iy * 5 + (ix * iy) % 3) % 6]);
                    g.fillRect (cx, cy, cell + 0.5f, cell + 0.5f);
                }
            }
            break;
        }
        case SnapshotDsp::glow:
        {
            g.setColour (hex (0x5a4a7a)); g.fillRect (r);
            g.setColour (hex (0x3d3460)); g.fillRect (r.withTrimmedTop (h * 0.64f));
            const auto c = Point<float> (x + w * 0.5f, y + h * 0.55f);
            const float rad = 16.0f + 26.0f * a;
            ColourGradient grad (hex (0xffc98a), c, hex (0xffc98a).withAlpha (0.0f), c.translated (rad, 0.0f), true);
            g.setGradientFill (grad);
            g.fillEllipse (c.x - rad, c.y - rad, 2 * rad, 2 * rad);
            sun (g, c, 9.0f, hex (0xfff1c9));
            break;
        }
        default:
        {
            const Colour cs[] { hex (0xe0672f), hex (0xe7ae3f), hex (0xf2d49b), hex (0x3f8f86), hex (0x9fd0d6), hex (0xee9a8a), hex (0xe7ae3f) };
            const float bh = h / 7.0f;
            for (int k = 0; k < 7; ++k)
            {
                g.setColour (cs[k].interpolatedWith (hex (0xf3e6cf), 0.15f + 0.6f * a));
                g.fillRect (x, y + k * bh, w, bh + 0.5f);
            }
            break;
        }
    }
}

//==============================================================================
namespace
{
    RangedAudioParameter& par (SnapshotProcessor& p, const char* id) { return *p.params.getParameter (id); }
}

SnapshotEditor::SnapshotEditor (SnapshotProcessor& p)
    : AudioProcessorEditor (p), proc (p),
      echoOn (par (p, "echoOn"), {}, {}, Palette::get (false).teal),
      echoTime (par (p, "echoTime"), Palette::get (false).acc),
      echoFb (par (p, "echoFb"), Strip::Look::thin, 0, "ui.echoFb"),
      echoColour (par (p, "echoColour"), Strip::Look::thin, 0, "ui.echoColour"),
      echoMix (par (p, "echoMix"), Strip::Look::thin, 0, "ui.echoMix"),
      echoPing (par (p, "echoPing"), "ui.echoPing", "ui.echoPing", Palette::get (false).teal),
      input (par (p, "input"), "ui.input", true, Palette::get (false).acc),
      lowCut (par (p, "lowCut"), "ui.lowCut", false, Palette::get (false).teal),
      highCut (par (p, "highCut"), "ui.highCut", false, Palette::get (false).teal),
      tone (par (p, "tone"), "ui.tone", false, Palette::get (false).pink),
      glue (par (p, "glue"), "ui.glue", false, Palette::get (false).mus),
      clip (par (p, "clip"), "ui.clip", false, Palette::get (false).acc),
      width (par (p, "width"), "ui.width", false, Palette::get (false).teal),
      mix (par (p, "mix"), "ui.mix", true, Palette::get (false).teal),
      output (par (p, "output"), "ui.output", true, Palette::get (false).acc),
      match (par (p, "match"), "ui.match", "ui.match", Palette::get (false).teal),
      year (par (p, "year"), Strip::Look::year),
      bypassAtt (*dynamic_cast<RangedAudioParameter*> (p.getBypassParameter()),
                 [this] (float v) { bypass.selected = v > 0.5f; bypass.repaint(); }, nullptr)
{
    addAndMakeVisible (board);
    board.setBounds (0, 0, (int) boardW, (int) boardH);

    for (int m = 0; m < SnapshotDsp::numModules; ++m)
    {
        auto card = std::make_unique<snapui::Card> (proc, m);
        board.addAndMakeVisible (*card);
        cards.push_back (std::move (card));
    }

    for (auto* c : std::initializer_list<Component*> { &prev, &next, &album, &surprise, &slotA, &slotB, &theme, &bypass,
                                                     &echoOn, &echoTime, &echoFb, &echoColour, &echoMix, &echoPing,
                                                     &input, &lowCut, &highCut, &tone, &glue, &clip, &width, &mix, &output,
                                                     &match, &year })
        board.addAndMakeVisible (c);

    echoTime.onPaper = false;
    echoOn.onPaper = echoPing.onPaper = match.onPaper = false;
    echoFb.colour = Palette::get (false).acc;
    echoColour.colour = Palette::get (false).mus;
    echoMix.colour = Palette::get (false).teal;
    year.colour = Palette::get (false).acc;
    tone.setValueText ([] (double v) { return v > 0.01 ? "+" + String (v * 6.0, 1) + " dB" : (v < -0.01 ? String (v * 6.0, 1) + " dB" : String ("0")); });
    width.setValueText ([] (double v) { return String (roundToInt (v * 100.0)) + " %"; });

    prev.onClick = [this] { stepPreset (-1); };
    next.onClick = [this] { stepPreset (1); };
    album.onClick = [this] { showAlbum(); };
    surprise.onClick = [this]
    {
        const int n = proc.getNumPrograms();
        if (n > 1) proc.setCurrentProgram (1 + Random::getSystemRandom().nextInt (n - 1));
    };
    slotA.onClick = [this] { proc.switchAB (0); };
    slotB.onClick = [this] { proc.switchAB (1); };
    theme.onClick = [this] { proc.params.state.setProperty ("dusk", ! dusk(), nullptr); };
    bypass.onClick = [this] { bypassAtt.setValueAsCompleteGesture (bypass.selected ? 0.0f : 1.0f); };
    bypassAtt.sendInitialUpdate();

    proc.params.state.addListener (this);
    setResizable (true, true);
    setResizeLimits (800, 525, 1600, 1050);
    getConstrainer()->setFixedAspectRatio (boardW / boardH);
    setSize (proc.getEditorSize().x, proc.getEditorSize().y);
    applyTheme();
    startTimerHz (30);
}

SnapshotEditor::~SnapshotEditor()
{
    proc.params.state.removeListener (this);
}

bool SnapshotEditor::dusk() const { return (bool) proc.params.state.getProperty ("dusk", false); }

float SnapshotEditor::value (const String& id) const
{
    auto* p = proc.params.getParameter (id);
    return p != nullptr ? p->convertFrom0to1 (p->getValue()) : 0.0f;
}

void SnapshotEditor::applyTheme()
{
    const bool d = dusk();
    theme.textKey = d ? "ui.dusk" : "ui.sun";
    for (auto* t : std::initializer_list<Themed*> { &prev, &next, &album, &surprise, &slotA, &slotB, &theme, &bypass,
                                                  &echoOn, &echoTime, &echoFb, &echoColour, &echoMix, &echoPing,
                                                  &input, &lowCut, &highCut, &tone, &glue, &clip, &width, &mix, &output,
                                                  &match, &year })
        t->dusk = d;
    for (auto& c : cards) c->setTheme (d);
    board.repaint();
    for (auto* c : board.getChildren()) c->repaint();
}

void SnapshotEditor::resized()
{
    const float s = (float) getWidth() / boardW;
    board.setTransform (AffineTransform::scale (s));

    prev.setBounds (392, 34, 36, 36);
    next.setBounds (672, 34, 36, 36);
    album.setBounds (716, 34, 116, 36);
    surprise.setBounds (840, 34, 146, 36);
    slotA.setBounds (1002, 34, 36, 36);
    slotB.setBounds (1040, 34, 36, 36);
    theme.setBounds (1086, 34, 78, 36);
    bypass.setBounds (1172, 34, 82, 36);

    const int total = 6 * cardW + 5 * 18, x0 = ((int) boardW - total) / 2;
    for (int m = 0; m < (int) cards.size(); ++m)
    {
        auto& c = *cards[(size_t) m];
        c.setTransform ({});
        c.setBounds (x0 + m * (cardW + 18), 112 + cardDrop[m], cardW, 14 + c.paperHeight() + 10);
        const auto centre = c.getBounds().toFloat().getCentre();
        c.setTransform (AffineTransform::rotation (degreesToRadians (cardRotation[m]), centre.x, centre.y));
    }

    // Double Exposure
    echoOn.setBounds (40, 592, 34, 22);
    echoTime.setBounds (300, 590, 110, 26);
    echoFb.setBounds (430, 590, 150, 26);
    echoColour.setBounds (600, 590, 150, 26);
    echoMix.setBounds (770, 590, 150, 26);
    echoPing.setBounds (950, 592, 120, 22);

    // Ablage
    input.setBounds (28, trayTop + 10, 76, 100);
    lowCut.setBounds (112, trayTop + 14, 56, 90);
    highCut.setBounds (168, trayTop + 14, 56, 90);
    tone.setBounds (224, trayTop + 14, 56, 90);
    year.setBounds (640, trayTop + 40, 200, 30);
    glue.setBounds (868, trayTop + 14, 52, 90);
    clip.setBounds (920, trayTop + 14, 52, 90);
    width.setBounds (972, trayTop + 14, 52, 90);
    match.stacked = true;
    match.setBounds (1024, trayTop + 24, 66, 40);
    mix.setBounds (1090, trayTop + 10, 76, 100);
    output.setBounds (1172, trayTop + 10, 76, 100);
}

void SnapshotEditor::Board::paint (Graphics& g)
{
    auto& e = editor;
    const bool d = e.dusk();
    const auto& p = Palette::get (d);
    g.fillAll (p.bg);

    // 70er-Streifen
    g.setColour (p.acc); g.fillRect (0, 0, (int) boardW, 6);
    g.setColour (p.mus); g.fillRect (0, 6, (int) boardW, 6);
    g.setColour (p.teal); g.fillRect (0, 12, (int) boardW, 6);

    // Kopf
    drawTxt (g, "Snapshot", { 28.0f, 30.0f, 200.0f, 46.0f }, Fonts::logo (34.0f), p.acc);
    drawTxt (g, pb::tr ("ui.brand"), { 214.0f, 44.0f, 170.0f, 20.0f }, Fonts::sans (10.5f), p.dim);
    auto presetR = Rectangle<float> (436.0f, 32.0f, 228.0f, 40.0f);
    g.setColour (p.paper);
    g.fillRoundedRectangle (presetR, 20.0f);
    drawTxt (g, upper ("ui.roll"), presetR.withTrimmedLeft (16.0f).withWidth (50.0f), Fonts::sans (11.0f), cardInk);
    drawTxt (g, e.proc.getProgramName (e.proc.getCurrentProgram()), presetR.withTrimmedLeft (62.0f).withTrimmedRight (10.0f),
          Fonts::hand (24.0f), p.ink);

    // Double Exposure
    drawTxt (g, "Double Exposure", { 82.0f, 588.0f, 200.0f, 30.0f }, Fonts::hand (25.0f), p.label);
    const float fb = e.value ("echoFb");
    const bool echoActive = e.value ("echoOn") > 0.5f;
    auto film = Rectangle<float> (40.0f, 626.0f, boardW - 80.0f, 62.0f);
    g.setColour (p.bg.interpolatedWith (hex (0xd07a35), 0.45f));
    g.fillRoundedRectangle (film, 6.0f);
    g.setColour (hex (0xfbe6c6));
    for (float x = film.getX() + 8.0f; x < film.getRight() - 10.0f; x += 28.0f)
    {
        g.fillRoundedRectangle (x, film.getY() + 3.0f, 9.0f, 5.0f, 1.5f);
        g.fillRoundedRectangle (x, film.getBottom() - 8.0f, 9.0f, 5.0f, 1.5f);
    }
    const float fw = (film.getWidth() - 16.0f - 5 * 6.0f) / 6.0f;
    for (int k = 0; k < 6; ++k)
    {
        auto fr = Rectangle<float> (film.getX() + 8.0f + k * (fw + 6.0f), film.getY() + 11.0f, fw, 40.0f);
        g.setColour (hex (0xe39a55).interpolatedWith (hex (0xf6d7a6), k / 7.0f));
        g.fillRoundedRectangle (fr, 4.0f);
        const float amp = (k == 0 ? 1.0f : (echoActive ? std::pow (fb, (float) k - 0.5f) : 0.0f)) * 9.0f;
        Path w;
        for (int i = 0; i <= 40; ++i)
        {
            const float px = fr.getX() + 6.0f + (fr.getWidth() - 12.0f) * i / 40.0f;
            const float py = fr.getY() + 15.0f + amp * ((i % 2) ? 1.0f : -1.0f) * (0.4f + 0.6f * ((i * 37) % 11) / 11.0f);
            if (i == 0) w.startNewSubPath (px, py); else w.lineTo (px, py);
        }
        g.setColour (hex (0xfff4dc));
        g.strokePath (w, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));
        drawTxt (g, k == 0 ? String ("ORIGINAL") : "ECHO " + String (k), fr.withTrimmedTop (28.0f).withTrimmedLeft (6.0f),
              Fonts::sans (11.5f), hex (0x4a2a16));
    }

    // Ablage
    g.setColour (p.tray);
    g.fillRect (0.0f, (float) trayTop, boardW, boardH - trayTop);
    g.setColour (p.trayEdge);
    g.fillRect (0.0f, (float) trayTop, boardW, 2.0f);

    auto box = Rectangle<float> (420.0f, trayTop + 10.0f, 440.0f, 96.0f);
    g.setColour (d ? hex (0x2a2133) : p.paper);
    g.fillRoundedRectangle (box, 16.0f);
    g.setColour (p.acc);
    g.drawRoundedRectangle (box.reduced (1.5f), 16.0f, 3.0f);
    const auto boxInk = d ? p.dim : cardInk;
    drawTxt (g, upper ("ui.year"), { box.getX() + 20.0f, box.getY() + 10.0f, 360.0f, 16.0f }, Fonts::sans (12.0f), boxInk);
    const float yv = e.value ("year");
    const String yr (2026 - roundToInt (yv * 76.0f));
    for (int i = 0; i < 4; ++i)
    {
        auto t = Rectangle<float> (box.getX() + 20.0f + i * 46.0f, box.getY() + 30.0f, 42.0f, 58.0f);
        g.setColour (p.tile);
        g.fillRoundedRectangle (t, 6.0f);
        g.setColour (Colours::black.withAlpha (0.08f));
        g.fillRect (t.withTrimmedTop (29.0f).reduced (0.0f, 0.0f));
        g.setColour (p.bg.withAlpha (0.35f));
        g.fillRect (t.getX(), t.getCentreY() - 0.5f, t.getWidth(), 1.0f);
        drawTxt (g, yr.substring (i, i + 1), t, Fonts::sans (38.0f), p.tileText, Justification::centred);
    }
    drawTxt (g, pb::tr ("ui.today"), { 642.0f, trayTop + 70.0f, 60.0f, 14.0f }, Fonts::sans (12.0f), boxInk);
    drawTxt (g, String (roundToInt (yv * 100.0f)) + " %", { 700.0f, trayTop + 70.0f, 80.0f, 14.0f }, Fonts::sans (12.0f), boxInk, Justification::centred);
    drawTxt (g, "1950", { 780.0f, trayTop + 70.0f, 58.0f, 14.0f }, Fonts::sans (12.0f), boxInk, Justification::centredRight);
}

void SnapshotEditor::timerCallback()
{
    for (int m = 0; m < (int) cards.size(); ++m)
        cards[(size_t) m]->setShownAmount (proc.shownAmount (m));

    const auto name = proc.getProgramName (proc.getCurrentProgram());
    const float fb = value ("echoFb") * (value ("echoOn") > 0.5f ? 1.0f : 0.0f);
    const float yv = value ("year");
    if (name != shownPreset || fb != shownFb || yv != shownYear)
    {
        shownPreset = name;
        shownFb = fb;
        shownYear = yv;
        board.repaint();
    }
    slotA.selected = proc.getABSlot() == 0;
    slotB.selected = proc.getABSlot() == 1;
    slotA.repaint(); slotB.repaint();
}

void SnapshotEditor::stepPreset (int delta)
{
    const int n = proc.getNumPrograms();
    proc.setCurrentProgram ((proc.getCurrentProgram() + delta + n) % n);
    board.repaint();
}

void SnapshotEditor::showAlbum()
{
    PopupMenu menu;
    for (int i = 0; i < proc.getNumPrograms(); ++i)
        menu.addItem (i + 1, proc.getProgramName (i), true, i == proc.getCurrentProgram());
    menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&album),
                        [this] (int r) { if (r > 0) { proc.setCurrentProgram (r - 1); board.repaint(); } });
}
