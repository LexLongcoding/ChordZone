#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include "Theory.h"
#include "PianoSynth.h"
#include <atomic>

namespace cz
{
struct RNote { int p = 60, s = 0, l = 1, v = 100, t = 2; };   // t: 0 chord, 1 melody, 2 user
struct Pattern
{
    int bars = 4;
    std::vector<RNote> notes;
    bool mute[3] { false, false, false };
};

/** A command from the UI (message thread) to the engine. */
struct UiCmd
{
    enum Type { NoteOn, NoteOff, PadOn, PadOff, Plate, Play, Stop, Rec, Metro, Panic, Preview, Learn, ReleaseUiHeld };
    Type type; int id = 0, a = 0, b = 0;
};

/** A notification from the engine (audio thread) to the message thread. */
struct UiEvt
{
    enum Type { Chord, RecNote, Learned };
    Type type; int a = 0, b = 0, c = 0, d = 0, e = 0;
    NoteList notes;
};

struct HostInfo { bool playing = false, hasPpq = false; double ppq = 0, bpm = 0; };

class Engine
{
public:
    Engine();
    void prepare (double sampleRate, int maxBlock);
    void process (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi, const HostInfo& host);

    // ---- message thread
    void pushCommand (const UiCmd& c);
    void setSettings (const Settings& s);
    void setPattern (const Pattern& p);
    bool popEvent (UiEvt& e);

    // ---- read by the UI at ~30 Hz
    std::atomic<uint32_t> keyBits[4] {};
    std::atomic<int> uiStep { 0 };
    std::atomic<bool> uiPlaying { false }, uiRecording { false }, uiMetro { false }, uiLearning { false }, uiHostPlaying { false };
    std::atomic<uint32_t> plateHits { 0 };
    std::atomic<double> uiBpm { 100 };
    std::atomic<bool> uiHostTempo { false };

private:
    // ---- scheduled events (replace setTimeout in the web version)
    enum EvType { EvStrumOn, EvOff, EvRollOff, EvPreviewOff, EvPlateZone };
    struct Ev { int64_t t; EvType type; int p, v, tag; };
    static constexpr int maxEv = 4096;
    std::array<Ev, maxEv> ev; int nEv = 0;
    void schedule (int64_t t, EvType type, int p, int v = 0, int tag = 0);
    int  earliestEv() const;
    void removeEv (int i) { ev[(size_t) i] = ev[(size_t) --nEv]; }

    struct Held { int id = -1; bool arp = false; NoteList notes; int gen = 0; };
    std::array<Held, 96> held; int heldGen = 0;
    Held* findHeld (int id);
    Held* newHeld (int id);

    struct ArpEntry { int id; NoteList notes; };
    struct ArpMap
    {
        std::array<ArpEntry, 64> e; int n = 0;
        int find (int id) const { for (int i = 0; i < n; ++i) if (e[(size_t) i].id == id) return i; return -1; }
        void set (int id, const NoteList& ns) { int i = find (id); if (i >= 0) e[(size_t) i].notes = ns; else if (n < 64) e[(size_t) n++] = { id, ns }; }
        void erase (int id) { int i = find (id); if (i < 0) return; for (int k = i; k < n - 1; ++k) e[(size_t) k] = e[(size_t) k + 1]; --n; }
        void clear() { n = 0; }
    } arpHeld, latchMap;
    std::array<int, 512> arpSeq {}; int arpLen = 0; bool arpChord = false; int64_t arpIdx = 0; int64_t arpNext = -1;

    // ---- engine state
    Settings S; Pattern pat;
    double sr = 48000; int64_t clock = 0, now = 0, blockStart = 0;
    juce::MidiBuffer* out = nullptr;
    PianoSynth synth; int64_t renderedTo = 0; juce::AudioBuffer<float>* audioOut = nullptr;
    juce::Random rng;
    double bpm = 100;

    int cnt[128] {}; bool sustained[128] {}; bool sustain = false;
    int rollOn[128] {};
    NoteList lastVoiced;
    bool haveLastChord = false; int lastRoot = 0; NoteList lastNotes;
    std::array<int, 16> plateNotes {}; int plateCount = 0;
    bool strokeOn = false; int ctrlZone = -1; int64_t ctrlT = 0;
    bool learning = false, strumAlt = false;

    bool playing = false, recording = false, metro = false, wasHostPlaying = false;
    int curStep = 0, nextStep = 0; int64_t lastStepT = 0, nextStepT = 0;
    bool hostMode = false; int64_t hostNextAbs = 0, hostLastAbs = std::numeric_limits<int64_t>::min();
    struct RecOpen { bool on = false; double s = 0; int v = 0; } recOpen[128];

    // ---- threads
    juce::SpinLock lock;
    Settings pendingS; bool hasPendingS = false;
    Pattern pendingPat; bool hasPendingPat = false;
    juce::AbstractFifo cmdFifo { 1024 }; std::array<UiCmd, 1024> cmdBuf;
    juce::AbstractFifo evtFifo { 512 };  std::array<UiEvt, 512> evtBuf;
    void emit (const UiEvt& e);

    // ---- port of the web engine
    int64_t ms (double m) const { return (int64_t) (m * sr / 1000.0); }
    double stepSamples() const { return sr * 60.0 / bpm / 4.0; }
    int total() const { return pat.bars * 16; }
    void renderTo (int64_t t);
    void midiOut (const juce::MidiMessage& m);
    void outOn (int p, int v, bool roll = false);
    void outOff (int p, bool roll = false);
    void setSustain (bool on);
    void panic();
    void inputOn (int id, int n, int v, const int* padIndex = nullptr);
    void inputOff (int id);
    void arpAdd (int id, const NoteList& notes);
    void arpRemove (int id);
    void rebuildPool();
    void arpTick();
    void updatePlate();
    void zoneOn (int z, int vel);
    void sweep (int from, int to, int vel);
    void ctrlStrum (double v);
    void onMidi (const juce::MidiMessage& m);
    void handleCmd (const UiCmd& c);
    void play(); void stop(); void stopRollNotes(); void toggleRec (bool on);
    void playStep (int st);
    double recPos() const;
    void recOn (int p, int v); void recOff (int p);
};
}
