#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "VegaUI.h"

// Scrolling envelope view (LuxeVerb-style): input/sidechain level, threshold, and what the
// envelope is doing to the wet level or decay. Styled like the Vega analyser screen.
class EnvelopeView : public juce::Component
{
public:
    explicit EnvelopeView(StudioReverbAudioProcessor& p) : proc(p) { levels.fill(-100.0f); factors.fill(1.0f); }
    void push(float levelDb, float factor);
    void paint(juce::Graphics& g) override;

private:
    static constexpr int historySize = 220;
    StudioReverbAudioProcessor& proc;
    std::array<float, historySize> levels {}, factors {};
    int head = 0;
};

class StudioReverbAudioProcessorEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit StudioReverbAudioProcessorEditor(StudioReverbAudioProcessor&);
    ~StudioReverbAudioProcessorEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;

    static constexpr int W = 1080, H = 600;

private:
    void timerCallback() override;

    StudioReverbAudioProcessor& proc;
    VegaLookAndFeel lnf;

    // INPUT
    vegaui::Knob wetGain, lowCut, highCut;
    // REVERB
    vegaui::Knob decay, size, brightness, diffusion, character, predelay, modAmp, modFreq;
    vegaui::Toggle reverbOn, hq;
    vegaui::Choice freeze;
    // PITCH
    vegaui::Toggle pitchOn;
    vegaui::Knob pitch, pitchFb;
    // OUTPUT
    vegaui::Knob dry, wet, width, peakFreq, peakGain, peakQ;
    vegaui::Toggle limiter;
    // ENVELOPE
    vegaui::Choice envMode;
    vegaui::Toggle sidechain;
    vegaui::Knob threshold, scale, attack, release;

    vegaui::StereoMeter meter;
    vegaui::Oled oled;
    EnvelopeView envView;
    juce::TextButton resetButton { "RESET" };

    std::array<int, 6> sectionX {};
    bool limitLed = false, scLed = false;
    juce::Rectangle<int> limitLedArea, scLedArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StudioReverbAudioProcessorEditor)
};
