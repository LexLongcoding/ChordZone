#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace juce;

static var obj() { return var (new DynamicObject()); }
static var msg (const char* t) { auto v = obj(); v.getDynamicObject()->setProperty ("t", t); return v; }

ChordZoneProcessor::ChordZoneProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", AudioChannelSet::stereo(), true))
{
    patVar = obj(); patVar.getDynamicObject()->setProperty ("bars", 4);
    patVar.getDynamicObject()->setProperty ("notes", Array<var>());
    patVar.getDynamicObject()->setProperty ("chords", Array<var>());
    muteVar = obj();
    current = cz::Settings::fromVar (settingsVar);
    engine.setSettings (current);
    startTimerHz (30);
}

ChordZoneProcessor::~ChordZoneProcessor() { stopTimer(); }

bool ChordZoneProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto o = l.getMainOutputChannelSet();
    return o == AudioChannelSet::stereo() || o == AudioChannelSet::mono();
}

void ChordZoneProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock);
}

void ChordZoneProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    cz::HostInfo hi;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            hi.playing = pos->getIsPlaying();
            if (auto ppq = pos->getPpqPosition()) { hi.ppq = *ppq; hi.hasPpq = true; }
            if (auto b = pos->getBpm()) hi.bpm = *b;
        }
    if (wrapperType == wrapperType_Standalone) { hi.playing = false; hi.bpm = 0; }   // standalone uses its own BPM box
    engine.process (buffer, midi, hi);
}

//==============================================================================
void ChordZoneProcessor::pushSettings()
{
    current = cz::Settings::fromVar (settingsVar);
    engine.setSettings (current);
}

void ChordZoneProcessor::pushPattern()
{
    cz::Pattern p;
    p.bars = jlimit (1, 16, (int) patVar.getProperty ("bars", 4));
    if (auto* arr = patVar.getProperty ("notes", {}).getArray())
        for (auto& n : *arr)
        {
            cz::RNote r;
            r.p = (int) n.getProperty ("p", 60); r.s = (int) n.getProperty ("s", 0);
            r.l = jmax (1, (int) n.getProperty ("l", 1)); r.v = jlimit (1, 127, (int) n.getProperty ("v", 100));
            auto t = n.getProperty ("t", "user").toString();
            r.t = t == "chord" ? 0 : t == "melody" ? 1 : 2;
            p.notes.push_back (r);
        }
    p.mute[0] = (bool) muteVar.getProperty ("chord", false);
    p.mute[1] = (bool) muteVar.getProperty ("melody", false);
    p.mute[2] = (bool) muteVar.getProperty ("user", false);
    engine.setPattern (p);
}

File ChordZoneProcessor::libraryFile()
{
    return File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("ChordZone").getChildFile ("library.json");
}
var ChordZoneProcessor::libraryVar() const
{
    auto v = JSON::parse (libraryFile().loadFileAsString());
    return v.isObject() ? v : obj();
}
void ChordZoneProcessor::writeLibrary (const var& lib)
{
    auto f = libraryFile();
    f.getParentDirectory().createDirectory();
    f.replaceWithText (JSON::toString (lib));
}

var ChordZoneProcessor::buildInit() const
{
    auto v = msg ("init");
    auto* o = v.getDynamicObject();
    o->setProperty ("S", settingsVar);
    o->setProperty ("pat", hasSavedPattern ? patVar : var());
    o->setProperty ("mute", muteVar);
    o->setProperty ("lib", libraryVar());
    o->setProperty ("standalone", wrapperType == wrapperType_Standalone);
    o->setProperty ("plate", lastChordName);
    return v;
}

void ChordZoneProcessor::handleUiMessage (const var& m)
{
    const auto t = m.getProperty ("t", "").toString();
    auto cmd = [this] (cz::UiCmd::Type ty, int id = 0, int a = 0, int b = 0) { engine.pushCommand ({ ty, id, a, b }); };

    if (t == "ready") send (buildInit());
    else if (t == "settings") { if (m.getProperty ("S", {}).isObject()) { settingsVar = m.getProperty ("S", {}); pushSettings(); } }
    else if (t == "pattern")
    {
        if (m.getProperty ("pat", {}).isObject()) { patVar = m.getProperty ("pat", {}); hasSavedPattern = true; }
        if (m.getProperty ("mute", {}).isObject()) muteVar = m.getProperty ("mute", {});
        pushPattern();
    }
    else if (t == "on")      cmd (cz::UiCmd::NoteOn, (int) m.getProperty ("id", 1000), (int) m.getProperty ("n", 60), (int) m.getProperty ("v", 100));
    else if (t == "off")     cmd (cz::UiCmd::NoteOff, (int) m.getProperty ("id", 1000));
    else if (t == "pad")
    {
        const int i = jlimit (0, 11, (int) m.getProperty ("i", 0));
        cmd ((bool) m.getProperty ("on", false) ? cz::UiCmd::PadOn : cz::UiCmd::PadOff, 3000 + i, i);
    }
    else if (t == "plate")   cmd (cz::UiCmd::Plate, 0, (int) m.getProperty ("from", -1), (int) m.getProperty ("to", 0));
    else if (t == "play")    cmd (cz::UiCmd::Play);
    else if (t == "stop")    cmd (cz::UiCmd::Stop);
    else if (t == "rec")     cmd (cz::UiCmd::Rec, 0, (bool) m.getProperty ("on", false) ? 1 : 0);
    else if (t == "metro")   cmd (cz::UiCmd::Metro, 0, (bool) m.getProperty ("on", false) ? 1 : 0);
    else if (t == "panic")   cmd (cz::UiCmd::Panic);
    else if (t == "preview") cmd (cz::UiCmd::Preview, 0, jlimit (0, 127, (int) m.getProperty ("p", 60)));
    else if (t == "learn")   cmd (cz::UiCmd::Learn, 0, (bool) m.getProperty ("on", false) ? 1 : 0);
    else if (t == "releaseUi") cmd (cz::UiCmd::ReleaseUiHeld);
    else if (t == "libSave" || t == "libDelete" || t == "libMerge")
    {
        auto lib = libraryVar();
        auto* o = lib.getDynamicObject();
        const auto name = m.getProperty ("name", "").toString();
        if (t == "libSave" && name.isNotEmpty()) o->setProperty (name, m.getProperty ("data", {}));
        if (t == "libDelete") o->removeProperty (name);
        if (t == "libMerge")
            if (auto* src = m.getProperty ("data", {}).getDynamicObject())
                for (auto& p : src->getProperties()) o->setProperty (p.name, p.value);
        writeLibrary (lib);
        auto r = msg ("lib"); r.getDynamicObject()->setProperty ("lib", lib); send (r);
    }
}

