#include "PluginEditor.h"

CreamLook::CreamLook()
{
    setColour (juce::ComboBox::backgroundColourId, brown);
    setColour (juce::ComboBox::textColourId, cream);
    setColour (juce::ComboBox::arrowColourId, cream);
    setColour (juce::ComboBox::outlineColourId, brown);
    setColour (juce::PopupMenu::backgroundColourId, cream);
    setColour (juce::PopupMenu::textColourId, dark);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, brown);
    setColour (juce::PopupMenu::highlightedTextColourId, cream);
    setColour (juce::TextButton::buttonColourId, brown);
    setColour (juce::TextButton::textColourOffId, cream);
    setColour (juce::ToggleButton::textColourId, dark);
    setColour (juce::ToggleButton::tickColourId, brown);
    setColour (juce::ToggleButton::tickDisabledColourId, brown);
    setColour (juce::Slider::textBoxTextColourId, dark);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::thumbColourId, brown);
    setColour (juce::Slider::trackColourId, brown);
    setColour (juce::Slider::backgroundColourId, track);
    setColour (juce::Label::textColourId, dark);
}

void CreamLook::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                  float a0, float a1, juce::Slider&)
{
    const auto b = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (5);
    const float r = juce::jmin (b.getWidth(), b.getHeight()) / 2, a = a0 + pos * (a1 - a0);
    const auto c = b.getCentre();
    auto arc = [&] (float to, juce::Colour col)
    {
        juce::Path p; p.addCentredArc (c.x, c.y, r, r, 0, a0, to, true);
        g.setColour (col);
        g.strokePath (p, juce::PathStrokeType (5, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    arc (a1, track); arc (a, brown);
    g.setColour (brown);
    g.fillEllipse (c.x - r + 9, c.y - r + 9, 2 * r - 18, 2 * r - 18);
    g.setColour (cream);
    g.drawLine ({ c.getPointOnCircumference (r * 0.25f, a), c.getPointOnCircumference (r - 13, a) }, 3);
}

void TrueNoteEditor::addKnob (int i, const char* id, const char* name)
{
    auto& k = knobs[i];
    k.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 60, 20);
    addAndMakeVisible (k);
    sa.push_back (std::make_unique<A::SliderAttachment> (proc.apvts, id, k));
    knobNames[i].setText (name, juce::dontSendNotification);
    knobNames[i].setJustificationType (juce::Justification::centred);
    addAndMakeVisible (knobNames[i]);
}

void TrueNoteEditor::addCombo (juce::ComboBox& box, const juce::String& id)
{
    box.addItemList (proc.apvts.getParameter (id)->getAllValueStrings(), 1);
    addAndMakeVisible (box);
    ca.push_back (std::make_unique<A::ComboBoxAttachment> (proc.apvts, id, box));
}

TrueNoteEditor::TrueNoteEditor (TrueNoteProcessor& p) : AudioProcessorEditor (p), proc (p)
{
    setLookAndFeel (&look);
    const char* ids[] = { "speed","flex","freedom","robot","vibspeed","vibdepth","mix" };
    const char* names[] = { "Speed","Flex Tune","Freedom","Robot","Vibrato Speed","Vibrato Depth","Mix" };
    for (int i = 0; i < 7; ++i) addKnob (i, ids[i], names[i]);
    addCombo (range, "range"); addCombo (key, "key"); addCombo (scale, "scale");
    addAndMakeVisible (autoKey);
    ba.push_back (std::make_unique<A::ButtonAttachment> (proc.apvts, "autokey", autoKey));
    for (int h = 0; h < 3; ++h)
    {
        const juce::String n (h + 1);
        harmonyOn[h].setButtonText ("Harmony " + n);
        addAndMakeVisible (harmonyOn[h]);
        ba.push_back (std::make_unique<A::ButtonAttachment> (proc.apvts, "h" + n + "on", harmonyOn[h]));
        addCombo (interval[h], "h" + n + "int"); addCombo (direction[h], "h" + n + "dir");
        pan[h].setSliderStyle (juce::Slider::LinearHorizontal);
        pan[h].setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 20);
        addAndMakeVisible (pan[h]);
        for (auto* s : { &level[h], &gain[h], &preDelay[h] })
        {
            s->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            s->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 60, 18);
            addAndMakeVisible (*s);
        }
        sa.push_back (std::make_unique<A::SliderAttachment> (proc.apvts, "h" + n + "pan", pan[h]));
        sa.push_back (std::make_unique<A::SliderAttachment> (proc.apvts, "h" + n + "lvl", level[h]));
        sa.push_back (std::make_unique<A::SliderAttachment> (proc.apvts, "h" + n + "gain", gain[h]));
        sa.push_back (std::make_unique<A::SliderAttachment> (proc.apvts, "h" + n + "pre", preDelay[h]));
    }
    addAndMakeVisible (autoGain);
    ba.push_back (std::make_unique<A::ButtonAttachment> (proc.apvts, "autogain", autoGain));
    reset.onClick = [this] { proc.resetToDefaults(); };
    addAndMakeVisible (reset);
    sendLookAndFeelChange();
    setSize (900 + dialWidth, 680);
    startTimerHz (30);
}

