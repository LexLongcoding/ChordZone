#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Engine.h"

class ChordZoneProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    ChordZoneProcessor();
    ~ChordZoneProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Chord Zone"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // ---- UI bridge (message thread)
    void handleUiMessage (const juce::var& msg);
    std::function<void (const juce::var&)> sendToUi;
    cz::Engine engine;

private:
    void timerCallback() override;
    void pushSettings();
    void pushPattern();
    juce::var buildInit() const;
    juce::var libraryVar() const;
    void writeLibrary (const juce::var& lib);
    static juce::File libraryFile();
    void send (const juce::var& v) { if (sendToUi) sendToUi (v); }

    juce::var settingsVar { new juce::DynamicObject() };
    juce::var patVar, muteVar;
    cz::Settings current;
    juce::String lastChordName;
    bool hasSavedPattern = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChordZoneProcessor)
};
