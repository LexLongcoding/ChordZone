#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"

class ChordZoneEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ChordZoneEditor (ChordZoneProcessor&);
    ~ChordZoneEditor() override;
    void resized() override;
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff070a2e)); }

private:
    void timerCallback() override;
    void onUi (const juce::var& m);
    void saveFile (const juce::String& name, const juce::MemoryBlock& data);
    void dragMidi (const juce::String& name, const juce::MemoryBlock& data);
    static std::optional<juce::WebBrowserComponent::Resource> resource (const juce::String& url);

    ChordZoneProcessor& proc;
    std::unique_ptr<juce::WebBrowserComponent> web;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String lastTick;
    int tickCount = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChordZoneEditor)
};
