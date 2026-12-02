#include "PluginProcessor.h"
#include "PluginEditor.h"

// ===========================================================================
CleanFeedProcessor::CleanFeedProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout
CleanFeedProcessor::createParameterLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<AudioParameterFloat> (
        ID_SOFT_THR, "Soft threshold",
        NormalisableRange<float> (0.0f, 30.0f, 0.1f), 14.4f));

    layout.add (std::make_unique<AudioParameterFloat> (
        ID_HARD_THR, "Hard threshold",
        NormalisableRange<float> (0.0f, 30.0f, 0.1f), 6.3f));

    layout.add (std::make_unique<AudioParameterFloat> (
        ID_STATIC_THR, "Static threshold",
        NormalisableRange<float> (0.0f, 30.0f, 0.1f), 5.6f));

    layout.add (std::make_unique<AudioParameterFloat> (
        ID_FAST_THR, "Fast threshold",
        NormalisableRange<float> (0.0f, 30.0f, 0.1f), 4.0f));

    layout.add (std::make_unique<AudioParameterFloat> (
        ID_DUCK_THR, "Duck threshold",
        NormalisableRange<float> (-60.0f, 0.0f, 0.5f), -40.0f));

    layout.add (std::make_unique<AudioParameterFloat> (
        ID_DUCK_DEPTH, "Duck depth",
        NormalisableRange<float> (0.0f, 18.0f, 0.5f), 12.0f));

    layout.add (std::make_unique<AudioParameterFloat> (
        ID_BB_THR, "Limiter threshold",
        NormalisableRange<float> (-24.0f, 0.0f, 0.1f), 0.0f));

    layout.add (std::make_unique<AudioParameterFloat> (
        ID_BB_ATTACK, "Limiter attack",
        NormalisableRange<float> (0.0f, 100.0f, 0.5f), 10.0f));

    layout.add (std::make_unique<AudioParameterFloat> (
        ID_BB_RELEASE, "Limiter release",
        NormalisableRange<float> (40.0f, 1000.0f, 1.0f), 200.0f));

    layout.add (std::make_unique<AudioParameterFloat> (
        ID_DEPTH, "Depth",
        NormalisableRange<float> (0.0f, 100.0f, 1.0f), 90.0f));

    // Hold is stored normalised (0..1) and mapped logarithmically to
    // 1…30 minutes, so host automation stays linear in the knob.
    layout.add (std::make_unique<AudioParameterFloat> (
        ID_HOLD, "Hold",
        NormalisableRange<float> (0.0f, 1.0f, 0.001f), 0.3742f,
        AudioParameterFloatAttributes().withStringFromValueFunction (
            [] (float v, int)
            {
                const float minutes = 5.0f * std::pow (120.0f, v);   // 5 min … 10 h
                if (minutes < 60.0f)
                    return juce::String (juce::roundToInt (minutes)) + " min";
                return juce::String (minutes / 60.0f,
                                     minutes < 600.0f ? 1 : 0) + " h";
            })));

    layout.add (std::make_unique<AudioParameterFloat> (
        ID_MIX, "Mix",
        NormalisableRange<float> (0.0f, 100.0f, 0.5f), 100.0f));

    layout.add (std::make_unique<AudioParameterFloat> (
        ID_OUTPUT, "Output",
        NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
        AudioParameterFloatAttributes().withLabel ("dB")));

    layout.add (std::make_unique<AudioParameterChoice> (
        ID_MODE, "Mode",
        StringArray { "Notch", "Broadband", "Hybrid" }, 2));

    layout.add (std::make_unique<AudioParameterBool> (ID_HUM50, "50 Hz", false));
    layout.add (std::make_unique<AudioParameterBool> (ID_LOCK,  "Lock", false));
    layout.add (std::make_unique<AudioParameterBool> (ID_LIVE,  "Live mode", true));
    layout.add (std::make_unique<AudioParameterBool> (ID_SMART, "Smart detector", false));
    layout.add (std::make_unique<AudioParameterBool> (ID_CAPTURE, "Capture", false));
    layout.add (std::make_unique<AudioParameterBool> (ID_HP,    "HP 100", false));
    layout.add (std::make_unique<AudioParameterBool> (ID_BYPASS, "Bypass", false));

    return layout;
}

// ===========================================================================
void CleanFeedProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock,
                    juce::jmax (1, getTotalNumOutputChannels()));
    engine.clearStates();
}

