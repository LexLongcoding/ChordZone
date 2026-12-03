#include "Theory.h"
#include <cmath>

namespace cz
{
static juce::String u8 (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }

const std::vector<ScaleDef>& scales()
{
    static const std::vector<ScaleDef> s {
        { "Major (Ionian)", {0,2,4,5,7,9,11} }, { "Natural minor (Aeolian)", {0,2,3,5,7,8,10} },
        { "Dorian", {0,2,3,5,7,9,10} }, { "Phrygian", {0,1,3,5,7,8,10} }, { "Lydian", {0,2,4,6,7,9,11} },
        { "Mixolydian", {0,2,4,5,7,9,10} }, { "Locrian", {0,1,3,5,6,8,10} }, { "Harmonic minor", {0,2,3,5,7,8,11} },
        { "Melodic minor", {0,2,3,5,7,9,11} }, { "Major pentatonic", {0,2,4,7,9} }, { "Minor pentatonic", {0,3,5,7,10} },
        { "Blues", {0,3,5,6,7,10} }, { "Whole tone", {0,2,4,6,8,10} }, { "Chromatic", {0,1,2,3,4,5,6,7,8,9,10,11} } };
    return s;
}

const std::vector<QualDef>& quals()
{
    static const std::vector<QualDef> q {
        { "Major", {0,4,7} }, { "Minor", {0,3,7} }, { "Dim", {0,3,6} }, { "Aug", {0,4,8} }, { "Sus2", {0,2,7} },
        { "Sus4", {0,5,7} }, { "7", {0,4,7,10} }, { "Maj7", {0,4,7,11} }, { "m7", {0,3,7,10} },
        { "m7\xe2\x99\xad" "5", {0,3,6,10} }, { "dim7", {0,3,6,9} }, { "6", {0,4,7,9} }, { "m6", {0,3,7,9} },
        { "add9", {0,4,7,14} }, { "Power (5th)", {0,7,12} } };
    return q;
}

struct NameDef { juce::String suffix; std::vector<int> pcs; };
static const std::vector<NameDef>& names()
{
    static const std::vector<NameDef> n {
        {"",{0,4,7}},{"m",{0,3,7}},{u8("\xc2\xb0"),{0,3,6}},{"+",{0,4,8}},{"sus2",{0,2,7}},{"sus4",{0,5,7}},{"7",{0,4,7,10}},
        {"maj7",{0,4,7,11}},{"m7",{0,3,7,10}},{u8("m7\xe2\x99\xad" "5"),{0,3,6,10}},{u8("\xc2\xb0" "7"),{0,3,6,9}},{"m(maj7)",{0,3,7,11}},
        {"+maj7",{0,4,8,11}},{"6",{0,4,7,9}},{"m6",{0,3,7,9}},{"add9",{0,2,4,7}},{"m(add9)",{0,2,3,7}},{"9",{0,2,4,7,10}},
        {"maj9",{0,2,4,7,11}},{"m9",{0,2,3,7,10}},{u8("m9\xe2\x99\xad" "5"),{0,2,3,6,10}},{u8("7\xe2\x99\xad" "9"),{0,1,4,7,10}},
        {u8("m7\xe2\x99\xad" "9"),{0,1,3,7,10}},{u8("m7\xe2\x99\xad" "5\xe2\x99\xad" "9"),{0,1,3,6,10}},{u8("maj7\xe2\x99\xaf" "11"),{0,4,6,7,11}},
        {"m(maj9)",{0,2,3,7,11}},{"+maj9",{0,2,4,8,11}},{"6/9",{0,2,4,7,9}},{"m6/9",{0,2,3,7,9}},{"5",{0,7}},
        {"7sus4",{0,5,7,10}},{u8("\xc2\xb0" "(add9)"),{0,2,3,6}} };
    return n;
}

struct VarDef { const char* id; std::vector<int> k; int needK = -1, needSemi = 0; };
static const std::vector<VarDef>& vars()
{
    static const std::vector<VarDef> v {
        {"tri",{0,2,4}}, {"7",{0,2,4,6}}, {"9",{0,2,4,6,8}}, {"add9",{0,2,4,8}}, {"6",{0,2,4,5}}, {"69",{0,2,4,5,8}},
        {"sus2",{0,1,4},1,2}, {"sus4",{0,3,4},3,5}, {"7sus4",{0,3,4,6},3,5}, {"pow",{0,4,7},4,7} };
    return v;
}

static inline int mod (int a, int m) { return ((a % m) + m) % m; }

juce::String pcName (int pc)
{
    static const char* N[] = { "C", "C\xe2\x99\xaf", "D", "E\xe2\x99\xad", "E", "F", "F\xe2\x99\xaf", "G", "A\xe2\x99\xad", "A", "B\xe2\x99\xad", "B" };
    return u8 (N[mod (pc, 12)]);
}
juce::String noteName (int p) { return pcName (p) + juce::String ((int) std::floor (p / 12.0) - 1); }

//==============================================================================
static int pick (const juce::var& v, const char* key, std::initializer_list<const char*> opts, int def)
{
    auto s = v.getProperty (key, {}).toString();
    int i = 0;
    for (auto* o : opts) { if (s == o) return i; ++i; }
    return def;
}
static double num (const juce::var& v, const char* key, double def)
{
    auto x = v.getProperty (key, {});
    if (x.isVoid() || x.isUndefined()) return def;
    if (x.isString()) return x.toString().isEmpty() ? def : x.toString().getDoubleValue();
    return (double) x;
}
static bool flag (const juce::var& v, const char* key, bool def)
{
    auto x = v.getProperty (key, {});
    return (x.isVoid() || x.isUndefined()) ? def : (bool) x;
}
static int parseInv (const juce::var& x, int def)
{
    auto s = x.toString();
    if (s == "auto") return invAuto;
    if (s == "g") return invGlobal;
    if (s.isEmpty()) return def;
    return juce::jlimit (0, 3, s.getIntValue());
}

Settings Settings::fromVar (const juce::var& v)
{
    Settings S;
    S.key = juce::jlimit (0, 11, (int) num (v, "key", 0));
    {
        auto nm = v.getProperty ("scale", "").toString();
        for (size_t i = 0; i < scales().size(); ++i) if (nm == u8 (scales()[i].name)) S.scale = (int) i;
    }
    S.snap = flag (v, "snap", true);
    S.snapDir = (SnapDir) pick (v, "snapDir", { "nearest", "up", "down" }, 0);
    S.chords = flag (v, "chords", true);
    {
        auto m = v.getProperty ("mode", "Diatonic").toString();
        S.mode = -1;
        for (size_t i = 0; i < quals().size(); ++i) if (m == u8 (quals()[i].name)) S.mode = (int) i;
    }
    S.ext = juce::jlimit (3, 5, (int) num (v, "ext", 3));
    S.voicing = (Voicing) pick (v, "voicing", { "close", "open", "spread" }, 0);
    S.inv = parseInv (v.getProperty ("inv", "0"), 0);
    if (S.inv == invGlobal) S.inv = 0;
    S.oct = juce::jlimit (-2, 2, (int) num (v, "oct", 0));
    S.strum = (StrumDir) pick (v, "strum", { "down", "up", "alt", "random" }, 0);
    S.strumMs = juce::jlimit (1, 500, (int) num (v, "strumMs", 35));
    S.keyStrum = flag (v, "keyStrum", false);
    S.arp = flag (v, "arp", false);
    S.arpPat = (ArpPat) pick (v, "arpPat", { "up", "down", "updown", "played", "random", "chord" }, 0);
    S.arpRate = juce::jlimit (1, 8, (int) num (v, "arpRate", 4));
    S.arpOct = juce::jlimit (1, 3, (int) num (v, "arpOct", 1));
    S.arpGate = (float) juce::jlimit (0.05, 1.0, num (v, "arpGate", 0.6));
    S.latch = flag (v, "latch", false);
    S.bpm = juce::jlimit (40.0, 240.0, num (v, "bpm", 100));
    S.synth = flag (v, "synth", true);
    S.vol = (float) juce::jlimit (0.0, 1.0, num (v, "vol", 0.7));
    S.verb = (float) juce::jlimit (0.0, 1.0, num (v, "verb", 0.28));
    S.bright = (float) juce::jlimit (0.0, 1.0, num (v, "bright", 0.6));
    S.thru = flag (v, "thru", true);
    S.inCh = juce::jlimit (0, 16, (int) num (v, "inCh", 0));
    S.outCh = juce::jlimit (1, 16, (int) num (v, "outCh", 1));
    S.trig = (Trig) pick (v, "trig", { "full", "bass", "noroot", "shell", "r5", "root", "bassonly", "split" }, 0);
    S.plateOnly = flag (v, "plateOnly", false);
    S.plateLen = juce::jlimit (50, 20000, (int) num (v, "plateLen", 1500));

    auto src = v.getProperty ("strumSrc", {});
    if (src.isObject())
    {
        auto t = src.getProperty ("t", "").toString();
        if (t == "pb") S.strumSrcType = 2;
        else if (t == "cc") { S.strumSrcType = 1; S.strumSrcCC = juce::jlimit (0, 127, (int) src.getProperty ("n", 1)); }
    }

    if (auto* arr = v.getProperty ("map", {}).getArray())
    {
        for (int i = 0; i < juce::jmin (12, arr->size()); ++i)
        {
            auto e = (*arr)[i];
            if (! e.isObject()) continue;
            auto id = e.getProperty ("v", "def").toString();
            MapEntry m;
            if (id.startsWith ("q:"))
            {
                auto qn = id.substring (2);
                for (size_t q = 0; q < quals().size(); ++q) if (qn == u8 (quals()[q].name)) m.v = varQualBase + (int) q;
            }
            else
                for (size_t k = 0; k < vars().size(); ++k) if (id == vars()[k].id) m.v = (int) k;
            m.inv = parseInv (e.getProperty ("inv", "g"), invGlobal);
            S.map[(size_t) i] = m;
        }
    }
    return S;
}

//==============================================================================
const std::vector<int>& sc (const Settings& S) { return scales()[(size_t) juce::jlimit (0, (int) scales().size() - 1, S.scale)].steps; }

static bool scHas (const std::vector<int>& s, int pc) { return std::find (s.begin(), s.end(), pc) != s.end(); }

bool inScale (const Settings& S, int p) { return scHas (sc (S), mod (p - S.key, 12)); }

int snapNote (const Settings& S, int n)
{
    if (! S.snap) return n;
    const auto& s = sc (S);
    const int pc = mod (n - S.key, 12);
    if (scHas (s, pc)) return n;
    for (int d = 1; d < 12; ++d)
    {
        const bool up = scHas (s, (pc + d) % 12), dn = scHas (s, (pc - d + 12) % 12);
        if (S.snapDir == SnapDir::up)   { if (up) return n + d; continue; }
        if (S.snapDir == SnapDir::down) { if (dn) return n - d; continue; }
        if (dn) return n - d;
        if (up) return n + d;
    }
    return n;
}

int degNote (const Settings& S, int i, int o, int k)
{
    const auto& s = sc (S);
    const int L = (int) s.size(), t = i + k;
    return S.key + 12 * (o + (int) std::floor ((double) t / L)) + s[(size_t) mod (t, L)];
}

void locate (const Settings& S, int n, int& i, int& o)
{
    const auto& s = sc (S);
    const int rel = n - S.key;
    o = (int) std::floor (rel / 12.0);
    const int pc = rel - 12 * o;
    auto it = std::find (s.begin(), s.end(), pc);
    i = it == s.end() ? -1 : (int) (it - s.begin());
}

bool varTones (const Settings& S, int i, int o, int var, NoteList& out)
{
    out.clear();
    const int root = degNote (S, i, o, 0);
    if (var >= varQualBase)
    {
        const int q = var - varQualBase;
        if (q < 0 || q >= (int) quals().size()) return false;
        for (int x : quals()[(size_t) q].iv) out.push (root + x);
        return true;
    }
    if (var < 0 || var >= (int) vars().size()) return false;
    const auto& v = vars()[(size_t) var];
    if (v.needK >= 0 && degNote (S, i, o, v.needK) - root != v.needSemi) return false;
    for (int k : v.k) out.push (k == 7 ? root + 12 : degNote (S, i, o, k));
    return true;
}

NoteList rawChord (const Settings& S, int root, int mode, int ext)
{
    NoteList r;
    if (mode < 0)
    {
        const int L = (int) sc (S).size();
        int i, o; locate (S, root, i, o);
        if (i < 0 || L > 8) { for (int x : quals()[0].iv) r.push (root + x); return r; }
        const auto& m = S.map[(size_t) juce::jlimit (0, 11, i)];
        if (m.v != varDefault && varTones (S, i, o, m.v, r)) return r;
        r.clear();
        const int ks[] = { 0, 2, 4, 6, 8 };
        for (int k = 0; k < juce::jlimit (1, 5, ext); ++k) r.push (degNote (S, i, o, ks[k]));
        return r;
    }
    const auto& q = quals()[(size_t) juce::jlimit (0, (int) quals().size() - 1, mode)];
    for (int x : q.iv) r.push (root + x);
    return r;
}

int degInv (const Settings& S, int root, int mode)
{
    if (mode >= 0) return S.inv;
    int i, o; locate (S, root, i, o);
    if (i >= 0 && sc (S).size() <= 8 && S.map[(size_t) i].inv != invGlobal) return S.map[(size_t) i].inv;
    return S.inv;
}

static double ctr (const NoteList& a) { double s = 0; for (int x : a) s += x; return s / a.size; }

static NoteList voiceNear (const NoteList& notes, int root, const NoteList& lastVoiced)
{
    if (lastVoiced.empty()) return notes;
    const double target = ctr (lastVoiced);
    NoteList best = notes, v = notes;
    double bd = 1e9;
    for (int r = 0; r < notes.size; ++r)
    {
        for (int sh : { -12, 0, 12 })
        {
            NoteList c = v;
            for (auto& x : c) x += sh;
            if (c[0] < root - 12 || c[c.size - 1] > root + 26) continue;
            double dist = 0;
            for (int x : c) { int mn = 1 << 20; for (int y : lastVoiced) mn = std::min (mn, std::abs (x - y)); dist += mn; }
            const double d = std::abs (ctr (c) - target) + dist * 0.4;
            if (d < bd) { bd = d; best = c; }
        }
        const int first = v[0];
        v.removeAt (0); v.push (first + 12);
    }
    return best;
}

NoteList buildChord (const Settings& S, int root, const BuildOpts& o, NoteList& lastVoiced)
{
    const int mode = o.mode != -999 ? o.mode : S.mode;
    const int ext = o.ext ? o.ext : S.ext;
    const int inv = o.inv != -999 ? o.inv : degInv (S, root, mode);
    NoteList raw = rawChord (S, root, mode, ext);
    raw.sort();
    NoteList out;
    if (S.trig == Trig::root) { out.push (root); return out; }
    if (S.trig == Trig::bassonly) { if (root - 12 >= 0) out.push (root - 12); return out; }
    if (S.trig == Trig::r5)
    {
        int fifth = raw.size >= 3 ? raw[2] : raw[0] + 7;
        for (int x : raw) if ((x - raw[0]) % 12 == 7) { fifth = x; break; }
        const int r0 = raw[0]; raw.clear(); raw.push (r0); raw.push (fifth);
    }
    if (S.trig == Trig::shell)
    {
        NoteList s;
        if (raw.size >= 4) { s.push (raw[0]); s.push (raw[1]); s.push (raw[3]); }
        else for (int k = 0; k < juce::jmin (2, raw.size); ++k) s.push (raw[k]);
        raw = s;
    }
    NoteList notes = raw;
    if (inv == invAuto) notes = voiceNear (notes, root, lastVoiced);
    else if (notes.size > 0)
        for (int k = 0; k < juce::jmax (0, inv) % notes.size; ++k) { const int f = notes[0]; notes.removeAt (0); notes.push (f + 12); }
    notes.sort();
    if (notes.size >= 3)
    {
        if (S.voicing == Voicing::open) notes[1] += 12;
        else if (S.voicing == Voicing::spread) { notes[0] -= 12; notes[notes.size - 1] += 12; }
    }
    if (S.trig == Trig::noroot && notes.size >= 3)
    {
        NoteList f; for (int x : notes) if (mod (x - root, 12) != 0) f.push (x);
        notes = f;
    }
    if (! o.preview) lastVoiced = notes;
    if (S.trig == Trig::bass) notes.push (root - 12 - (S.voicing == Voicing::spread ? 12 : 0));
    for (int x : notes) if (x >= 0 && x <= 127 && ! out.contains (x)) out.push (x);
    out.sort();
    return out;
}

juce::String chordName (int root, const NoteList& notes)
{
    NoteList pcs;
    for (int n : notes) { const int p = mod (n, 12); if (! pcs.contains (p)) pcs.push (p); }
    auto match = [&] (int r) -> const NameDef*
    {
        NoteList k; for (int p : pcs) k.push ((p - r + 12) % 12);
        k.sort();
        for (auto& nd : names())
        {
            if ((int) nd.pcs.size() != k.size) continue;
            bool eq = true;
            for (int i = 0; i < k.size; ++i) if (nd.pcs[(size_t) i] != k[i]) { eq = false; break; }
            if (eq) return &nd;
        }
        return nullptr;
    };
    const int rp = mod (root, 12);
    if (auto* f = match (rp)) return pcName (rp) + f->suffix;
    for (int r : pcs) if (auto* f = match (r)) return pcName (r) + f->suffix + "/" + pcName (rp);
    return pcName (rp) + " (" + juce::String (pcs.size) + " notes)";
}

juce::String nameOf (const Settings& S, int root, int mode, int ext) { return chordName (root, rawChord (S, root, mode, ext)); }
juce::String nameOf (const Settings& S, int root) { return nameOf (S, root, S.mode, S.ext); }
}
