#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <algorithm>

namespace cz
{
/** Fixed-capacity note list: no heap allocation, safe on the audio thread. */
struct NoteList
{
    static constexpr int cap = 32;
    std::array<int, cap> n {};
    int size = 0;

    void push (int v)                 { if (size < cap) n[(size_t) size++] = v; }
    int  operator[] (int i) const     { return n[(size_t) i]; }
    int& operator[] (int i)           { return n[(size_t) i]; }
    int* begin()                      { return n.data(); }
    int* end()                        { return n.data() + size; }
    const int* begin() const          { return n.data(); }
    const int* end() const            { return n.data() + size; }
    bool empty() const                { return size == 0; }
    bool contains (int v) const       { return std::find (begin(), end(), v) != end(); }
    void sort()                       { std::sort (begin(), end()); }
    void clear()                      { size = 0; }
    void removeAt (int i)             { for (int k = i; k < size - 1; ++k) n[(size_t) k] = n[(size_t) k + 1]; --size; }
};

enum class Trig { full, bass, noroot, shell, r5, root, bassonly, split };
enum class Voicing { close, open, spread };
enum class StrumDir { down, up, alt, random };
enum class ArpPat { up, down, updown, played, random, chord };
enum class SnapDir { nearest, up, down };

constexpr int invAuto = -1;     // "auto (voice-lead)"
constexpr int invGlobal = -2;   // chord map: "use default"
constexpr int varDefault = -1;  // chord map: default variation
constexpr int varQualBase = 100;// chord map: 100 + QUAL index = an explicit quality ("q:Name")

struct MapEntry { int v = varDefault; int inv = invGlobal; };

struct Settings
{
    int key = 0, scale = 0;
    bool snap = true; SnapDir snapDir = SnapDir::nearest;
    bool chords = true; int mode = -1;        // -1 = Diatonic, else QUAL index
    int ext = 3; Voicing voicing = Voicing::close; int inv = 0;
    int oct = 0;
    StrumDir strum = StrumDir::down; int strumMs = 35; bool keyStrum = false;
    bool arp = false; ArpPat arpPat = ArpPat::up; int arpRate = 4, arpOct = 1; float arpGate = 0.6f; bool latch = false;
    double bpm = 100;
    bool synth = true; float vol = 0.7f, verb = 0.28f, bright = 0.6f;
    bool thru = true; int inCh = 0, outCh = 1;
    Trig trig = Trig::full;
    bool plateOnly = false; int plateLen = 1500;
    int strumSrcType = 0, strumSrcCC = 1;     // 0 none, 1 CC, 2 pitch bend
    std::array<MapEntry, 12> map {};

    static Settings fromVar (const juce::var& v);
};

struct ScaleDef { const char* name; std::vector<int> steps; };
const std::vector<ScaleDef>& scales();
struct QualDef { const char* name; std::vector<int> iv; };
const std::vector<QualDef>& quals();

juce::String noteName (int p);       // "C♯4"
juce::String pcName (int pc);        // "C♯"

const std::vector<int>& sc (const Settings& S);
bool inScale (const Settings& S, int p);
int  snapNote (const Settings& S, int n);
int  degNote (const Settings& S, int i, int o, int k);
void locate (const Settings& S, int n, int& i, int& o);
bool varTones (const Settings& S, int i, int o, int var, NoteList& out);
NoteList rawChord (const Settings& S, int root, int mode, int ext);
int  degInv (const Settings& S, int root, int mode);

struct BuildOpts { int mode = -999; int ext = 0; int inv = -999; bool preview = false; };
NoteList buildChord (const Settings& S, int root, const BuildOpts& o, NoteList& lastVoiced);

juce::String chordName (int root, const NoteList& notes);
juce::String nameOf (const Settings& S, int root, int mode, int ext);
juce::String nameOf (const Settings& S, int root);
}