bool CleanFeedProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    const auto& in  = layouts.getMainInputChannelSet();

    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return in == out;
}

// ===========================================================================
void CleanFeedProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                       juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    if (clearRequest_.exchange (false))       engine.clearNotches();
    if (clearHardRequest_.exchange (false))   engine.clearHard();
    if (clearStaticRequest_.exchange (false)) engine.clearStatic();

    engine.setSoftThresholdDb   (apvts.getRawParameterValue (ID_SOFT_THR)->load());
    engine.setHardThresholdDb   (apvts.getRawParameterValue (ID_HARD_THR)->load());
    engine.setStaticThresholdDb (apvts.getRawParameterValue (ID_STATIC_THR)->load());
    engine.setFastThresholdDb   (apvts.getRawParameterValue (ID_FAST_THR)->load());
    engine.setBroadbandThrDb    (apvts.getRawParameterValue (ID_BB_THR)->load());
    engine.setBroadbandAttack   (apvts.getRawParameterValue (ID_BB_ATTACK)->load());
    engine.setBroadbandRelease  (apvts.getRawParameterValue (ID_BB_RELEASE)->load());
    engine.setDuckThresholdDb   (apvts.getRawParameterValue (ID_DUCK_THR)->load());
    engine.setDuckDepthDb       (apvts.getRawParameterValue (ID_DUCK_DEPTH)->load());
    engine.setDepth       (apvts.getRawParameterValue (ID_DEPTH)->load() * 0.01f);
    engine.setHoldMinutes (5.0f * std::pow (120.0f, apvts.getRawParameterValue (ID_HOLD)->load()));
    engine.setOutputTrimDb (apvts.getRawParameterValue (ID_OUTPUT)->load());
    engine.setMix          (apvts.getRawParameterValue (ID_MIX)->load() * 0.01f);
    engine.setHum50       (apvts.getRawParameterValue (ID_HUM50)->load() > 0.5f);
    const bool lockNow = apvts.getRawParameterValue (ID_LOCK)->load() > 0.5f;
    if (lockNow != lastLockState_) { engine.setLocked (lockNow); lastLockState_ = lockNow; }
    engine.setHighPass    (apvts.getRawParameterValue (ID_HP)->load() > 0.5f);
    engine.setMode        ((int) apvts.getRawParameterValue (ID_MODE)->load());
    engine.setLiveMode    (apvts.getRawParameterValue (ID_LIVE)->load() > 0.5f);
    engine.setSmartDetector (apvts.getRawParameterValue (ID_SMART)->load() > 0.5f);
    engine.setCapture      (apvts.getRawParameterValue (ID_CAPTURE)->load() > 0.5f);
    engine.setBypass      (apvts.getRawParameterValue (ID_BYPASS)->load() > 0.5f);

    const int nch = buffer.getNumChannels();
    const int n   = buffer.getNumSamples();

    if (nch > 0 && n > 0)
    {
        float* const* data = buffer.getArrayOfWritePointers();
        engine.process (data, nch, n);
    }

    {
        float spec[kSpecBins];
        engine.copySpectrum (spec);
        for (int i = 0; i < kSpecBins; ++i) spectrum_[(size_t) i].store (spec[i]);
    }

    activity_.store  (engine.getActivity());
    notches_.store   (engine.getActiveNotches());
    softNotches_.store (engine.getSoftNotchCount());
    staticNotches_.store (engine.getStaticNotchCount());
    hardNotches_.store (engine.getHardNotchCount());
    fastNotches_.store (engine.getFastNotchCount());
    bbReduction_.store (engine.getBroadbandReductionDb());
    duckReduction_.store (engine.getDuckReductionDb());
    limiterReduction_.store (engine.getLimiterReductionDb());

    float peak = 0.0f;
    for (int ch = 0; ch < nch; ++ch)
        peak = juce::jmax (peak, buffer.getMagnitude (ch, 0, n));
    inputLevel_.store (peak);
}

// ===========================================================================
juce::AudioProcessorEditor* CleanFeedProcessor::createEditor()
{
    return new CleanFeedEditor (*this);
}

// ===========================================================================
void CleanFeedProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void CleanFeedProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, sizeInBytes));
    if (xml != nullptr && xml->hasTagName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

// ===========================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new CleanFeedProcessor();
}