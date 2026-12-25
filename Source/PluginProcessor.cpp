#include "PluginProcessor.h"
#include "PluginEditor.h"

using P = juce::AudioProcessorValueTreeState;

juce::AudioProcessorValueTreeState::ParameterLayout TrueNoteProcessor::layout()
{
    P::ParameterLayout l;
    auto knob = [&] (const juce::String& id, const juce::String& name, float lo, float hi, float def)
    { l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 2 }, name,
                 juce::NormalisableRange<float> (lo, hi, 1.f), def)); };
    auto choice = [&] (const juce::String& id, const juce::String& name, juce::StringArray items, int def)
    { l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 2 }, name, items, def)); };
    auto toggle = [&] (const juce::String& id, const juce::String& name)
    { l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 2 }, name, false)); };

    juce::StringArray r, s;
    for (auto& x : tn::ranges) r.add (x.name);
    for (auto& x : tn::scales) s.add (x.name);
    choice ("range", "Voice range", r, 7);
    choice ("key", "Key", { "C","C#","D","Eb","E","F","F#","G","Ab","A","Bb","B" }, 0);
    choice ("scale", "Scale", s, 0);
    toggle ("autokey", "Auto Key");
    knob ("speed", "Speed", 0, 100, 70);
    knob ("flex", "Flex Tune", 0, 100, 100);
    knob ("freedom", "Freedom", 0, 100, 20);
    knob ("robot", "Robot", 0, 100, 0);
    knob ("vibspeed", "Vibrato Speed", 0, 100, 50);
    knob ("vibdepth", "Vibrato Depth", 0, 100, 0);
    knob ("mix", "Mix", 0, 100, 100);
    const int degree[] = { 2, 4, 7 };          // default: 3rd, 5th, octave
    for (int i = 0; i < 3; ++i)
    {
        const juce::String n (i + 1);
        toggle ("h" + n + "on", "Harmony " + n + " On");
        choice ("h" + n + "int", "Harmony " + n + " Interval",
                { "Unison (1)","2nd","3rd","4th","5th","6th","7th","Octave (8)" }, degree[i]);
        choice ("h" + n + "dir", "Harmony " + n + " Direction", { "Above", "Below" }, i == 2 ? 1 : 0);
        knob ("h" + n + "pan", "Harmony " + n + " Pan", -100, 100, i == 0 ? -50.f : i == 1 ? 50.f : 0.f);
        knob ("h" + n + "lvl", "Harmony " + n + " Volume", 0, 100, 70);
        l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "h" + n + "gain", 3 }, "Harmony " + n + " Gain (dB)",
                   juce::NormalisableRange<float> (-24.f, 12.f, 0.1f), 0.f));
        l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "h" + n + "pre", 3 }, "Harmony " + n + " Pre Delay (ms)",
                   juce::NormalisableRange<float> (0.f, 200.f, 1.f), 0.f));
    }
    l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "autogain", 3 }, "Harmony Auto Gain", false));
    return l;
}

TrueNoteProcessor::TrueNoteProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "TrueNote", layout())
{
    for (int i = 0; i < 3; ++i)     // cached, so the audio thread never builds strings
    {
        const juce::String n = "h" + juce::String (i + 1);
        auto raw = [&] (const char* s) { return apvts.getRawParameterValue (n + s); };
        hp[i] = { raw ("on"), raw ("int"), raw ("dir"), raw ("pan"), raw ("lvl"), raw ("gain"), raw ("pre") };
    }
}

bool TrueNoteProcessor::isBusesLayoutSupported (const BusesLayout& b) const
{
    const auto in = b.getMainInputChannelSet(), o = b.getMainOutputChannelSet();
    auto ok = [] (const juce::AudioChannelSet& c)
    { return c == juce::AudioChannelSet::mono() || c == juce::AudioChannelSet::stereo(); };
    return ok (in) && ok (o) && in.size() <= o.size();
}

void TrueNoteProcessor::prepareToPlay (double rate, int)
{
    sr = rate;
    decim = juce::jmax (1, (int) (sr / 22000.0));
    hop = (int) (sr * 0.005);
    range = -1;
    for (auto& st : strips) st.line.assign ((size_t) (0.2 * sr) + 4, 0.f);
    const size_t biggest = (size_t) (std::ceil (sr / 65.0) / decim) + 3;
    frame.reserve (biggest * 3); diff.reserve (biggest);
    configureRange ((int) get ("range"));
    setLatencySamples (latency.load());
}

