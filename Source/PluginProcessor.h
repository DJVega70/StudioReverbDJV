#pragma once
#include <JuceHeader.h>
#include "LuxeEngine.h"

class StudioReverbAudioProcessor : public juce::AudioProcessor
{
public:
    StudioReverbAudioProcessor();
    ~StudioReverbAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    juce::AudioProcessorValueTreeState apvts;

    vega::LuxeEngine engine;

    // Output peaks since last read (editor meters)
    std::atomic<float> outPeakL { 0.0f }, outPeakR { 0.0f };
    std::atomic<bool> sidechainConnected { false };

private:
    vega::LuxeParams readParams() const;
    float get(const char* id) const { return apvts.getRawParameterValue(id)->load(); }
    std::vector<std::atomic<float>*> raw;   // cached parameter pointers (see kIds in the .cpp)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StudioReverbAudioProcessor)
};