void TrueNoteEditor::refresh()
{
    const float in = proc.shownInput, target = proc.shownTarget;
    const bool autoOn = autoKey.getToggleState();
    key.setEnabled (! autoOn); scale.setEnabled (! autoOn);
    singing = in >= 0 && target >= 0;
    note = singing ? juce::MidiMessage::getMidiNoteName ((int) target, true, true, 4) : juce::String ("--");
    const int c = singing ? juce::roundToInt ((in - target) * 100) : 0;
    cents += 0.4f * ((float) c - cents);
    detail = singing ? (c > 0 ? "+" : "") + juce::String (c) + " cents" : juce::String ("Waiting for voice");
    keyText = key.getItemText (autoOn ? proc.shownKey.load() : key.getSelectedItemIndex()) + " "
            + tn::scales[autoOn ? proc.shownScale.load() : scale.getSelectedItemIndex()].name;
    if (autoOn && proc.shownListening) keyText = "Listening for key...";
    for (int h = 0; h < 3; ++h)
    {
        const int sung = proc.shownHarmony[(size_t) h];
        juce::String text = "Harmony " + juce::String (h + 1);
        if (harmonyOn[h].getToggleState() && sung >= 0) text << "  " << juce::MidiMessage::getMidiNoteName (sung, true, true, 4);
        harmonyOn[h].setButtonText (text);
    }

    // spectrum of the output, on a log frequency axis from 60 Hz to 12 kHz
    constexpr int n = TrueNoteProcessor::scopeSize;
    const int pos = proc.scopePos;
    spectrum.fill (0);
    for (int i = 0; i < n; ++i)
    {
        const float win = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) n);
        spectrum[(size_t) i] = win * proc.scope[(size_t) ((pos + i) % n)].load (std::memory_order_relaxed);
    }
    fft.performFrequencyOnlyForwardTransform (spectrum.data());
    const double binHz = proc.getScopeRate() / n;
    auto freq = [] (double t) { return 60.0 * std::pow (200.0, t); };
    for (int i = 0; i < (int) curve.size(); ++i)
    {
        const int lo = juce::jlimit (1, n / 2 - 1, (int) (freq ((i - 1.0) / curve.size()) / binHz));
        const int hi = juce::jlimit (lo, n / 2 - 1, (int) (freq ((i + 1.0) / curve.size()) / binHz));
        float mag = 0;
        for (int b = lo; b <= hi; ++b) mag = juce::jmax (mag, spectrum[(size_t) b]);
        const float db = juce::Decibels::gainToDecibels (mag * 4.f / (float) n, -100.f);
        const float v = juce::jlimit (0.f, 1.f, (db + 72.f) / 66.f);
        curve[(size_t) i] += (v > curve[(size_t) i] ? 0.6f : 0.18f) * (v - curve[(size_t) i]);
    }
    repaint (0, 80, dialWidth, getHeight() - 80);
    repaint (dialWidth + 280, 92, 420, 26);
}