void TrueNoteProcessor::configureRange (int r)
{
    range = r;
    maxPeriod = (int) std::ceil (sr / tn::ranges[r].lo);
    latency = 3 * maxPeriod + 32;
    input.fill (0); comb.fill (0); dry[0].fill (0); dry[1].fill (0);
    for (auto& o : out) o.fill (0);
    now = 0; numMarks = 0; hopCount = 0; voiced = false; targetNote = -1;
    detectedMidi = -1; correction = 0; period = (float) (sr / 200.0);
    misses = 0; pendingMidi = -100; lastTau = 0; candidate = -1; candidateCount = 0; historyPos = 0;
    combDelay = combOldDelay = 0; combFade = 1; combAmount = 0; leadPitch = -1; leadPower = 0;
    for (auto& st : strips)
    {
        std::fill (st.line.begin(), st.line.end(), 0.f);
        st.write = 0; st.pitch = -1; st.gate = st.level = st.power = 0;
    }
    for (int v = 0; v < voices; ++v) { synth[v] = 0; ratio[v] = 1; }
    const int tauMax = maxPeriod / decim + 2;
    frame.assign ((size_t) tauMax * 3, 0.f);
    diff.assign ((size_t) tauMax + 1, 0.f);
}

// YIN pitch detection on a decimated copy of the input
void TrueNoteProcessor::detect()
{
    const int tauMax = (int) diff.size() - 1, w = 2 * tauMax, len = w + tauMax;
    const double rate = sr / decim;
    const int tauMin = juce::jmax (2, (int) (rate / tn::ranges[range].hi));
    if (now < (juce::int64) len * decim) return;

    float found = -1.f;
    float energy = 0;
    for (int i = 0; i < len; ++i)
    {
        float s = 0;
        for (int k = 0; k < decim; ++k) s += input[(size_t) ((now - (juce::int64) (len - i) * decim + k) & wrap)];
        frame[(size_t) i] = s / (float) decim;
        energy += frame[(size_t) i] * frame[(size_t) i];
    }
    if (energy / (float) len >= 1.0e-6f)                            // about -60 dB gate
    {
        float sum = 0; diff[0] = 1;
        for (int t = 1; t <= tauMax; ++t)
        {
            float d = 0;
            for (int i = 0; i < w; ++i) { const float x = frame[(size_t) i] - frame[(size_t) (i + t)]; d += x * x; }
            sum += d;
            diff[(size_t) t] = sum > 0 ? d * (float) t / sum : 1.f;
        }
        int best = -1;
        for (int t = tauMin; t < tauMax; ++t)
            if (diff[(size_t) t] < 0.18f)
            {
                while (t + 1 < tauMax && diff[(size_t) (t + 1)] < diff[(size_t) t]) ++t;
                best = t; break;
            }

        // lowest point close to the previous period: keeps breathy notes and stops octave drops
        if (voiced && lastTau > 0)
        {
            int near = -1;
            for (int t = juce::jmax (tauMin, (int) (lastTau * 0.94f)); t <= juce::jmin (tauMax - 1, (int) std::ceil (lastTau * 1.06f)); ++t)
                if (near < 0 || diff[(size_t) t] < diff[(size_t) near]) near = t;
            if (near >= 0)
            {
                if (best < 0 && diff[(size_t) near] < 0.38f) best = near;
                else if (best > 1.8f * lastTau && best < 2.2f * lastTau && diff[(size_t) near] < 0.25f) best = near;
            }
        }

        if (best >= 0)
        {
            const float a = diff[(size_t) best - 1], b = diff[(size_t) best], c = diff[(size_t) best + 1];
            const float den = a - 2 * b + c;
            const float shift = std::abs (den) > 1.0e-9f ? juce::jlimit (-1.f, 1.f, 0.5f * (a - c) / den) : 0.f;
            const float tau = (float) best + shift;
            const float p = juce::jlimit (8.f, (float) maxPeriod, tau * (float) decim);
            found = 69.f + 12.f * std::log2 ((float) sr / p / 440.f);
            lastTau = tau;
        }
    }

    if (found >= 0)
    {
        misses = 0;
        if (! voiced)
        {
            // two frames must agree before a new phrase starts
            if (std::abs (found - pendingMidi) < 1.f)
            {
                voiced = true; history.fill (found);
                selMidi = offsetAvg = found; targetNote = -1; correction = 0; leadPitch = -1;
                for (auto& st : strips) st.pitch = -1;
            }
            pendingMidi = found;
        }
        else history[(size_t) (historyPos++ % (int) history.size())] = found;
    }
    else
    {
        pendingMidi = -100;
        if (voiced && ++misses > 6) { voiced = false; lastTau = 0; }   // hold 30 ms through dropouts
    }

    if (voiced)
    {
        auto sorted = history;
        std::sort (sorted.begin(), sorted.end());
        detectedMidi = sorted[sorted.size() / 2];
        period = juce::jlimit (8.f, (float) maxPeriod, (float) (sr / (440.0 * std::pow (2.0, (detectedMidi - 69.0) / 12.0))));
    }
}

