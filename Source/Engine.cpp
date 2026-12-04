#include "Engine.h"
#include <cmath>

namespace cz
{
static inline int mod12 (int a) { return ((a % 12) + 12) % 12; }

Engine::Engine() { pat.notes.reserve (16384); pendingPat.notes.reserve (16384); }

void Engine::prepare (double sampleRate, int maxBlock)
{
    sr = sampleRate;
    synth.prepare (sampleRate, juce::jmax (maxBlock, 4096));
    nEv = 0;
    for (auto& h : held) h = Held {};
    arpHeld.clear(); latchMap.clear(); arpLen = 0; arpNext = -1;
    std::fill (std::begin (cnt), std::end (cnt), 0);
    std::fill (std::begin (rollOn), std::end (rollOn), 0);
    std::fill (std::begin (sustained), std::end (sustained), false);
    updatePlate();
}

//==============================================================================
void Engine::pushCommand (const UiCmd& c)
{
    const auto scope = cmdFifo.write (1);
    if (scope.blockSize1 > 0) cmdBuf[(size_t) scope.startIndex1] = c;
}
void Engine::setSettings (const Settings& s) { const juce::SpinLock::ScopedLockType sl (lock); pendingS = s; hasPendingS = true; }
void Engine::setPattern (const Pattern& p)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    pendingPat.bars = p.bars;
    pendingPat.notes.assign (p.notes.begin(), p.notes.end());
    std::copy (std::begin (p.mute), std::end (p.mute), std::begin (pendingPat.mute));
    hasPendingPat = true;
}
bool Engine::popEvent (UiEvt& e)
{
    const auto scope = evtFifo.read (1);
    if (scope.blockSize1 <= 0) return false;
    e = evtBuf[(size_t) scope.startIndex1];
    return true;
}
void Engine::emit (const UiEvt& e)
{
    const auto scope = evtFifo.write (1);
    if (scope.blockSize1 > 0) evtBuf[(size_t) scope.startIndex1] = e;
}

//==============================================================================
void Engine::schedule (int64_t t, EvType type, int p, int v, int tag)
{
    if (nEv >= maxEv) return;
    ev[(size_t) nEv++] = { t, type, p, v, tag };
}
int Engine::earliestEv() const
{
    int b = -1;
    for (int i = 0; i < nEv; ++i) if (b < 0 || ev[(size_t) i].t < ev[(size_t) b].t) b = i;
    return b;
}
Engine::Held* Engine::findHeld (int id) { for (auto& h : held) if (h.id == id) return &h; return nullptr; }
Engine::Held* Engine::newHeld (int id)
{
    for (auto& h : held) if (h.id < 0) { h = Held {}; h.id = id; h.gen = ++heldGen; return &h; }
    return nullptr;
}

//==============================================================================
void Engine::midiOut (const juce::MidiMessage& m)
{
    if (out) out->addEvent (m, (int) juce::jlimit<int64_t> (0, 1 << 30, now - blockStart));
}

void Engine::outOn (int p, int v, bool roll)
{
    if (p < 0 || p > 127) return;
    const int c = cnt[p];
    if (c > 0) midiOut (juce::MidiMessage::noteOff (S.outCh, p));
    cnt[p] = c + 1; sustained[p] = false;
    midiOut (juce::MidiMessage::noteOn (S.outCh, p, (juce::uint8) juce::jlimit (1, 127, v)));
    if (S.synth) { renderTo (now); synth.noteOn (p, v); }
    if (! roll) recOn (p, v);
}

void Engine::outOff (int p, bool roll)
{
    if (p < 0 || p > 127) return;
    const int c = cnt[p];
    if (c <= 0) return;
    if (c > 1) { cnt[p] = c - 1; return; }
    cnt[p] = 0;
    midiOut (juce::MidiMessage::noteOff (S.outCh, p));
    if (sustain) sustained[p] = true; else { renderTo (now); synth.noteOff (p); }
    if (! roll) recOff (p);
}

void Engine::setSustain (bool on)
{
    sustain = on;
    if (! on)
    {
        renderTo (now);
        for (int p = 0; p < 128; ++p) { if (sustained[p] && cnt[p] == 0) synth.noteOff (p); sustained[p] = false; }
    }
}

