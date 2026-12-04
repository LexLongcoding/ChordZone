// Offline checks for the Chord Zone engine: feeds MIDI / host transport, inspects MIDI out and audio.
#include "../Source/Engine.h"
#include <iostream>

using namespace cz;
static int fails = 0;
#define CHECK(c, msg) do { if (c) std::cout << "  ok   " << msg << "\n"; else { std::cout << "  FAIL " << msg << "\n"; ++fails; } } while (0)

struct Run
{
    Engine e; double sr = 48000; int bs = 256;
    juce::AudioBuffer<float> buf { 2, 256 };
    std::vector<std::pair<int64_t, juce::MidiMessage>> out; int64_t t = 0; float peak = 0;
    Run (const Settings& s) { e.setSettings (s); e.prepare (sr, bs); }
    void block (juce::MidiBuffer in = {}, HostInfo h = {})
    {
        e.process (buf, in, h);
        for (auto m : in) out.push_back ({ t + m.samplePosition, m.getMessage() });
        peak = std::max (peak, buf.getMagnitude (0, bs));
        t += bs;
    }
    void blocks (int n, HostInfo h = {}) { for (int i = 0; i < n; ++i) { block ({}, h); if (h.playing) h.ppq += bs / sr * h.bpm / 60.0; } }
    std::vector<int> ons() const { std::vector<int> r; for (auto& [tt, m] : out) if (m.isNoteOn()) r.push_back (m.getNoteNumber()); return r; }
    int offs() const { int n = 0; for (auto& [tt, m] : out) n += m.isNoteOff() ? 1 : 0; return n; }
};

static juce::MidiBuffer note (bool on, int n, int v = 100)
{
    juce::MidiBuffer b; b.addEvent (on ? juce::MidiMessage::noteOn (1, n, (juce::uint8) v) : juce::MidiMessage::noteOff (1, n), 10); return b;
}

