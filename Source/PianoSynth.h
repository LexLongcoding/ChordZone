#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <vector>

namespace cz
{
/** Port of the web version's "built-in piano": two detuned additive oscillators through a
    decaying low-pass, a short band-passed noise "hammer", convolution reverb and a compressor. */
class PianoSynth
{
public:
    void prepare (double sampleRate, int maxBlock);
    void noteOn (int p, int vel);
    void noteOff (int p, bool fast = false);
    void allOff();
    void click (bool accent);
    void setMix (float vol, float verb, float bright);
    void render (float* L, float* R, int start, int num);   // adds into L/R
    void finishBlock (juce::AudioBuffer<float>& buffer);   // reverb + master + compressor over whole block
    int activeVoices() const;
    void ensure (int n)
    {
        if (bus.getNumSamples() >= n) return;
        bus.setSize (2, n, false, true, true); clickBus.setSize (2, n, false, true, true); wetBuf.setSize (2, n, false, true, true);
    }

private:
    struct SVF
    {
        float g = 0, k = 1, a1 = 0, a2 = 0, a3 = 0, ic1 = 0, ic2 = 0;
        void set (float fc, float q, double sr)
        {
            g = (float) std::tan (juce::MathConstants<double>::pi * juce::jlimit (20.0, sr * 0.49, (double) fc) / sr);
            k = 1.0f / q; a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
        }
        // returns {low, band}
        inline void tick (float x, float& lp, float& bp)
        {
            const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2 * v1 - ic1; ic2 = 2 * v2 - ic2; lp = v2; bp = v1;
        }
    };

    struct Voice
    {
        bool active = false, held = false;
        int note = -1; uint64_t order = 0;
        double ph1 = 0, ph2 = 0, inc1 = 0, inc2 = 0;
        double e = 0;                 // seconds since start
        float vel = 0, peak = 0, decay = 1, f = 440, fc0 = 1000, fcEnd = 200;
        bool releasing = false; double relAt = 0, relTc = 0.11, stopAt = 0; float relLevel = 0;
        SVF lp, bp; int coefCount = 0;
    };

    float envAt (const Voice& v) const;
    Voice* findFree();

    double sr = 48000;
    std::vector<float> table;   // one cycle, normalised
    std::array<Voice, 96> voices;
    uint64_t counter = 0;
    juce::Random rng;
    float vol = 0.7f, verb = 0.28f, bright = 0.6f;

    // click
    double clickPh = 0, clickInc = 0, clickE = 1;

    juce::AudioBuffer<float> bus, clickBus;
    juce::dsp::Convolution reverb { juce::dsp::Convolution::NonUniform { 512 } };
    juce::dsp::Compressor<float> comp;
    juce::AudioBuffer<float> wetBuf;
};
}
