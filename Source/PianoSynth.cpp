#include "PianoSynth.h"
#include <cmath>

namespace cz
{
static constexpr int tableSize = 4096;

void PianoSynth::prepare (double sampleRate, int maxBlock)
{
    sr = sampleRate;
    table.assign (tableSize + 1, 0.0f);
    const float amps[] = { 0, 1, .52f, .3f, .2f, .13f, .085f, .055f, .035f, .022f, .014f, .009f };
    float pk = 0;
    for (int i = 0; i < tableSize; ++i)
    {
        double s = 0;
        for (int h = 1; h < 12; ++h) s += amps[h] * std::sin (juce::MathConstants<double>::twoPi * h * i / tableSize);
        table[(size_t) i] = (float) s; pk = std::max (pk, std::abs ((float) s));
    }
    for (auto& x : table) x /= pk;          // Web Audio normalises periodic waves to peak 1
    table[tableSize] = table[0];

    for (auto& v : voices) v = Voice {};

    bus.setSize (2, maxBlock); clickBus.setSize (2, maxBlock); wetBuf.setSize (2, maxBlock);

    // same impulse response as the web version: 2.6 s of noise with a (1 - t)^3.4 tail
    const int len = (int) (sr * 2.6);
    juce::AudioBuffer<float> ir (2, len);
    juce::Random r (1234);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < len; ++i)
            ir.setSample (c, i, (r.nextFloat() * 2 - 1) * (float) std::pow (1.0 - (double) i / len, 3.4));
    juce::dsp::ProcessSpec spec { sr, (juce::uint32) maxBlock, 2 };
    reverb.prepare (spec);
    reverb.loadImpulseResponse (std::move (ir), sr, juce::dsp::Convolution::Stereo::yes,
                                juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::yes);
    comp.prepare (spec);
    comp.setThreshold (-14.0f); comp.setRatio (4.0f); comp.setAttack (3.0f); comp.setRelease (250.0f);
}

void PianoSynth::setMix (float v, float w, float b) { vol = v; verb = w; bright = b; }

PianoSynth::Voice* PianoSynth::findFree()
{
    for (auto& v : voices) if (! v.active) return &v;
    Voice* oldest = nullptr;   // steal the oldest releasing voice, else the oldest one
    for (auto& v : voices) if (v.releasing && (! oldest || v.order < oldest->order)) oldest = &v;
    if (! oldest) for (auto& v : voices) if (! oldest || v.order < oldest->order) oldest = &v;
    return oldest;
}

void PianoSynth::noteOn (int p, int velocity)
{
    noteOff (p, true);
    auto* v = findFree();
    *v = Voice {};
    v->active = v->held = true; v->note = p; v->order = ++counter;
    v->f = (float) (440.0 * std::pow (2.0, (p - 69) / 12.0));
    v->vel = velocity / 127.0f;
    v->inc1 = v->f / sr; v->inc2 = v->f * 1.0015 / sr;
    v->ph2 = 0.25;
    v->decay = (float) juce::jlimit (0.7, 6.0, 5.6 - (p - 36) * 0.075);
    v->fc0 = std::min (16000.0f, v->f * (1.5f + 9 * v->vel * bright) + 500 * bright + 300);
    v->fcEnd = std::max (v->f * 1.1f, 180.0f);
    v->peak = 0.13f * (0.2f + v->vel * 0.8f);
    v->bp.set (std::min (9000.0f, v->f * 5), 1.2f, sr);
    v->lp.set (v->fc0, 1.05f, sr);

    int held = 0;  // the web version caps at 56 held voices
    for (auto& x : voices) if (x.active && x.held) ++held;
    if (held > 56)
    {
        Voice* o = nullptr;
        for (auto& x : voices) if (x.active && x.held && (! o || x.order < o->order)) o = &x;
        if (o) noteOff (o->note, true);
    }
}

float PianoSynth::envAt (const Voice& vc) const
{
    const double e = vc.e; const float P = vc.peak, S2 = P * 0.38f;
    if (e <= 0) return 0;
    if (e < .004) return (float) (P * e / .004);
    if (e < .006) return P;
    auto v = [&] (double x) { return S2 + (P - S2) * (float) std::exp (-(x - .006) / .22); };
    if (e < .5) return v (e);
    const float v1 = v (.5);
    return .0001f + (v1 - .0001f) * (float) std::exp (-(e - .5) / (vc.decay / 2.8));
}