int main()
{
    std::cout << "Theory\n";
    {
        Settings S; NoteList lv;
        auto c = buildChord (S, 62, {}, lv);          // D in C major -> Dm triad
        CHECK (c.size == 3 && c[0] == 62 && c[1] == 65 && c[2] == 69, "D in C major gives D F A");
        CHECK (chordName (62, c) == "Dm", "named Dm");
        CHECK (snapNote (S, 61) == 60, "C# snaps down to C (nearest, ties down)");
        S.ext = 4; CHECK (nameOf (S, 67) == "G7", "G with 7ths is G7");
        S.ext = 3; S.inv = 1; lv.clear(); c = buildChord (S, 60, {}, lv);
        CHECK (c[0] == 64 && c[2] == 72, "1st inversion of C is E G C");
        juce::var v = juce::JSON::parse (R"({"key":2,"scale":"Dorian","mode":"Diatonic","trig":"bass","inv":"auto","map":[{"v":"7","inv":"g"}],"strumSrc":{"t":"cc","n":1}})");
        auto P = Settings::fromVar (v);
        CHECK (P.key == 2 && P.scale == 2 && P.trig == Trig::bass && P.inv == invAuto && P.map[0].v == 1 && P.strumSrcType == 1, "settings parse from UI JSON");
    }

    std::cout << "MIDI in -> chord out\n";
    {
        Settings S; Run r (S);
        r.block (note (true, 60)); r.blocks (4);
        auto o = r.ons();
        CHECK (o.size() == 3 && o[0] == 60 && o[1] == 64 && o[2] == 67, "C key plays C E G on MIDI out");
        CHECK (r.peak > 0.001f, "built-in piano makes sound");
        r.block (note (false, 60)); r.blocks (2);
        CHECK (r.offs() == 3, "release sends 3 note-offs");
    }

    std::cout << "Strum\n";
    {
        Settings S; S.keyStrum = true; S.strumMs = 20; Run r (S);
        r.block (note (true, 60));
        CHECK (r.ons().size() == 1, "only the first note at once");
        r.blocks (10);
        CHECK (r.ons().size() == 3, "rest arrive after strum delay");
        int64_t t1 = -1, t2 = -1; for (auto& [tt, m] : r.out) if (m.isNoteOn()) { if (t1 < 0) t1 = tt; else if (t2 < 0) t2 = tt; }
        CHECK (std::abs ((t2 - t1) - 960) <= 1, "strum gap is 20 ms (960 samples)");
    }

    std::cout << "Arpeggiator\n";
    {
        Settings S; S.arp = true; S.arpRate = 4; S.bpm = 120; Run r (S);   // 1/16 at 120 = 125 ms
        r.block (note (true, 60)); r.blocks (int (48000 * 0.5 / 256));
        auto o = r.ons();
        CHECK (o.size() >= 4 && o[0] == 60 && o[1] == 64 && o[2] == 67 && o[3] == 60, "arp plays up pattern C E G C");
        r.block (note (false, 60)); const auto n = r.ons().size(); r.blocks (100);
        CHECK (r.ons().size() == n, "arp stops on release");
    }

    std::cout << "Pattern roll follows host\n";
    {
        Settings S; Run r (S);
        Pattern p; p.bars = 1; p.notes = { { 72, 0, 2, 100, 1 }, { 76, 4, 2, 100, 1 } };
        r.e.setPattern (p);
        HostInfo h; h.playing = true; h.hasPpq = true; h.ppq = 0; h.bpm = 120;
        r.blocks (int (48000 * 2.0 / 256) + 1, h);     // one bar at 120 = 2 s
        auto o = r.ons();
        int n72 = 0, n76 = 0; for (int x : o) { n72 += x == 72; n76 += x == 76; }
        CHECK (n72 >= 1 && n76 == 1, "plays both roll notes in one bar");
        int64_t a = -1, b = -1; for (auto& [tt, m] : r.out) if (m.isNoteOn()) { if (m.getNoteNumber() == 72 && a < 0) a = tt; if (m.getNoteNumber() == 76 && b < 0) b = tt; }
        CHECK (a == 0 && std::abs (b - 24000) <= 1, "step 4 lands on beat 2 (24000 samples)");
        HostInfo stopH; r.blocks (40, stopH);
        CHECK (r.ons().size() == o.size() && r.offs() >= (int) o.size(), "host stop silences the roll");
    }

    std::cout << "Recording\n";
    {
        Settings S; S.chords = false; Run r (S);
        Pattern p; p.bars = 1; r.e.setPattern (p);
        r.e.pushCommand ({ UiCmd::Rec, 0, 1 }); r.blocks (2);
        r.block (note (true, 64)); r.blocks (40); r.block (note (false, 64)); r.blocks (2);
        UiEvt ev; bool got = false; while (r.e.popEvent (ev)) if (ev.type == UiEvt::RecNote && ev.a == 64) got = true;
        CHECK (got, "played note recorded into the roll");
    }

    std::cout << "Strum controller learn\n";
    {
        Settings S; Run r (S);
        r.block (note (true, 60)); r.block (note (false, 60));
        r.e.pushCommand ({ UiCmd::Learn, 0, 1 });
        juce::MidiBuffer cc; cc.addEvent (juce::MidiMessage::controllerEvent (1, 1, 0), 0); r.block (cc);
        UiEvt ev; bool learned = false; while (r.e.popEvent (ev)) if (ev.type == UiEvt::Learned && ev.b == 1) learned = true;
        CHECK (learned, "mod wheel learned");
        const auto before = r.ons().size();
        juce::MidiBuffer m1; m1.addEvent (juce::MidiMessage::controllerEvent (1, 1, 0), 0); r.block (m1);
        juce::MidiBuffer m2; m2.addEvent (juce::MidiMessage::controllerEvent (1, 1, 127), 0); r.block (m2); r.blocks (20);
        CHECK (r.ons().size() > before + 3, "moving the wheel strums the plate");
    }

    std::cout << "Global octave\n";
    {
        Settings S; S.oct = 1; Run r (S);
        r.block (note (true, 60)); r.blocks (2);
        auto o = r.ons();
        CHECK (o.size() == 3 && o[0] == 72, "MIDI C4 at octave +1 plays C5 chord");
        r.e.pushCommand ({ UiCmd::PadOn, 3000, 0 }); r.blocks (2);
        o = r.ons(); CHECK (o.size() == 6 && o[3] == 60, "pad I moves up an octave (C4 instead of C3)");
        Settings S2 = S; S2.oct = -1; r.e.setSettings (S2); r.blocks (2);
        CHECK (r.offs() == 6, "changing octave releases held notes");
        r.e.pushCommand ({ UiCmd::Plate, 0, -1, 0 }); r.blocks (2);
        o = r.ons(); CHECK (o.back() == 36, "strum plate starts at C2 at octave -1");
    }

    std::cout << (fails ? "\nFAILED: " : "\nALL PASSED") << (fails ? std::to_string (fails) : "") << "\n";
    return fails ? 1 : 0;
}
