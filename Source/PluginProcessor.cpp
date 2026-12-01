#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    // Order must match the enum below.
    const char* const kIds[] = {
        "wetgain", "lowcut", "highcut",
        "reverbon", "decay", "brightness", "size", "diffusion", "character", "predelay", "modamp", "modfreq", "freeze", "hq",
        "pitchon", "pitch", "pitchfb",
        "dry", "wet", "width", "peakfreq", "peakgain", "peakq", "limiter",
        "envmode", "sidechain", "threshold", "scale", "attack", "release"
    };
    enum Id { WetGain, LowCut, HighCut,
              ReverbOn, Decay, Brightness, Size, Diffusion, Character, PreDelay, ModAmp, ModFreq, Freeze, Hq,
              PitchOn, Pitch, PitchFb,
              Dry, Wet, Width, PeakFreq, PeakGain, PeakQ, Limiter,
              EnvMode, Sidechain, Threshold, Scale, Attack, Release, NumIds };
    static_assert(std::size(kIds) == NumIds);

    juce::NormalisableRange<float> skewed(float lo, float hi, float centre, float step = 0.0f)
    {
        juce::NormalisableRange<float> r(lo, hi, step);
        r.setSkewForCentre(centre);
        return r;
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout StudioReverbAudioProcessor::createLayout()
{
    using F = juce::AudioParameterFloat;
    using B = juce::AudioParameterBool;
    using C = juce::AudioParameterChoice;
    using R = juce::NormalisableRange<float>;
    constexpr int v = 2;   // parameter version (LuxeVerb-style engine)
    juce::AudioProcessorValueTreeState::ParameterLayout l;

    // INPUT
    l.add(std::make_unique<F>(juce::ParameterID{ "wetgain", v },   "Wet Gain",   R(-24.0f, 12.0f, 0.1f), 0.0f));
    l.add(std::make_unique<F>(juce::ParameterID{ "lowcut", v },    "Low Cut",    skewed(20.0f, 1000.0f, 150.0f, 1.0f), 120.0f));
    l.add(std::make_unique<F>(juce::ParameterID{ "highcut", v },   "High Cut",   skewed(1000.0f, 20000.0f, 6000.0f, 1.0f), 9000.0f));
    // REVERB
    l.add(std::make_unique<B>(juce::ParameterID{ "reverbon", v },  "Reverb On",  true));
    l.add(std::make_unique<F>(juce::ParameterID{ "decay", v },     "Decay",      skewed(0.1f, 20.0f, 2.5f, 0.01f), 2.5f));
    l.add(std::make_unique<F>(juce::ParameterID{ "brightness", v },"Brightness", R(0.0f, 100.0f, 0.1f), 60.0f));
    l.add(std::make_unique<F>(juce::ParameterID{ "size", v },      "Size",       R(0.0f, 100.0f, 0.1f), 45.0f));
    l.add(std::make_unique<F>(juce::ParameterID{ "diffusion", v }, "Diffusion",  R(0.0f, 100.0f, 0.1f), 70.0f));
    l.add(std::make_unique<F>(juce::ParameterID{ "character", v }, "Character",  R(0.0f, 1.0f, 0.001f), 0.5f));
    l.add(std::make_unique<F>(juce::ParameterID{ "predelay", v },  "Pre-Delay",  skewed(0.0f, 500.0f, 60.0f, 0.1f), 20.0f));
    l.add(std::make_unique<F>(juce::ParameterID{ "modamp", v },    "Mod Amp",    R(0.0f, 100.0f, 0.1f), 30.0f));
    l.add(std::make_unique<F>(juce::ParameterID{ "modfreq", v },   "Mod Freq",   skewed(0.05f, 5.0f, 0.8f, 0.01f), 0.6f));
    l.add(std::make_unique<C>(juce::ParameterID{ "freeze", v },    "Freeze Mode", juce::StringArray{ "Normal", "Freeze", "Sustain" }, 0));
    l.add(std::make_unique<B>(juce::ParameterID{ "hq", v },        "HQ",         true));
    // PITCH
    l.add(std::make_unique<B>(juce::ParameterID{ "pitchon", v },   "Pitch On",   false));
    l.add(std::make_unique<F>(juce::ParameterID{ "pitch", v },     "Pitch Shift", R(-12.0f, 12.0f, 0.01f), 12.0f));
    l.add(std::make_unique<F>(juce::ParameterID{ "pitchfb", v },   "Pitch Feedback", R(0.0f, 100.0f, 0.1f), 40.0f));
    // OUTPUT
    l.add(std::make_unique<F>(juce::ParameterID{ "dry", v },       "Dry",        R(-60.0f, 6.0f, 0.1f), 0.0f));
    l.add(std::make_unique<F>(juce::ParameterID{ "wet", v },       "Wet",        R(-60.0f, 6.0f, 0.1f), -8.0f));
    l.add(std::make_unique<F>(juce::ParameterID{ "width", v },     "Width",      R(0.0f, 2.0f, 0.01f), 1.25f));
    l.add(std::make_unique<F>(juce::ParameterID{ "peakfreq", v },  "Peak Freq",  skewed(100.0f, 16000.0f, 1500.0f, 1.0f), 3000.0f));
    l.add(std::make_unique<F>(juce::ParameterID{ "peakgain", v },  "Peak Gain",  R(-18.0f, 18.0f, 0.1f), 0.0f));
    l.add(std::make_unique<F>(juce::ParameterID{ "peakq", v },     "Peak Q",     skewed(0.3f, 6.0f, 1.0f, 0.01f), 1.0f));
    l.add(std::make_unique<B>(juce::ParameterID{ "limiter", v },   "Wet Limiter", true));
    // ENVELOPE
    l.add(std::make_unique<C>(juce::ParameterID{ "envmode", v },   "Envelope Mode", juce::StringArray{ "Off", "Wet", "Decay" }, 0));
    l.add(std::make_unique<B>(juce::ParameterID{ "sidechain", v }, "Side Chain", false));
    l.add(std::make_unique<F>(juce::ParameterID{ "threshold", v }, "Threshold",  R(-60.0f, 0.0f, 0.1f), -24.0f));
    l.add(std::make_unique<F>(juce::ParameterID{ "scale", v },     "Scale",      R(-1.0f, 1.0f, 0.01f), 0.0f));
    l.add(std::make_unique<F>(juce::ParameterID{ "attack", v },    "Attack",     skewed(0.1f, 100.0f, 5.0f, 0.01f), 1.0f));
    l.add(std::make_unique<F>(juce::ParameterID{ "release", v },   "Release",    skewed(10.0f, 2000.0f, 250.0f, 1.0f), 250.0f));
    return l;
}

StudioReverbAudioProcessor::StudioReverbAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts(*this, nullptr, "STATE", createLayout())
{
    for (auto* id : kIds)
    {
        raw.push_back(apvts.getRawParameterValue(id));
        jassert(raw.back() != nullptr);
    }
}

bool StudioReverbAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    if (layouts.getMainInputChannelSet() != juce::AudioChannelSet::stereo()
        || layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;
    if (layouts.inputBuses.size() > 1)
    {
        const auto sc = layouts.getChannelSet(true, 1);
        return sc.isDisabled() || sc == juce::AudioChannelSet::mono() || sc == juce::AudioChannelSet::stereo();
    }
    return true;
}

vega::LuxeParams StudioReverbAudioProcessor::readParams() const
{
    auto r = [this](Id i) { return raw[(size_t) i]->load(); };
    vega::LuxeParams p;
    p.wetGainDb  = r(WetGain);
    p.lowCut     = r(LowCut);
    p.highCut    = r(HighCut);
    p.reverbOn   = r(ReverbOn) > 0.5f;
    p.decay      = r(Decay);
    p.brightness = r(Brightness) * 0.01f;
    p.size       = r(Size) * 0.01f;
    p.diffusion  = r(Diffusion) * 0.01f;
    p.character  = r(Character);
    p.preDelayMs = r(PreDelay);
    p.modAmp     = r(ModAmp) * 0.01f;
    p.modFreq    = r(ModFreq);
    p.freeze     = juce::roundToInt(r(Freeze));
    p.hq         = r(Hq) > 0.5f;
    p.pitchOn    = r(PitchOn) > 0.5f;
    p.pitchSemis = r(Pitch);
    p.pitchFeedback = r(PitchFb) * 0.01f;
    p.dryDb      = r(Dry);
    p.wetDb      = r(Wet);
    p.width      = r(Width);
    p.peakFreq   = r(PeakFreq);
    p.peakGainDb = r(PeakGain);
    p.peakQ      = r(PeakQ);
    p.limiter    = r(Limiter) > 0.5f;
    p.envMode    = juce::roundToInt(r(EnvMode));
    p.sidechain  = r(Sidechain) > 0.5f;
    p.thresholdDb = r(Threshold);
    p.scale      = r(Scale);
    p.attackMs   = r(Attack);
    p.releaseMs  = r(Release);
    return p;
}

double StudioReverbAudioProcessor::getTailLengthSeconds() const
{
    return engine.tailSeconds(readParams());
}

void StudioReverbAudioProcessor::prepareToPlay(double sr, int)
{
    engine.prepare(sr);   // all memory is allocated here, never in processBlock
}

void StudioReverbAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    auto main = getBusBuffer(buffer, true, 0);
    const int n = main.getNumSamples();
    if (main.getNumChannels() < 2 || n == 0)
        return;

    const float* scL = nullptr;
    const float* scR = nullptr;
    if (getBusCount(true) > 1)
        if (auto* bus = getBus(true, 1); bus != nullptr && bus->isEnabled())
        {
            auto sc = getBusBuffer(buffer, true, 1);
            if (sc.getNumChannels() > 0)
            {
                scL = sc.getReadPointer(0);
                scR = sc.getNumChannels() > 1 ? sc.getReadPointer(1) : scL;
            }
        }
    sidechainConnected.store(scL != nullptr);

    auto* l = main.getWritePointer(0);
    auto* r = main.getWritePointer(1);
    engine.process(l, r, scL, scR, n, readParams());

    // Output peak meters for the editor
    float pl = 0.0f, pr = 0.0f;
    for (int i = 0; i < n; ++i) { pl = std::max(pl, std::abs(l[i])); pr = std::max(pr, std::abs(r[i])); }
    auto atomicMax = [](std::atomic<float>& a, float v)
    {
        float prev = a.load();
        while (prev < v && ! a.compare_exchange_weak(prev, v)) {}
    };
    atomicMax(outPeakL, pl);
    atomicMax(outPeakR, pr);
}

juce::AudioProcessorEditor* StudioReverbAudioProcessor::createEditor()
{
    return new StudioReverbAudioProcessorEditor(*this);
}

void StudioReverbAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary(*xml, destData);
}

void StudioReverbAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(apvts.state.getType()))
            apvts.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new StudioReverbAudioProcessor();
}