void Engine::panic()
{
    for (auto& h : held) if (h.id >= 0) inputOff (h.id);
    arpHeld.clear(); latchMap.clear(); rebuildPool();
    stopRollNotes();
    for (int p = 0; p < 128; ++p) if (cnt[p] > 0) { cnt[p] = 1; outOff (p, true); }
    for (int c = 1; c <= 16; ++c) { midiOut (juce::MidiMessage::allNotesOff (c)); midiOut (juce::MidiMessage::controllerEvent (c, 64, 0)); }
    renderTo (now); synth.allOff();
    std::fill (std::begin (sustained), std::end (sustained), false); sustain = false;
    for (int i = nEv - 1; i >= 0; --i) if (ev[(size_t) i].type != EvRollOff) removeEv (i);
}

//==============================================================================
void Engine::inputOn (int id, int n, int v, const int* padIndex)
{
    if (findHeld (id)) inputOff (id);
    int root; NoteList notes; bool splitLow = false;
    UiEvt ce { UiEvt::Chord };
    if (padIndex)
    {
        const int base = 48 + S.key >= 55 ? 36 + S.key : 48 + S.key;
        const int o = (int) std::round ((base - S.key) / 12.0) + S.oct;   // pads follow the global octave
        root = degNote (S, *padIndex, o, 0);
        BuildOpts bo; bo.mode = -1;
        notes = buildChord (S, root, bo, lastVoiced);
        ce.b = 3; ce.d = *padIndex; ce.c = -1000;
    }
    else
    {
        const int src = n + 12 * S.oct;
        root = snapNote (S, src);
        splitLow = S.trig == Trig::split && src < 60;
        const bool single = ! S.chords || S.trig == Trig::root || splitLow;
        if (single) notes.push (root); else notes = buildChord (S, root, {}, lastVoiced);
        ce.b = single ? 1 : S.trig == Trig::bassonly ? 2 : 0;
        ce.c = src;
    }
    ce.a = root; ce.notes = notes; ce.e = splitLow ? 0 : 1;
    emit (ce);

    auto* h = newHeld (id);
    if (! h) return;
    if (! splitLow) { haveLastChord = true; lastRoot = root; lastNotes = notes; updatePlate(); }
    if (S.plateOnly && ! splitLow) return;
    if (S.arp) { arpAdd (id, notes); h->arp = true; return; }

    NoteList order = notes;
    int mode = S.keyStrum ? (int) S.strum : -1;   // -1 = off
    if (mode == (int) StrumDir::alt) { mode = strumAlt ? (int) StrumDir::up : (int) StrumDir::down; strumAlt = ! strumAlt; }
    if (mode == (int) StrumDir::up) std::reverse (order.begin(), order.end());
    if (mode == (int) StrumDir::random)
        for (int i = order.size - 1; i > 0; --i) std::swap (order[i], order[rng.nextInt (i + 1)]);
    for (int i = 0; i < order.size; ++i)
    {
        const int p = order[i];
        const int vel = juce::jmax (20, v - (mode < 0 ? 0 : i * 4));
        if (mode < 0 || i == 0) { outOn (p, vel); h->notes.push (p); }
        else schedule (now + ms (i * S.strumMs), EvStrumOn, p, vel, h->gen);
    }
}

void Engine::inputOff (int id)
{
    auto* h = findHeld (id);
    if (! h) return;
    const Held r = *h; h->id = -1;
    if (r.arp) { arpRemove (id); return; }
    for (int i = nEv - 1; i >= 0; --i) if (ev[(size_t) i].type == EvStrumOn && ev[(size_t) i].tag == r.gen) removeEv (i);
    for (int p : r.notes) outOff (p);
}

//==============================================================================
void Engine::arpAdd (int id, const NoteList& notes)
{
    if (S.latch && arpHeld.n == 0) latchMap.clear();
    arpHeld.set (id, notes); latchMap.set (id, notes);
    rebuildPool();
    if (arpNext < 0 && arpLen > 0) arpNext = now;
}
void Engine::arpRemove (int id) { arpHeld.erase (id); if (! S.latch) latchMap.erase (id); rebuildPool(); }