void TrueNoteEditor::drawDial (juce::Graphics& g)
{
    const juce::Point<float> c (158.f, 338.f);
    const float inner = 82.f, span = 46.f, pi = juce::MathConstants<float>::pi;
    auto at = [&] (float r, float turn) { return c.getPointOnCircumference (r, turn * 2 * pi); };

    g.setColour (CreamLook::panel);
    g.fillRoundedRectangle (16, 92, 284, 572, 10);
    g.setColour (CreamLook::track);
    for (float r : { inner, inner + span * 0.5f, inner + span }) g.drawEllipse (c.x - r, c.y - r, 2 * r, 2 * r, 1);
    g.setFont (juce::FontOptions (11.f));
    for (auto f : { std::pair<double, const char*> { 100, "100" }, { 500, "500" }, { 2000, "2k" }, { 8000, "8k" } })
    {
        const float turn = (float) (std::log (f.first / 60.0) / std::log (200.0));
        g.setColour (CreamLook::track);
        g.drawLine ({ at (inner, turn), at (inner + span, turn) }, 1);
        g.setColour (CreamLook::dark);
        g.drawText (f.second, juce::Rectangle<float> (30, 14).withCentre (at (inner + span + 11, turn)), juce::Justification::centred);
    }
    juce::Path graph;
    for (int i = 0; i <= (int) curve.size(); ++i)
    {
        const auto p = at (inner + span * curve[(size_t) i % curve.size()], (float) i / (float) curve.size());
        if (i == 0) graph.startNewSubPath (p); else graph.lineTo (p);
    }
    juce::Path fill (graph);
    fill.addEllipse (c.x - inner, c.y - inner, 2 * inner, 2 * inner);
    fill.setUsingNonZeroWinding (false);
    g.setColour (CreamLook::brown.withAlpha (0.3f)); g.fillPath (fill);
    g.setColour (CreamLook::brown); g.strokePath (graph, juce::PathStrokeType (1.8f));

    // centre: note name and a cents needle (-50 at left, +50 at right)
    g.setColour (CreamLook::cream);
    g.fillEllipse (c.x - inner + 3, c.y - inner + 3, 2 * inner - 6, 2 * inner - 6);
    g.setColour (CreamLook::brown);
    for (int t = -5; t <= 5; ++t)
        g.drawLine ({ at (inner - (t == 0 ? 17.f : 12.f), (float) t * 0.03f), at (inner - 7, (float) t * 0.03f) }, t == 0 ? 2.5f : 1.f);
    if (singing)
    {
        const auto d = at (inner - 11, juce::jlimit (-50.f, 50.f, cents) * 0.003f);
        g.setColour (CreamLook::dark); g.fillEllipse (d.x - 6, d.y - 6, 12, 12);
    }
    g.setColour (CreamLook::dark);
    g.setFont (juce::FontOptions (48.f, juce::Font::bold));
    g.drawText (note, juce::Rectangle<float> (150, 56).withCentre (c), juce::Justification::centred);
    g.setFont (juce::FontOptions (13.f));
    g.drawText (detail, juce::Rectangle<float> (150, 18).withCentre ({ c.x, c.y + 38 }), juce::Justification::centred);
    g.setFont (juce::FontOptions (15.f, juce::Font::bold));
    g.drawText (keyText, 24, 600, 268, 24, juce::Justification::centred);
}

void TrueNoteEditor::paint (juce::Graphics& g)
{
    g.fillAll (CreamLook::cream);
    g.setColour (CreamLook::dark);
    g.setFont (juce::FontOptions (30.f, juce::Font::bold));
    g.drawText ("TrueNote", 24, 20, 200, 40, juce::Justification::centredLeft);
    drawDial (g);

    g.addTransform (juce::AffineTransform::translation ((float) dialWidth, 0.f));
    g.setColour (CreamLook::panel);
    g.fillRoundedRectangle (16, 92, 868, 66, 10);
    g.fillRoundedRectangle (16, 170, 868, 180, 10);
    for (int h = 0; h < 3; ++h) g.fillRoundedRectangle ((float) (16 + h * 292), 362, 284, 302, 10);
    g.setColour (CreamLook::dark);
    g.setFont (juce::FontOptions (13.f));
    const std::pair<const char*, int> labels[] = { { "Voice range", 32 } };
    for (auto& l : labels) g.drawText (l.first, l.second, 98, 150, 18, juce::Justification::centredLeft);
    g.drawText ("Key / Scale (Auto Tune + Harmony)" + (autoKey.getToggleState() ? ": " + keyText : juce::String()),
                292, 98, 420, 18, juce::Justification::centredLeft);
    for (int h = 0; h < 3; ++h)
    {
        g.drawText ("Pan  L / R", 32 + h * 292, 460, 120, 18, juce::Justification::centredLeft);
        const char* names[] = { "Volume", "Gain (dB)", "Pre Delay (ms)" };
        for (int k = 0; k < 3; ++k)
            g.drawText (names[k], 26 + h * 292 + k * 88, 520, 88, 18, juce::Justification::centred);
    }
}

void TrueNoteEditor::resized()
{
    reset.setBounds (780, 28, 96, 32);
    autoGain.setBounds (590, 28, 180, 32);
    range.setBounds (32, 118, 240, 30);
    key.setBounds (292, 118, 100, 30);
    scale.setBounds (412, 118, 260, 30);
    autoKey.setBounds (720, 118, 140, 30);
    for (int i = 0; i < 7; ++i)
    {
        const int x = 22 + i * 123;
        knobNames[i].setBounds (x, 184, 117, 22);
        knobs[i].setBounds (x, 210, 117, 128);
    }
    for (int h = 0; h < 3; ++h)
    {
        const int x = 32 + h * 292;
        harmonyOn[h].setBounds (x, 374, 160, 30);
        interval[h].setBounds (x, 418, 130, 30);
        direction[h].setBounds (x + 138, 418, 114, 30);
        pan[h].setBounds (x, 480, 252, 24);
        level[h].setBounds (x - 6, 542, 88, 108);
        gain[h].setBounds (x + 82, 542, 88, 108);
        preDelay[h].setBounds (x + 170, 542, 88, 108);
    }
    for (auto* child : getChildren())           // controls sit to the right of the dial
        child->setTopLeftPosition (child->getX() + dialWidth, child->getY());
}
