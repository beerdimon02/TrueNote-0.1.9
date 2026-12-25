#pragma once
#include "Engine.h"

class TrueNoteProcessor : public juce::AudioProcessor, private juce::AsyncUpdater
{
public:
    TrueNoteProcessor();
    ~TrueNoteProcessor() override { cancelPendingUpdate(); }
    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "TrueNote"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.35; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;
    void resetToDefaults();

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<float> shownInput { -1.f }, shownTarget { -1.f };
    static constexpr int scopeSize = 4096;
    std::array<std::atomic<float>, scopeSize> scope {};   // recent output, for the graph
    std::atomic<int> scopePos { 0 };
    double getScopeRate() const { return sr; }
    std::atomic<int> shownKey { 0 }, shownScale { 0 };
    std::atomic<bool> shownListening { false };               // Auto Key not locked yet
    std::array<std::atomic<int>, 3> shownHarmony { -1, -1, -1 };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    float get (const juce::String& id) const { return apvts.getRawParameterValue (id)->load(); }
    void handleAsyncUpdate() override { setLatencySamples (latency.load()); }
    void configureRange (int);
    void detect();
    void updateAutoKey (float midi);
    void addMark();
    void addGrain (int voice, double centre);

    static constexpr int size = 1 << 16, wrap = size - 1, voices = 4;
    std::array<float, size> input {}, dry[2] {}, comb {};
    std::array<float, size> out[voices] {};
    double sr = 44100.0, synth[voices] {};
    juce::int64 now = 0, marks[64] {};
    int numMarks = 0, range = -1, maxPeriod = 512, decim = 2, hop = 256, hopCount = 0;
    std::atomic<int> latency { 0 };
    float period = 256.f, detectedMidi = -1.f, offsetAvg = 0.f, selMidi = 0.f, correction = 0.f, ratio[voices] { 1,1,1,1 };
    float vibPhase = 0.f, mixSmooth = 1.f;
    int targetNote = -1;
    bool voiced = false;
    std::vector<float> frame, diff;

    // pitch tracker: short history + hold time, so one bad frame cannot move the note
    std::array<float, 5> history {};
    int historyPos = 0, misses = 0, candidate = -1, candidateCount = 0;
    float pendingMidi = -100.f, lastTau = 0.f;

    // Auto Key (one result shared by Auto Tune and Harmony)
    float chroma[12] {};
    int autoKey = 0, autoScale = 0, keyFrames = 0, evalCount = 0, switchCount = 0;
    bool keyLocked = false;
    std::atomic<bool> clearKey { false };
    void clearAutoKey();

    // robot resonance
    float combDelay = 0.f, combOldDelay = 0.f, combFade = 1.f, combAmount = 0.f, leadPitch = -1.f;

    // harmony strips
    struct Params { std::atomic<float>* on, *interval, *dir, *pan, *vol, *gain, *pre; } hp[3] {};
    struct Strip
    {
        std::vector<float> line;          // pre-delay buffer
        int write = 0;
        float pitch = -1.f, gate = 0.f, level = 0.f, delay = 0.f, power = 0.f, gl = 1.f, gr = 0.f;
    } strips[3];
    float leadPower = 0.f;
};