void ChordZoneProcessor::timerCallback()
{
    cz::UiEvt e;
    bool patChanged = false;
    while (engine.popEvent (e))
    {
        if (e.type == cz::UiEvt::Chord)
        {
            const auto& S = current;
            String label;
            if (e.b == 1) label = cz::noteName (e.a);
            else if (e.b == 2) label = cz::nameOf (S, e.a) + " (bass)";
            else if (e.b == 3) label = cz::nameOf (S, e.a, -1, S.ext);
            else label = cz::nameOf (S, e.a);
            StringArray ns; for (int n : e.notes) ns.add (cz::noteName (n));
            const auto keyScale = cz::pcName (S.key) + " " + String (CharPointer_UTF8 (cz::scales()[(size_t) S.scale].name));
            String info;
            if (e.b == 3) info = "Chord pad " + String (e.d + 1) + " in " + keyScale;
            else if (! S.snap) info = "Scale correction off";
            else if (e.c != e.a) info = "Corrected " + cz::noteName (e.c) + String (CharPointer_UTF8 (" \xe2\x86\x92 ")) + cz::noteName (e.a);
            else info = cz::noteName (e.c) + " is in " + keyScale;
            if (e.e) lastChordName = label;
            auto v = msg ("chord"); auto* o = v.getDynamicObject();
            o->setProperty ("name", label);
            o->setProperty ("notes", ns.joinIntoString (String (CharPointer_UTF8 (" \xc2\xb7 "))));
            o->setProperty ("info", info);
            if (e.e) o->setProperty ("plate", label);
            send (v);
        }
        else if (e.type == cz::UiEvt::RecNote)
        {
            auto n = obj(); auto* o = n.getDynamicObject();
            o->setProperty ("p", e.a); o->setProperty ("s", e.b); o->setProperty ("l", e.c); o->setProperty ("v", e.d); o->setProperty ("t", "user");
            if (auto* arr = patVar.getProperty ("notes", {}).getArray()) arr->add (n);
            hasSavedPattern = true; patChanged = true;
            auto v = msg ("recNote"); v.getDynamicObject()->setProperty ("note", n); send (v);
        }
        else if (e.type == cz::UiEvt::Learned)
        {
            auto src = obj();
            if (e.a == 2) src.getDynamicObject()->setProperty ("t", "pb");
            else { src.getDynamicObject()->setProperty ("t", "cc"); src.getDynamicObject()->setProperty ("n", e.b); }
            if (auto* so = settingsVar.getDynamicObject()) so->setProperty ("strumSrc", src);
            pushSettings();
            auto v = msg ("settings"); v.getDynamicObject()->setProperty ("S", settingsVar); v.getDynamicObject()->setProperty ("learned", true); send (v);
        }
    }
    if (patChanged) pushPattern();
}

//==============================================================================
void ChordZoneProcessor::getStateInformation (MemoryBlock& dest)
{
    auto v = obj(); auto* o = v.getDynamicObject();
    o->setProperty ("version", 1);
    o->setProperty ("S", settingsVar);
    o->setProperty ("pat", hasSavedPattern ? patVar : var());
    o->setProperty ("mute", muteVar);
    MemoryOutputStream mo (dest, false);
    mo.writeString (JSON::toString (v, true));
}

void ChordZoneProcessor::setStateInformation (const void* data, int size)
{
    MemoryInputStream mi (data, (size_t) size, false);
    auto v = JSON::parse (mi.readString());
    if (! v.isObject()) return;
    if (v.getProperty ("S", {}).isObject()) settingsVar = v.getProperty ("S", {});
    if (v.getProperty ("pat", {}).isObject()) { patVar = v.getProperty ("pat", {}); hasSavedPattern = true; }
    if (v.getProperty ("mute", {}).isObject()) muteVar = v.getProperty ("mute", {});
    pushSettings(); pushPattern();
    send (buildInit());
}

AudioProcessorEditor* ChordZoneProcessor::createEditor() { return new ChordZoneEditor (*this); }

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ChordZoneProcessor(); }