void Engine::rebuildPool()
{
    const auto& src = S.latch ? latchMap : arpHeld;
    std::array<int, 512> played {}; int np = 0;
    for (int k = 0; k < src.n; ++k)
        for (int x : src.e[(size_t) k].notes)
        {
            bool has = false; for (int j = 0; j < np; ++j) if (played[(size_t) j] == x) { has = true; break; }
            if (! has && np < 128) played[(size_t) np++] = x;
        }
    auto ex = [&] (const int* a, int na, std::array<int, 512>& r) { int nr = 0; for (int o = 0; o < S.arpOct; ++o) for (int i = 0; i < na; ++i) r[(size_t) nr++] = a[i] + 12 * o; return nr; };
    std::array<int, 512> sorted = played; std::sort (sorted.begin(), sorted.begin() + np);
    std::array<int, 512> up {}; const int nu = ex (sorted.data(), np, up);
    arpChord = false;
    switch (S.arpPat)
    {
        case ArpPat::down:   arpLen = nu; for (int i = 0; i < nu; ++i) arpSeq[(size_t) i] = up[(size_t) (nu - 1 - i)]; break;
        case ArpPat::updown:
            arpLen = 0;
            for (int i = 0; i < nu; ++i) arpSeq[(size_t) arpLen++] = up[(size_t) i];
            if (nu > 2) for (int i = nu - 2; i >= 1; --i) arpSeq[(size_t) arpLen++] = up[(size_t) i];
            break;
        case ArpPat::played: arpLen = ex (played.data(), np, arpSeq); break;
        case ArpPat::chord:  arpLen = nu; for (int i = 0; i < nu; ++i) arpSeq[(size_t) i] = up[(size_t) i]; arpChord = nu > 0; break;
        default:             arpLen = nu; for (int i = 0; i < nu; ++i) arpSeq[(size_t) i] = up[(size_t) i]; break;
    }
    if (arpLen == 0) { arpNext = -1; arpIdx = 0; }
}

void Engine::arpTick()
{
    const double step = sr * 60.0 / bpm / S.arpRate;
    if (now - arpNext > ms (250)) arpNext = now;
    auto fire = [&] (int p, int vel) { outOn (p, vel); schedule (now + (int64_t) (step * S.arpGate), EvOff, p); };
    bool acc;
    if (arpChord)
    {
        ++arpIdx; acc = (arpIdx - 1) % S.arpRate == 0;
        for (int i = 0; i < arpLen; ++i) fire (arpSeq[(size_t) i], acc ? 108 : 88);
    }
    else
    {
        int p;
        if (S.arpPat == ArpPat::random) p = arpSeq[(size_t) rng.nextInt (arpLen)];
        else p = arpSeq[(size_t) (arpIdx++ % arpLen)];
        acc = (arpIdx - 1) % S.arpRate == 0;
        fire (p, acc ? 108 : 88);
    }
    arpNext += (int64_t) step;
}

//==============================================================================
void Engine::updatePlate()
{
    NoteList pcs;
    if (haveLastChord) { for (int n : lastNotes) if (! pcs.contains (n % 12)) pcs.push (n % 12); }
    else for (int x : { 0, 4, 7 }) pcs.push ((x + S.key) % 12);
    plateCount = 0;
    for (int p = 48 + 12 * S.oct; plateCount < 16 && p < 122; ++p) if (pcs.contains (p % 12)) plateNotes[(size_t) plateCount++] = p;
}

void Engine::zoneOn (int z, int vel)
{
    if (z < 0 || z >= plateCount) return;
    const int p = plateNotes[(size_t) z];
    outOn (p, vel);
    schedule (now + ms (S.plateLen), EvOff, p);
    plateHits.fetch_or (1u << z);
}

void Engine::sweep (int from, int to, int vel)
{
    if (from < 0) { zoneOn (to, vel); strokeOn = true; return; }
    const int dir = to > from ? 1 : -1, n = std::abs (to - from);
    // low->high strums only on rising moves, high->low only on falling, alternate/random both ways
    const int pd = S.strum == StrumDir::down ? 1 : S.strum == StrumDir::up ? -1 : 0;
    if ((pd == 1 && dir < 0) || (pd == -1 && dir > 0)) { strokeOn = false; return; }   // silent return = reset
    const int k0 = (! strokeOn && pd != 0) ? 0 : 1;
    strokeOn = true;
    for (int k = k0; k <= n; ++k)
    {
        const int z = from + dir * k, d = (k - k0) * 7;
        if (d == 0) zoneOn (z, vel); else schedule (now + ms (d), EvPlateZone, z, vel);
    }
}

