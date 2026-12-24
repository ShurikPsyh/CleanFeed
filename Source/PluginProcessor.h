/*
 * CleanFeed — JUCE AudioProcessor
 *
 * Real-time acoustic-feedback suppressor.
 */

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "DSP/FeedbackSuppressor.h"

class CleanFeedProcessor : public juce::AudioProcessor
{
public:
    CleanFeedProcessor();
    ~CleanFeedProcessor() override = default;

    // --- AudioProcessor ----------------------------------------------------
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "CleanFeed"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // --- Editor API --------------------------------------------------------
    juce::AudioProcessorValueTreeState& getAPVTS() { return apvts; }

    static constexpr int kSpecBins = 64;
    void copySpectrum (float* out) const
    {
        for (int i = 0; i < kSpecBins; ++i) out[i] = spectrum_[(size_t) i].load();
    }
    int getHardFreqs (float* out)   const { return engine.getHardNotchFreqs (out, 12); }
    int getStaticFreqs (float* out) const { return engine.getStaticNotchFreqs (out, 12); }
    int getSoftFreqs (float* out)   const { return engine.getSoftNotchFreqs (out, 8); }
    int getFastFreqs (float* out)   const { return engine.getFastNotchFreqs (out, 6); }
    int getStaticNotches() const noexcept { return staticNotches_.load(); }
    int getHardNotches()   const noexcept { return hardNotches_.load(); }
    void requestClearNotches() noexcept { clearRequest_.store (true); }
    void requestClearHard()    noexcept { clearHardRequest_.store (true); }
    void requestClearStatic()  noexcept { clearStaticRequest_.store (true); }

    int  getNotchList (dsp::FeedbackSuppressor::NotchInfo* out, int max) const
    { return engine.copyNotchList (out, max); }
    void setNotchFreq   (int id, float f) { engine.setNotchFreq (id, f); }
    void setNotchLocked (int id, bool l)  { engine.setNotchLocked (id, l); }
    void setNotchManual (int id, bool m)  { engine.setNotchManual (id, m); }
    void setNotchEnabled (int id, bool e) { engine.setNotchEnabled (id, e); }
    void setNotchQ       (int id, float q) { engine.setNotchQ (id, q); }
    void setNotchDepth   (int id, float db) { engine.setNotchDepth (id, db); }
    void addManualNotch  (float freq) { engine.addManualNotch (freq); }
    void lockAllNotches (bool l)          { engine.setLocked (l); }
    int  getCapturedCount() const         { return engine.getCapturedCount(); }

    float getActivity()      const noexcept { return activity_.load(); }
    float getBroadbandReduction() const noexcept { return bbReduction_.load(); }
    float getDuckReduction()      const noexcept { return duckReduction_.load(); }
    float getLimiterReduction()   const noexcept { return limiterReduction_.load(); }
    float getInputLevel()    const noexcept { return inputLevel_.load(); }
    int   getActiveNotches() const noexcept { return notches_.load(); }
    int   getSoftNotches()   const noexcept { return softNotches_.load(); }
    int   getFastNotches()   const noexcept { return fastNotches_.load(); }
    float getAutoGainDb()    const noexcept { return engine.getAutoGainDb(); }

    static constexpr const char* ID_SOFT_THR   = "softthr";
    static constexpr const char* ID_HARD_THR   = "hardthr";
    static constexpr const char* ID_STATIC_THR = "staticthr";
    static constexpr const char* ID_FAST_THR   = "fastthr";
    static constexpr const char* ID_BB_THR      = "bbthr";
    static constexpr const char* ID_BB_ATTACK   = "bbattack";
    static constexpr const char* ID_BB_RELEASE  = "bbrelease";
    static constexpr const char* ID_DUCK_THR    = "duckthr";
    static constexpr const char* ID_DUCK_DEPTH  = "duckdepth";
    static constexpr const char* ID_DEPTH       = "depth";
    static constexpr const char* ID_HOLD        = "hold";
    static constexpr const char* ID_OUTPUT      = "output";
    static constexpr const char* ID_MIX         = "mix";
    static constexpr const char* ID_HUM50       = "hum50";
    static constexpr const char* ID_LOCK        = "lock";
    static constexpr const char* ID_LIVE        = "live";
    static constexpr const char* ID_SMART       = "smart";
    static constexpr const char* ID_CAPTURE     = "capture";
    static constexpr const char* ID_HP          = "highpass";
    static constexpr const char* ID_MODE        = "mode";
    static constexpr const char* ID_BYPASS      = "bypass";

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

private:
    dsp::FeedbackSuppressor engine;
    juce::AudioProcessorValueTreeState apvts;

    std::atomic<float> activity_   { 0.0f };
    std::atomic<float> inputLevel_ { 0.0f };
    std::atomic<int>   notches_    { 0 };
    std::atomic<int>   softNotches_{ 0 };
    std::atomic<int>   fastNotches_{ 0 };
    std::atomic<int>   staticNotches_{ 0 };
    std::atomic<int>   hardNotches_ { 0 };
    std::atomic<float> bbReduction_ { 0.0f };
    std::atomic<float> duckReduction_ { 0.0f };
    std::atomic<float> limiterReduction_ { 0.0f };
    std::atomic<bool>  clearRequest_ { false };
    std::atomic<bool>  clearHardRequest_ { false };
    std::atomic<bool>  clearStaticRequest_ { false };
    bool lastLockState_ = false;
    std::array<std::atomic<float>, kSpecBins> spectrum_ {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CleanFeedProcessor)
};