#pragma once
#include "PluginProcessor.h"

struct CreamLook : juce::LookAndFeel_V4
{
    static inline const juce::Colour cream { 0xfff5efe2 }, panel { 0xffece3d1 }, brown { 0xff77655d },
                                     dark { 0xff3f3530 }, track { 0xffd8ccb8 };
    CreamLook();
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
};

class TrueNoteEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit TrueNoteEditor (TrueNoteProcessor&);
    ~TrueNoteEditor() override { setLookAndFeel (nullptr); }
    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();

private:
    static constexpr int dialWidth = 300;
    using A = juce::AudioProcessorValueTreeState;
    void timerCallback() override { refresh(); }
    void drawDial (juce::Graphics&);
    void addKnob (int, const char*, const char*);
    void addCombo (juce::ComboBox&, const juce::String&);

    TrueNoteProcessor& proc;
    CreamLook look;
    juce::Slider knobs[7];
    juce::Label knobNames[7];
    juce::ComboBox range, key, scale, interval[3], direction[3];
    juce::ToggleButton autoKey { "Auto Key" }, harmonyOn[3];
    juce::Slider pan[3], level[3], gain[3], preDelay[3];
    juce::ToggleButton autoGain { "Harmony Auto Gain" };
    juce::TextButton reset { "Reset" };
    std::vector<std::unique_ptr<A::SliderAttachment>> sa;
    std::vector<std::unique_ptr<A::ComboBoxAttachment>> ca;
    std::vector<std::unique_ptr<A::ButtonAttachment>> ba;
    juce::String note { "--" }, detail { "Waiting for voice" }, keyText;
    float cents = 0.f;
    bool singing = false;
    juce::dsp::FFT fft { 12 };
    std::array<float, 8192> spectrum {};
    std::array<float, 180> curve {};   // smoothed level per angle, 0..1
};