void Engine::ctrlStrum (double v)
{
    const int z = juce::jlimit (0, 15, (int) std::floor (v / 128.0 * 16));
    if (z == ctrlZone) return;
    if (ctrlZone < 0) { ctrlZone = z; ctrlT = now; strokeOn = false; return; }
    const double dt = juce::jmax (4.0, (now - ctrlT) * 1000.0 / sr);
    const double speed = std::abs (z - ctrlZone) / dt;
    ctrlT = now;
    const int vel = (int) std::round (juce::jlimit (60.0, 118.0, 70 + speed * 140));
    sweep (ctrlZone, z, vel);
    ctrlZone = z;
}

//==============================================================================
void Engine::onMidi (const juce::MidiMessage& m)
{
    if (m.isSysEx() || m.isMetaEvent() || m.getRawDataSize() < 1 || m.getRawData()[0] >= 0xF0) return;
    if (S.inCh && m.getChannel() != S.inCh) return;
    const bool isCC = m.isController(), isPB = m.isPitchWheel();
    if (learning && (isCC || isPB))
    {
        if (isCC && m.getControllerNumber() == 64) return;
        S.strumSrcType = isPB ? 2 : 1;
        if (isCC) S.strumSrcCC = m.getControllerNumber();
        learning = false; uiLearning = false; ctrlZone = -1;
        UiEvt e { UiEvt::Learned }; e.a = S.strumSrcType; e.b = S.strumSrcCC; emit (e);
        return;
    }
    if (S.strumSrcType == 1 && isCC && m.getControllerNumber() == S.strumSrcCC) { ctrlStrum (m.getControllerValue()); return; }
    if (S.strumSrcType == 2 && isPB) { ctrlStrum (m.getPitchWheelValue() / 16383.0 * 127.99); return; }
    if (m.isNoteOn()) inputOn (m.getNoteNumber(), m.getNoteNumber(), m.getVelocity());
    else if (m.isNoteOff()) inputOff (m.getNoteNumber());
    else if (isCC)
    {
        if (m.getControllerNumber() == 64) setSustain (m.getControllerValue() >= 64);
        if (S.thru) midiOut (juce::MidiMessage::controllerEvent (S.outCh, m.getControllerNumber(), m.getControllerValue()));
    }
    else if (isPB) { if (S.thru) midiOut (juce::MidiMessage::pitchWheel (S.outCh, m.getPitchWheelValue())); }
    else if (m.isChannelPressure()) { if (S.thru) midiOut (juce::MidiMessage::channelPressureChange (S.outCh, m.getChannelPressureValue())); }
}

//==============================================================================
void Engine::play()
{
    if (playing) return;
    playing = true; curStep = 0; nextStep = 0; nextStepT = now + ms (20); lastStepT = now;
}
void Engine::stop()
{
    playing = false;
    if (recording) toggleRec (false);
    stopRollNotes();
}
void Engine::stopRollNotes()
{
    for (int i = nEv - 1; i >= 0; --i) if (ev[(size_t) i].type == EvRollOff) removeEv (i);
    for (int p = 0; p < 128; ++p) { const int c = rollOn[p]; rollOn[p] = 0; for (int i = 0; i < c; ++i) outOff (p, true); }
}
void Engine::toggleRec (bool on)
{
    recording = on;
    if (recording) { if (! playing && ! hostMode) play(); }
    else for (auto& r : recOpen) r.on = false;
}

void Engine::playStep (int st)
{
    lastStepT = now; curStep = st;
    if (metro && st % 4 == 0 && S.synth) { renderTo (now); synth.click (st % 16 == 0); }
    const double stepS = stepSamples();
    for (const auto& n : pat.notes)
    {
        if (n.s != st || n.t < 0 || n.t > 2 || pat.mute[n.t]) continue;
        outOn (n.p, n.v, true);
        if (n.p >= 0 && n.p < 128) ++rollOn[n.p];
        schedule (now + (int64_t) (n.l * stepS * 0.96), EvRollOff, n.p);
    }
}