void PianoSynth::noteOff (int p, bool fast)
{
    for (auto& v : voices)
        if (v.active && v.held && v.note == p)
        {
            v.held = false; v.releasing = true;
            v.relLevel = envAt (v); v.relAt = v.e;
            v.relTc = fast ? .008 : .11;
            v.stopAt = v.e + (fast ? .06 : .9);
        }
}

void PianoSynth::allOff() { for (auto& v : voices) if (v.active && v.held) noteOff (v.note, true); }

void PianoSynth::click (bool accent) { clickPh = 0; clickInc = (accent ? 1800.0 : 1200.0) / sr; clickE = 0; }

int PianoSynth::activeVoices() const { int n = 0; for (auto& v : voices) n += v.active ? 1 : 0; return n; }

void PianoSynth::render (float* L, float* R, int start, int num)
{
    juce::ignoreUnused (L, R);
    auto* bl = bus.getWritePointer (0); auto* br = bus.getWritePointer (1);
    auto* cl = clickBus.getWritePointer (0);
    const double dt = 1.0 / sr;
    for (auto& v : voices)
    {
        if (! v.active) continue;
        for (int i = start; i < start + num; ++i)
        {
            if (--v.coefCount <= 0)
            {
                v.coefCount = 16;
                float fc = v.fc0;
                if (v.e > .01) fc = v.fcEnd + (v.fc0 - v.fcEnd) * (float) std::exp (-(v.e - .01) / (v.decay / 2.5));
                v.lp.set (fc, 1.05f, sr);
            }
            auto rd = [this] (double ph) { const double x = ph * tableSize; const int k = (int) x; const float fr = (float) (x - k); return table[(size_t) k] + fr * (table[(size_t) k + 1] - table[(size_t) k]); };
            const float osc = rd (v.ph1) + 0.45f * rd (v.ph2);
            v.ph1 += v.inc1; if (v.ph1 >= 1) v.ph1 -= 1;
            v.ph2 += v.inc2; if (v.ph2 >= 1) v.ph2 -= 1;
            float lp, bpo; v.lp.tick (osc, lp, bpo);
            float env = v.releasing ? v.relLevel * (float) std::exp (-(v.e - v.relAt) / v.relTc) : envAt (v);
            float s = lp * env;
            if (v.e < 0.05)
            {
                const float g0 = 0.05f * v.vel;
                const float ng = v.e < 0.04 ? g0 * (float) std::pow (0.0001 / std::max (1e-6f, g0), v.e / 0.04) : 0.0001f;
                float nlp, nb; v.bp.tick (rng.nextFloat() * 2 - 1, nlp, nb);
                s += nb * ng;
            }
            bl[i] += s; br[i] += s;
            v.e += dt;
            if (v.releasing && v.e >= v.stopAt) { v.active = false; break; }
        }
    }
    for (int i = start; i < start + num; ++i)
    {
        if (clickE < 0.06)
        {
            const float g = 0.12f * (float) std::pow (0.0001 / 0.12, std::min (1.0, clickE / 0.05));
            cl[i] += g * (float) std::sin (juce::MathConstants<double>::twoPi * clickPh);
            clickPh += clickInc; clickE += dt;
        }
    }
}

void PianoSynth::finishBlock (juce::AudioBuffer<float>& out)
{
    const int n = out.getNumSamples();
    wetBuf.makeCopyOf (bus, true);
    juce::dsp::AudioBlock<float> wb (wetBuf.getArrayOfWritePointers(), 2, (size_t) n);
    reverb.process (juce::dsp::ProcessContextReplacing<float> (wb));

    const float dry = 1.0f - verb * 0.35f, wet = verb * 0.9f;
    for (int c = 0; c < out.getNumChannels(); ++c)
    {
        auto* o = out.getWritePointer (c);
        const auto* b = bus.getReadPointer (juce::jmin (c, 1));
        const auto* w = wetBuf.getReadPointer (juce::jmin (c, 1));
        const auto* k = clickBus.getReadPointer (0);
        for (int i = 0; i < n; ++i) o[i] = (b[i] * dry + w[i] * wet + k[i]) * vol;
    }
    if (out.getNumChannels() >= 2)
    {
        juce::dsp::AudioBlock<float> ob (out.getArrayOfWritePointers(), 2, (size_t) n);
        comp.process (juce::dsp::ProcessContextReplacing<float> (ob));
    }
    bus.clear(); clickBus.clear();
}
}
