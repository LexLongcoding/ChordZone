#include "PluginEditor.h"
#include "BinaryData.h"

using namespace juce;

std::optional<WebBrowserComponent::Resource> ChordZoneEditor::resource (const String& url)
{
    auto path = url.upToFirstOccurrenceOf ("?", false, false).fromLastOccurrenceOf ("/", false, false);
    if (path.isEmpty()) path = "ui.html";
    for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
    {
        if (path != BinaryData::originalFilenames[i]) continue;
        int size = 0;
        auto* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], size);
        WebBrowserComponent::Resource r;
        r.data.resize ((size_t) size);
        std::memcpy (r.data.data(), data, (size_t) size);
        r.mimeType = path.endsWith (".html") ? "text/html" : path.endsWith (".ttf") ? "font/ttf" : "application/octet-stream";
        return r;
    }
    return std::nullopt;
}

ChordZoneEditor::ChordZoneEditor (ChordZoneProcessor& p) : AudioProcessorEditor (p), proc (p)
{
    const auto dataDir = File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("ChordZone").getChildFile ("WebView2");
    dataDir.createDirectory();

    auto opts = WebBrowserComponent::Options()
                    .withBackend (WebBrowserComponent::Options::Backend::webview2)
                    .withWinWebView2Options (WebBrowserComponent::Options::WinWebView2()
                                                 .withUserDataFolder (dataDir)
                                                 .withBackgroundColour (Colour (0xff070a2e))
                                                 .withStatusBarDisabled())
                    .withNativeIntegrationEnabled()
                    .withKeepPageLoadedWhenBrowserIsHidden()
                    .withResourceProvider ([] (const String& u) { return resource (u); })
                    .withEventListener ("cz", [this] (const var& m) { onUi (m); });

    web = std::make_unique<WebBrowserComponent> (opts);
    addAndMakeVisible (*web);
    web->goToURL (WebBrowserComponent::getResourceProviderRoot());

    proc.sendToUi = [this] (const var& v) { if (web) web->emitEventIfBrowserIsVisible ("czOut", v); };

    setResizable (true, true);
    setResizeLimits (720, 480, 2400, 1800);
    setSize (1200, 820);
    startTimerHz (30);
}

ChordZoneEditor::~ChordZoneEditor()
{
    stopTimer();
    proc.sendToUi = nullptr;
}

void ChordZoneEditor::resized() { if (web) web->setBounds (getLocalBounds()); }

void ChordZoneEditor::onUi (const var& m)
{
    const auto t = m.getProperty ("t", "").toString();
    if (t == "saveFile" || t == "dragMidi")
    {
        MemoryOutputStream mo;
        Base64::convertFromBase64 (mo, m.getProperty ("b64", "").toString());
        const auto name = File::createLegalFileName (m.getProperty ("name", "chordzone.mid").toString());
        if (t == "saveFile") saveFile (name, mo.getMemoryBlock());
        else dragMidi (name, mo.getMemoryBlock());
        return;
    }
    proc.handleUiMessage (m);
}

void ChordZoneEditor::saveFile (const String& name, const MemoryBlock& data)
{
    const auto ext = name.fromLastOccurrenceOf (".", true, false);
    chooser = std::make_unique<FileChooser> ("Save " + name,
                                             File::getSpecialLocation (File::userDocumentsDirectory).getChildFile (name),
                                             "*" + ext);
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                          [this, data] (const FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (f == File()) return;
                              const bool ok = f.replaceWithData (data.getData(), data.getSize());
                              auto v = var (new DynamicObject());
                              v.getDynamicObject()->setProperty ("t", "toast");
                              v.getDynamicObject()->setProperty ("msg", ok ? "Saved " + f.getFileName() : "Could not write " + f.getFullPathName());
                              if (web) web->emitEventIfBrowserIsVisible ("czOut", v);
                          });
}

void ChordZoneEditor::dragMidi (const String& name, const MemoryBlock& data)
{
    auto dir = File::getSpecialLocation (File::tempDirectory).getChildFile ("ChordZoneDrag");
    dir.createDirectory();
    auto f = dir.getChildFile (name);
    if (! f.replaceWithData (data.getData(), data.getSize())) return;
    DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
}

void ChordZoneEditor::timerCallback()
{
    auto& e = proc.engine;
    auto v = var (new DynamicObject());
    auto* o = v.getDynamicObject();
    o->setProperty ("t", "tick");
    o->setProperty ("playing", e.uiPlaying.load());
    o->setProperty ("rec", e.uiRecording.load());
    o->setProperty ("metro", e.uiMetro.load());
    o->setProperty ("step", e.uiStep.load());
    o->setProperty ("learning", e.uiLearning.load());
    o->setProperty ("host", e.uiHostPlaying.load());
    o->setProperty ("bpm", e.uiBpm.load());
    o->setProperty ("hostTempo", e.uiHostTempo.load());
    Array<var> keys;
    for (int p = 0; p < 128; ++p) if (e.keyBits[(size_t) (p >> 5)].load() & (1u << (p & 31))) keys.add (p);
    o->setProperty ("keys", keys);
    const auto hits = e.plateHits.exchange (0);
    const auto json = JSON::toString (v, true);
    if (hits != 0 || json != lastTick || ++tickCount >= 15)
    {
        tickCount = 0; lastTick = json;
        o->setProperty ("hits", (int) hits);
        web->emitEventIfBrowserIsVisible ("czOut", v);
    }
}