double Engine::recPos() const { return curStep + (now - lastStepT) / stepSamples(); }
void Engine::recOn (int p, int v) { if (recording && playing) recOpen[p] = { true, recPos(), v }; }
void Engine::recOff (int p)
{
    auto& o = recOpen[p];
    if (! o.on) return;
    o.on = false;
    const int s = (int) std::lround (o.s) % total();
    double e = recPos(); if (e < o.s) e += total();
    const int l = juce::jmax (1, (int) std::lround (e - o.s));
    for (const auto& n : pat.notes) if (n.p == p && n.s == s) return;
    if (pat.notes.size() < pat.notes.capacity()) pat.notes.push_back ({ p, s, l, o.v, 2 });
    UiEvt ev2 { UiEvt::RecNote }; ev2.a = p; ev2.b = s; ev2.c = l; ev2.d = o.v; emit (ev2);
}

//==============================================================================
void Engine::handleCmd (const UiCmd& c)
{
    switch (c.type)
    {
        case UiCmd::NoteOn:  inputOn (c.id, c.a, c.b); break;
        case UiCmd::NoteOff: inputOff (c.id); break;
        case UiCmd::PadOn:   { const int i = c.a; inputOn (c.id, 0, 100, &i); break; }
        case UiCmd::PadOff:  inputOff (c.id); break;
        case UiCmd::Plate:   sweep (c.a, c.b, 92); if (c.a < 0) { /* new stroke */ } break;
        case UiCmd::Play:    if (! hostMode) { if (playing) stop(); else play(); } break;
        case UiCmd::Stop:    if (! hostMode) stop(); break;
        case UiCmd::Rec:     toggleRec (c.a != 0); break;
        case UiCmd::Metro:   metro = c.a != 0; break;
        case UiCmd::Panic:   panic(); break;
        case UiCmd::Preview: outOn (c.a, 90, true); schedule (now + ms (220), EvPreviewOff, c.a); break;
        case UiCmd::Learn:   learning = c.a != 0; uiLearning = learning; if (! learning) {} break;
        case UiCmd::ReleaseUiHeld:
            for (auto& h : held) if (h.id >= 1000) inputOff (h.id);
            break;
    }
}

void Engine::renderTo (int64_t t)
{
    if (t <= renderedTo) return;
    const int start = (int) (renderedTo - blockStart), num = (int) (t - renderedTo);
    if (num > 0 && audioOut) synth.render (nullptr, nullptr, start, num);
    renderedTo = t;
}

