#include "PluginEditor.h"
#include <cstdio>
#include <map>

static float hz (const std::vector<float>& x, double sr)   // autocorrelation peak
{
    const int a = (int) x.size() / 2, n = 8192; double best = -1e18; int bt = 100; std::vector<double> c (700);
    for (int t = 60; t < 650; ++t) { double s = 0; for (int i = 0; i < n; ++i) s += x[a+i] * x[a+i+t]; c[t] = s; if (s > best) best = s; }
    for (int t = 61; t < 649; ++t) if (c[t] > 0.9 * best && c[t] >= c[t-1] && c[t] >= c[t+1]) { bt = t; break; }
    const double d = c[bt-1] - 2*c[bt] + c[bt+1];
    return (float) (sr / (bt + 0.5 * (c[bt-1] - c[bt+1]) / d));
}

using M = std::map<juce::String, float>;

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const double sr = 48000;
    auto run = [&] (std::map<juce::String, float> set, std::vector<float>* right = nullptr)
    {
        TrueNoteProcessor p;
        for (auto& kv : set) { auto* q = p.apvts.getParameter (kv.first); q->setValueNotifyingHost (q->convertTo0to1 (kv.second)); }
        p.setRateAndBufferSizeDetails (sr, 256); p.prepareToPlay (sr, 256);
        std::vector<float> outL; double ph = 0; juce::MidiBuffer mb;
        for (int b = 0; b < 400; ++b)
        {
            juce::AudioBuffer<float> buf (2, 256);
            for (int i = 0; i < 256; ++i)
            {
                ph += 2 * juce::MathConstants<double>::pi * 228.0 / sr;   // 37 cents sharp of A3
                float s = 0; for (int k = 1; k <= 8; ++k) s += (float) (std::sin (k * ph) / k) * 0.2f;
                buf.setSample (0, i, s); buf.setSample (1, i, s);
            }
            p.processBlock (buf, mb);
            for (int i = 0; i < 256; ++i) { outL.push_back (buf.getSample (0, i)); if (right) right->push_back (buf.getSample (1, i)); }
        }
        return outL;
    };
    auto rms = [] (const std::vector<float>& x) { double s = 0; for (size_t i = x.size()/2; i < x.size(); ++i) s += x[i]*x[i]; return std::sqrt (s / (x.size()/2)); };

    printf ("input 228.0 Hz\n");
    printf ("speed100 %.1f (want 220.0)\n", hz (run ({{"speed",100},{"freedom",0}}), sr));
    printf ("flex0    %.1f (want 228)\n",   hz (run ({{"speed",100},{"flex",0},{"freedom",0}}), sr));
    printf ("free100  %.1f (want 220: Freedom now keeps vibrato, not a wrong centre)\n",   hz (run ({{"speed",100},{"freedom",100}}), sr));
    printf ("mix0     %.1f (want 228)\n",   hz (run ({{"mix",0}}), sr));
    printf ("robot100 %.1f rms %.3f\n",     hz (run ({{"robot",100}}), sr), rms (run ({{"robot",100}})));
    std::vector<float> r;
    auto l = run ({{"h1on",1},{"h1int",7},{"h1pan",-100}}, &r);
    printf ("pan -100: L %.3f R %.3f (L must be larger)\n", rms (l), rms (r));
    r.clear(); l = run ({{"h1on",1},{"h1int",7},{"h1pan",100}}, &r);
    printf ("pan +100: L %.3f R %.3f (R must be larger)\n", rms (l), rms (r));

    // ---- harmony controls ----
    {
        std::vector<float> r0, r1;
        const M base { {"speed",100}, {"h1on",1}, {"h1int",2}, {"h1pan",-100} };
        auto with = [&] (M extra) { M m = base; for (auto& kv : extra) m[kv.first] = kv.second; return m; };
        r0.clear(); auto none = run ({{"speed",100}}, &r0);
        auto lead = rms (none);
        auto harmonyOnly = [&] (const M& m)           // hard-left harmony, so L minus lead = harmony
        {
            std::vector<float> right; auto left = run (m, &right);
            double leak = 0; for (size_t i = 0; i < right.size(); ++i) leak = std::max (leak, (double) std::abs (right[i] - r0[i]));
            if (leak > 1.0e-6) printf ("FAIL: lead changed by %g\n", leak);
            for (size_t i = 0; i < left.size(); ++i) left[i] -= none[i];
            return left;
        };
        auto db = [&] (double x) { return 20 * std::log10 (x / lead + 1e-12); };
        printf ("harmony pitch %.1f Hz (3rd above A3 in C major = 261.6)\n", hz (harmonyOnly (base), sr));
printf ("harmony vs lead, default      %.1f dB\n", db (rms (harmonyOnly (base))));
        printf ("harmony vs lead, volume 35    %.1f dB\n", db (rms (harmonyOnly (with ({{"h1lvl",35}})))));
        printf ("harmony vs lead, gain +12     %.1f dB\n", db (rms (harmonyOnly (with ({{"h1gain",12}})))));
        printf ("auto gain, gain +12 vol 100   %.1f dB (want <= -3)\n",
                db (rms (harmonyOnly (with ({{"h1gain",12}, {"h1lvl",100}, {"autogain",1}})))));
        {   // three voices flat out: the sum must stay under the lead
            M m { {"speed",100}, {"autogain",1} };
            for (int i = 1; i <= 3; ++i) { const juce::String n ("h" + juce::String (i)); m[n+"on"] = 1; m[n+"gain"] = 12; m[n+"lvl"] = 100; m[n+"pan"] = -100; }
            std::vector<float> right; auto left = run (m, &right);
            for (size_t i = 0; i < left.size(); ++i) left[i] -= none[i];
            printf ("auto gain, 3 voices flat out  %.1f dB (want <= -3)\n", db (rms (left)));
        }
        auto onset = [] (const std::vector<float>& x) { size_t i = 0; while (i < x.size() && std::abs (x[i]) < 0.02f) ++i; return (double) i; };
        const double d0 = onset (harmonyOnly (base)), d1 = onset (harmonyOnly (with ({{"h1pre",100}})));
        printf ("pre delay 100 ms -> harmony starts %.1f ms later\n", (d1 - d0) / sr * 1000);
    }

    TrueNoteProcessor p;
    p.apvts.getParameter ("speed")->setValueNotifyingHost (0.f);
    p.resetToDefaults();
    printf ("reset speed=%.0f (want 70)\n", p.apvts.getRawParameterValue ("speed")->load());

    if (argc > 1)
    {
        std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
        p.setRateAndBufferSizeDetails (sr, 256); p.prepareToPlay (sr, 256);
        double ph = 0; juce::MidiBuffer mb;
        for (int b = 0; b < 200; ++b)
        {
            juce::AudioBuffer<float> buf (2, 256);
            for (int i = 0; i < 256; ++i)
            {
                ph += 2 * juce::MathConstants<double>::pi * 223.0 / sr;
                float s = 0; for (int k = 1; k <= 20; ++k) s += (float) (std::sin (k * ph) / k) * (k == 3 || k == 4 ? 0.5f : 0.15f);
                buf.setSample (0, i, s); buf.setSample (1, i, s);
            }
            p.processBlock (buf, mb);
        }
        for (int i = 0; i < 20; ++i) static_cast<TrueNoteEditor*> (e.get())->refresh();
        auto img = e->createComponentSnapshot (e->getLocalBounds());
        juce::File f (argv[1]); f.deleteFile(); juce::FileOutputStream os (f);
        juce::PNGImageFormat().writeImageToStream (img, os);
    }
}