void TrueNoteProcessor::clearAutoKey()
{
    for (auto& c : chroma) c = 0;
    autoKey = 0; autoScale = 0; keyFrames = 0; evalCount = 0; switchCount = 0; keyLocked = false;
}

// Listens for about 20 s of singing. Once locked, a new key must clearly win for 2 s.
void TrueNoteProcessor::updateAutoKey (float midi)
{
    for (auto& c : chroma) c *= 0.99975f;                      // counted while singing only
    chroma[((juce::roundToInt (midi) % 12) + 12) % 12] += 1.f;
    ++keyFrames;
    if (++evalCount < 50) return;                              // judge every 250 ms
    evalCount = 0;

    static const float maj[] = { 6.35f,2.23f,3.48f,2.33f,4.38f,4.09f,2.52f,5.19f,2.39f,3.66f,2.29f,2.88f };
    static const float mnr[] = { 6.33f,2.68f,3.52f,5.38f,2.60f,3.53f,2.54f,4.75f,3.98f,2.69f,3.34f,3.17f };
    auto score = [&] (int k, int s)
    {
        const float* prof = s == 0 ? maj : mnr;
        float mx = 0, my = 0, xy = 0, xx = 0, yy = 0;
        for (int i = 0; i < 12; ++i) { mx += chroma[i] / 12.f; my += prof[i] / 12.f; }
        for (int i = 0; i < 12; ++i)
        {
            const float x = chroma[(i + k) % 12] - mx, y = prof[i] - my;
            xy += x * y; xx += x * x; yy += y * y;
        }
        return xy / std::sqrt (xx * yy + 1.0e-9f);
    };
    float best = -2; int key = 0, scale = 0;
    for (int s = 0; s < 2; ++s)
        for (int k = 0; k < 12; ++k)
            if (const float r = score (k, s); r > best) { best = r; key = k; scale = s; }

    float total = 0; int classes = 0;
    for (auto c : chroma) total += c;
    for (auto c : chroma) classes += c > 0.04f * total ? 1 : 0;
    const float current = score (autoKey, autoScale);

    if (! keyLocked)
    {
        if (keyFrames <= 50 || best > current + 0.05f) { autoKey = key; autoScale = scale; }   // working guess
        keyLocked = keyFrames >= 300 && classes >= 3 && score (autoKey, autoScale) > 0.6f;
        return;
    }
    // relative major / minor hold the same notes, so only the note set matters
    auto notes = [] (int k, int s) { int r = 0; for (int i = 0; i < 12; ++i) if (tn::inScale (i, k, tn::scales[s].mask)) r |= 1 << i; return r; };
    if (notes (key, scale) != notes (autoKey, autoScale) && best > current + 0.08f) ++switchCount;
    else switchCount = 0;
    if (switchCount >= 8) { autoKey = key; autoScale = scale; switchCount = 0; }
}

// pitch-synchronous marks, aligned by waveform similarity
void TrueNoteProcessor::addMark()
{
    const int p = juce::roundToInt (voiced ? period : (float) (sr / 200.0));
    const juce::int64 last = numMarks > 0 ? marks[(numMarks - 1) & 63] : 0;
    juce::int64 next = last + p;
    if (voiced && numMarks > 0)
    {
        float best = -1.0e30f; const int s = p / 5, half = p / 2; juce::int64 pick = next;
        for (int d = -s; d <= s; ++d)
        {
            float c = 0;
            for (int k = -half; k < half; k += 2)
                c += input[(size_t) ((next + d + k) & wrap)] * input[(size_t) ((last + k) & wrap)];
            if (c > best) { best = c; pick = next + d; }
        }
        next = pick;
    }
    marks[numMarks++ & 63] = next;
}