void Engine::process (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi, const HostInfo& host)
{
    const int N = audio.getNumSamples();
    audio.clear();
    synth.ensure (N);
    blockStart = now = renderedTo = clock;
    audioOut = &audio;
    juce::MidiBuffer outBuf;
    out = &outBuf;
    {
        const juce::SpinLock::ScopedTryLockType tl (lock);
        if (tl.isLocked())
        {
            if (hasPendingS)
            {
                const int st = S.strumSrcType, cc = S.strumSrcCC;
                const bool latchWas = S.latch, arpWas = S.arp; const ArpPat patWas = S.arpPat; const int octWas = S.arpOct;
                const bool octChanged = pendingS.oct != S.oct;
                S = pendingS; hasPendingS = false;
                if (octChanged) for (auto& h : held) if (h.id >= 0) inputOff (h.id);   // octave shift releases every held input
                if (learning) { S.strumSrcType = st; S.strumSrcCC = cc; }
                if (arpWas && ! S.arp) { arpHeld.clear(); latchMap.clear(); rebuildPool(); }
                if (latchWas && ! S.latch) { latchMap.clear(); for (int k = 0; k < arpHeld.n; ++k) latchMap.set (arpHeld.e[(size_t) k].id, arpHeld.e[(size_t) k].notes); rebuildPool(); }
                if (patWas != S.arpPat || octWas != S.arpOct || latchWas != S.latch) rebuildPool();
                if (! S.synth) synth.allOff();
                updatePlate();
            }
            if (hasPendingPat)
            {
                pat.bars = pendingPat.bars;
                pat.notes.assign (pendingPat.notes.begin(), pendingPat.notes.end());
                std::copy (std::begin (pendingPat.mute), std::end (pendingPat.mute), std::begin (pat.mute));
                hasPendingPat = false;
                if (nextStep >= total()) nextStep = 0;
            }
        }
    }
    synth.setMix (S.vol, S.verb, S.bright);
    bpm = host.bpm > 0 ? host.bpm : S.bpm;
    uiBpm = bpm; uiHostTempo = host.bpm > 0;


    // host transport: the pattern roll follows the DAW while it plays
    const bool hostPlay = host.playing && host.hasPpq;
    if (hostPlay)
    {
        const double stepS = stepSamples(), s0 = host.ppq * 4.0;
        int64_t first = (int64_t) std::ceil (s0 - 1e-6);
        if (! hostMode) { if (playing) stop(); hostMode = true; playing = true; hostLastAbs = std::numeric_limits<int64_t>::min(); }
        if (hostLastAbs != std::numeric_limits<int64_t>::min() && first <= hostLastAbs)
        {
            if (s0 < (double) hostLastAbs - 1.0) hostLastAbs = first - 1;   // host looped / jumped back
            else first = hostLastAbs + 1;
        }
        hostNextAbs = first;
        nextStepT = blockStart + (int64_t) ((double) (first - s0) * stepS);
    }
    else if (hostMode) { hostMode = false; stop(); }
    uiHostPlaying = hostMode;

    // commands from the UI happen at the start of the block
    {
        const auto scope = cmdFifo.read (cmdFifo.getNumReady());
        for (int i = 0; i < scope.blockSize1; ++i) handleCmd (cmdBuf[(size_t) (scope.startIndex1 + i)]);
        for (int i = 0; i < scope.blockSize2; ++i) handleCmd (cmdBuf[(size_t) (scope.startIndex2 + i)]);
    }

    auto it = midi.cbegin();
    const int64_t end = blockStart + N;
    for (;;)
    {
        int64_t tMidi = it != midi.cend() ? blockStart + (*it).samplePosition : INT64_MAX;
        const int ei = earliestEv();
        int64_t tEv = ei >= 0 ? ev[(size_t) ei].t : INT64_MAX;
        int64_t tArp = (arpNext >= 0 && arpLen > 0) ? arpNext : INT64_MAX;
        int64_t tStep = playing ? nextStepT : INT64_MAX;
        int64_t t = std::min ({ tMidi, tEv, tArp, tStep });
        if (t >= end) break;
        t = std::max (t, now);
        now = t;
        if (tMidi <= t) { onMidi ((*it).getMessage()); ++it; continue; }
        if (tEv <= t)
        {
            const Ev e = ev[(size_t) ei]; removeEv (ei);
            switch (e.type)
            {
                case EvStrumOn:
                    for (auto& h : held) if (h.id >= 0 && h.gen == e.tag) { outOn (e.p, e.v); h.notes.push (e.p); break; }
                    break;
                case EvOff:        outOff (e.p); break;
                case EvPreviewOff: outOff (e.p, true); break;
                case EvPlateZone:  zoneOn (e.p, e.v); break;
                case EvRollOff:
                    if (e.p >= 0 && e.p < 128 && rollOn[e.p] > 0) { --rollOn[e.p]; outOff (e.p, true); }
                    break;
            }
            continue;
        }
        if (tArp <= t) { arpTick(); continue; }
        if (tStep <= t)
        {
            if (hostMode)
            {
                const int tot = total();
                playStep ((int) (((hostNextAbs % tot) + tot) % tot));
                hostLastAbs = hostNextAbs++;
            }
            else
            {
                if (nextStep >= total()) nextStep = 0;
                playStep (nextStep);
                nextStep = (nextStep + 1) % total();
            }
            nextStepT += (int64_t) stepSamples();
            if (! hostMode && now - nextStepT > ms (300)) nextStepT = now;
        }
    }
    now = end;
    renderTo (end);
    synth.finishBlock (audio);
    clock = end;

    midi.swapWith (outBuf);
    out = nullptr; audioOut = nullptr;

    // publish UI state
    uint32_t b[4] {};
    for (int p = 0; p < 128; ++p) if (cnt[p] > 0) b[p >> 5] |= 1u << (p & 31);
    for (int i = 0; i < 4; ++i) keyBits[i] = b[i];
    uiStep = curStep; uiPlaying = playing; uiRecording = recording; uiMetro = metro;
}
}