void TrueNoteProcessor::addGrain (int v, double centre)
{
    juce::int64 mark = marks[(numMarks - 1) & 63], prev = 0;
    double bd = 1.0e18;
    for (int i = juce::jmax (0, numMarks - 64); i < numMarks; ++i)
    {
        const double d = std::abs ((double) marks[i & 63] - centre);
        if (d < bd) { bd = d; mark = marks[i & 63]; prev = i > 0 ? marks[(i - 1) & 63] : 0; }
    }
    const int p = juce::jlimit (8, maxPeriod, (int) (mark - prev));
    const juce::int64 dest = (juce::int64) std::llround (centre) + latency.load();
    const float g = 1.f / juce::jmax (1.f, ratio[v]);
    for (int k = -p; k < p; ++k)
    {
        const float win = 0.5f + 0.5f * std::cos (juce::MathConstants<float>::pi * (float) k / (float) p);
        if (dest + k >= now)
            out[v][(size_t) ((dest + k) & wrap)] += g * win * input[(size_t) ((mark + k) & wrap)];
    }
}

void TrueNoteProcessor::processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    if ((int) get ("range") != range) { configureRange ((int) get ("range")); triggerAsyncUpdate(); }

    if (clearKey.exchange (false)) clearAutoKey();

    const int inCh = getTotalNumInputChannels(), outCh = getTotalNumOutputChannels();
    const float robot = get ("robot") / 100.f, speed = get ("speed") / 100.f, flex = get ("flex") / 100.f,
                freedom = get ("freedom") / 100.f * (1.f - robot), mix = get ("mix") / 100.f,
                vibHz = get ("vibspeed") * 0.09f, vibCents = vibHz > 0 ? get ("vibdepth") * 1.2f : 0.f;
    const bool autoOn = get ("autokey") > 0.5f, autoGain = get ("autogain") > 0.5f;

    bool on[3], above[3]; int degree[3]; float volume[3], trim[3], preSamples[3], gl[3], gr[3];
    for (int h = 0; h < 3; ++h)
    {
        on[h] = hp[h].on->load() > 0.5f;
        above[h] = hp[h].dir->load() < 0.5f;
        degree[h] = (int) hp[h].interval->load() + 1;
        volume[h] = hp[h].vol->load() / 100.f;
        trim[h] = juce::Decibels::decibelsToGain (hp[h].gain->load(), -100.f);
        preSamples[h] = hp[h].pre->load() * 0.001f * (float) sr;
        const float a = (hp[h].pan->load() + 100.f) / 200.f * juce::MathConstants<float>::halfPi;
        gl[h] = std::cos (a); gr[h] = std::sin (a);      // hard left / right at -100 / +100
    }

    // Speed 0 = 600 ms glide, 100 = instant. Robot pushes toward instant.
    const float tau = 0.6f * std::pow (1.f - speed, 3.f) * (1.f - robot);
    auto smooth = [this] (float seconds) { return 1.f - std::exp (-1.f / (seconds * (float) sr)); };
    const float kGate = smooth (0.008f), kPower = smooth (0.03f), kDown = smooth (0.005f), kUp = smooth (0.1f),
                kDelay = smooth (0.05f), kComb = smooth (0.015f);

    for (int i = 0; i < buf.getNumSamples(); ++i)
    {
        const float l = inCh > 0 ? buf.getSample (0, i) : 0.f, r = inCh > 1 ? buf.getSample (1, i) : l;
        const auto idx = (size_t) (now & wrap);
        input[idx] = 0.5f * (l + r); dry[0][idx] = l; dry[1][idx] = r;

        if (++hopCount >= hop)
        {
            hopCount = 0;
            detect();
            const float dt = (float) hop / (float) sr;
            if (voiced) selMidi = std::abs (detectedMidi - selMidi) > 1.5f ? detectedMidi
                                  : selMidi + (detectedMidi - selMidi) * (1.f - std::exp (-dt / 0.045f));
            if (autoOn && voiced && misses == 0 && std::abs (detectedMidi - selMidi) < 0.3f) updateAutoKey (selMidi);

            // one key / scale for Auto Tune and Harmony
            const bool listening = autoOn && ! keyLocked;
            const int key = autoOn ? autoKey : (int) get ("key");
            const int scale = listening ? 2 : autoOn ? autoScale : (int) get ("scale");   // 2 = Chromatic
            const int mask = tn::scales[scale].mask;
            // while still listening, harmony uses the best guess so far
            const int harmonyMask = listening ? tn::scales[autoScale].mask : mask;
            shownKey = key; shownScale = scale; shownListening = listening;
            vibPhase = std::fmod (vibPhase + juce::MathConstants<float>::twoPi * vibHz * dt,
                                  juce::MathConstants<float>::twoPi);
            const float vib = std::sin (vibPhase) * vibCents / 100.f;

            if (voiced)
            {
                const int near = tn::nearestNote (selMidi, key, mask);
                const int previous = targetNote;
                if (targetNote < 0 || ! tn::inScale (targetNote, key, mask))
                    targetNote = near;
                else if (near != targetNote && std::abs (selMidi - (float) near) + 0.3f + 0.15f * robot
                                                 < std::abs (selMidi - (float) targetNote))
                {
                    candidateCount = near == candidate ? candidateCount + 1 : 1;
                    candidate = near;
                    if (candidateCount >= (std::abs (selMidi - (float) targetNote) > 1.6f ? 2 : 5)) targetNote = near;
                }
                else candidateCount = 0;
                if (targetNote != previous) { offsetAvg = detectedMidi; candidateCount = 0; }

                offsetAvg += (detectedMidi - offsetAvg) * (1.f - std::exp (-dt / 0.12f));
                const float off = std::abs (offsetAvg - (float) targetNote);
                // Flex: capture window from 5 cents (0) to everything (100)
                const float window = 0.05f + 2.95f * juce::jmax (flex, robot);
                const float capture = juce::jlimit (0.f, 1.f, (window - off) / 0.15f + 1.f);
                // Freedom keeps the singer's vibrato, while the centre of the note stays in tune
                const float movement = freedom * juce::jlimit (-1.f, 1.f, detectedMidi - offsetAvg);
                const float want = capture * ((float) targetNote + movement - detectedMidi);
                const float coeff = tau > 0 ? 1.f - std::exp (-dt / tau) : 1.f;
                correction += (want - correction) * coeff;

                // Robot: blend toward the exact note, with a very short glide between notes
                const float tuned = detectedMidi + correction;
                const float goal = tuned + robot * ((float) targetNote - tuned);
                leadPitch = leadPitch < 0 || robot <= 0 ? goal : leadPitch + (goal - leadPitch) * (1.f - robot * std::exp (-dt / 0.008f));
                ratio[0] = juce::jlimit (0.25f, 4.f, std::pow (2.f, (leadPitch + vib - detectedMidi) / 12.f));

                for (int h = 0; h < 3; ++h)
                {
                    // locked to the same note as Auto Tune, not to the raw voice
                    const int note = targetNote + tn::harmonyOffset (targetNote, key, harmonyMask, degree[h], above[h]);
                    auto& st = strips[h];
                    st.pitch = st.pitch < 0 ? (float) note : st.pitch + ((float) note - st.pitch) * (1.f - std::exp (-dt / 0.015f));
                    const float detune = degree[h] == 1 ? 0.08f * (float) (h - 1) + 0.05f : 0.f; // double effect
                    ratio[h + 1] = juce::jlimit (0.25f, 4.f, std::pow (2.f, (st.pitch + movement + vib + detune - detectedMidi) / 12.f));
                    shownHarmony[(size_t) h] = note;
                }
            }
            else
            {
                correction = 0;
                for (auto& x : ratio) x = 1.f;
                for (auto& x : shownHarmony) x = -1;
            }
            shownInput = voiced ? detectedMidi : -1.f;
            shownTarget = voiced ? (float) targetNote : -1.f;
        }

        const juce::int64 horizon = now - 2 * maxPeriod;
        while ((numMarks == 0 ? 0 : marks[(numMarks - 1) & 63]) + 2 * maxPeriod < now)
            addMark();
        for (int v = 0; v < voices; ++v)
            while (numMarks > 0 && synth[v] <= (double) horizon)
            {
                addGrain (v, synth[v]);
                synth[v] += (voiced ? period : (float) (sr / 200.0)) / ratio[v];
            }

        const auto read = (size_t) ((now - latency.load()) & wrap);
        float lead = out[0][idx]; out[0][idx] = 0;

        // Robot resonance: always running, fades in and out, and crossfades between notes
        if (voiced && targetNote >= 0)
        {
            const float d = (float) (sr / (440.0 * std::pow (2.0, (targetNote - 69) / 12.0)));
            if (combDelay <= 0) combDelay = combOldDelay = d;
            else if (combFade >= 1.f && std::abs (d - combDelay) > 0.01f) { combOldDelay = combDelay; combDelay = d; combFade = 0; }
        }
        combFade = juce::jmin (1.f, combFade + 1.f / (0.02f * (float) sr));
        combAmount += kComb * ((voiced ? 0.75f * robot : 0.f) - combAmount);
        if (combDelay > 0)
        {
            auto tap = [this] (float d)
            {
                const int whole = (int) d; const float f = d - (float) whole;
                return comb[(size_t) ((now - whole) & wrap)] * (1.f - f) + comb[(size_t) ((now - whole - 1) & wrap)] * f;
            };
            const float echo = tap (combOldDelay) * (1.f - combFade) + tap (combDelay) * combFade;
            lead = lead * (1.f - 0.55f * combAmount) + combAmount * echo;
        }
        comb[idx] = lead;

        // ---- harmony: everything below changes the harmony voices only ----
        leadPower += kPower * (lead * lead - leadPower);
        float level[3], total = 0;
        for (int h = 0; h < 3; ++h)
        {
            auto& st = strips[h];
            const float raw = out[h + 1][idx];
            st.power += kPower * (raw * raw - st.power);
            level[h] = volume[h] * trim[h];
            if (autoGain)
            {
                // match each voice to the lead, then place it 6 dB under (at Volume 70, Gain 0)
                const float match = juce::jmin (4.f, std::sqrt (leadPower / (st.power + 1.0e-9f)));
                level[h] *= match * 0.5f / 0.7f;
                if (on[h]) total += 1.44f * level[h] * level[h] * st.power;   // 1.2 pan boost, squared
            }
        }
        // all harmonies together stay at least 3 dB below the lead
        const float limit = autoGain && total > 0.5f * leadPower ? std::sqrt (0.5f * leadPower / total) : 1.f;

        float wetL = lead, wetR = lead;
        for (int h = 0; h < 3; ++h)
        {
            auto& st = strips[h];
            const float goal = level[h] * limit;
            st.level += (goal < st.level ? kDown : kUp) * (goal - st.level);
            st.gate += kGate * ((on[h] && voiced ? 1.f : 0.f) - st.gate);
            const float sample = out[h + 1][idx] * st.gate * st.level; out[h + 1][idx] = 0;

            const int size_ = (int) st.line.size();
            st.line[(size_t) st.write] = sample;
            st.delay += kDelay * (preSamples[h] - st.delay);
            float pos = (float) st.write - st.delay; if (pos < 0) pos += (float) size_;
            const int a = (int) pos % size_; const float f = pos - std::floor (pos);
            const float delayed = st.line[(size_t) a] * (1.f - f) + st.line[(size_t) ((a + 1) % size_)] * f;
            st.write = (st.write + 1) % size_;

            st.gl += kDelay * (gl[h] - st.gl); st.gr += kDelay * (gr[h] - st.gr);
            if (outCh > 1) { wetL += delayed * st.gl * 1.2f; wetR += delayed * st.gr * 1.2f; }
            else wetL += delayed;
        }

        mixSmooth += 0.002f * (mix - mixSmooth);
        buf.setSample (0, i, dry[0][read] + mixSmooth * (wetL - dry[0][read]));
        if (outCh > 1) buf.setSample (1, i, dry[1][read] + mixSmooth * (wetR - dry[1][read]));
        scope[(size_t) (now & (scopeSize - 1))].store (0.5f * (buf.getSample (0, i) + buf.getSample (outCh > 1 ? 1 : 0, i)), std::memory_order_relaxed);
        scopePos.store ((int) ((now + 1) & (scopeSize - 1)), std::memory_order_relaxed);
        ++now;
    }
}

void TrueNoteProcessor::resetToDefaults()
{
    for (auto* p : getParameters())
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->getDefaultValue());
        p->endChangeGesture();
    }
    clearKey = true;          // cleared on the audio thread
}

void TrueNoteProcessor::getStateInformation (juce::MemoryBlock& d)
{
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, d);
}

void TrueNoteProcessor::setStateInformation (const void* d, int n)
{
    if (auto xml = getXmlFromBinary (d, n))
        if (xml->hasTagName (apvts.state.getType())) apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* TrueNoteProcessor::createEditor() { return new TrueNoteEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TrueNoteProcessor(); }
