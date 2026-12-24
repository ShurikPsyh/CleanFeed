/*
 * CleanFeed — Editor UI
 *
 * Vintage test-gear styling: brushed charcoal panel, ivory knobs with amber
 * pointers, phosphor-green spectrum. Everything is vector-drawn.
 */

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"
#include <vector>

// ===========================================================================
// Look & feel: old hardware
// ===========================================================================
class CleanFeedLNF : public juce::LookAndFeel_V4
{
public:
    static constexpr juce::uint32 kFace   = 0xff1d1c1a;
    static constexpr juce::uint32 kPanel  = 0xff2a2723;
    static constexpr juce::uint32 kCream  = 0xffddd3bc;
    static constexpr juce::uint32 kIvory  = 0xffe9e1cf;
    static constexpr juce::uint32 kAmber  = 0xffe0a33c;
    static constexpr juce::uint32 kGreen  = 0xff7fd99a;
    static constexpr juce::uint32 kRed    = 0xffd9534f;
    static constexpr juce::uint32 kDark   = 0xff141311;

    CleanFeedLNF()
    {
        setColour (juce::Slider::textBoxTextColourId, juce::Colour (kCream));
        setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff151412));
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (0xff4a443b));
        setColour (juce::Label::textColourId, juce::Colour (kCream));
        setColour (juce::TextButton::textColourOffId, juce::Colour (kCream));
        setColour (juce::TextButton::textColourOnId,  juce::Colour (kAmber));
        setColour (juce::ToggleButton::textColourId,  juce::Colour (kCream));
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h,
                           float pos, float startAngle, float endAngle,
                           juce::Slider&) override
    {
        auto b = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (3.0f);
        const float radius = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f - 3.0f;
        const auto centre = b.getCentre();
        const float angle = startAngle + pos * (endAngle - startAngle);

        g.setColour (juce::Colour (kCream).withAlpha (0.30f));
        for (int i = 0; i <= 10; ++i)
        {
            const float a = startAngle + (float) i / 10.0f * (endAngle - startAngle);
            const float r1 = radius + 2.0f, r2 = radius + (i % 5 == 0 ? 6.0f : 4.0f);
            g.drawLine (centre.x + r1 * std::sin (a), centre.y - r1 * std::cos (a),
                        centre.x + r2 * std::sin (a), centre.y - r2 * std::cos (a), 1.1f);
        }

        g.setColour (juce::Colour (kDark));
        g.fillEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f);
        g.setColour (juce::Colour (0xff3a352e));
        g.drawEllipse (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f, 1.5f);

        const float rFace = radius * 0.80f;
        juce::ColourGradient face (juce::Colour (kIvory), centre.x - rFace * 0.4f, centre.y - rFace * 0.6f,
                                   juce::Colour (0xffb8ae98), centre.x + rFace * 0.5f, centre.y + rFace * 0.7f,
                                   false);
        g.setGradientFill (face);
        g.fillEllipse (centre.x - rFace, centre.y - rFace, rFace * 2.0f, rFace * 2.0f);

        juce::Path p;
        p.addRoundedRectangle (-1.5f, -rFace * 0.92f, 3.0f, rFace * 0.62f, 1.3f);
        p.applyTransform (juce::AffineTransform::rotation (angle).translated (centre));
        g.setColour (juce::Colour (kAmber));
        g.fillPath (p);

        g.setColour (juce::Colour (0xff6b6252));
        g.fillEllipse (centre.x - 2.5f, centre.y - 2.5f, 5.0f, 5.0f);
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h,
                           float sliderPos, float, float, juce::Slider::SliderStyle,
                           juce::Slider&) override
    {
        auto r = juce::Rectangle<int> (x, y, w, h).toFloat();
        auto track = r.withSizeKeepingCentre (r.getWidth(), 5.0f);
        g.setColour (juce::Colour (kDark));
        g.fillRoundedRectangle (track, 2.5f);
        g.setColour (juce::Colour (kAmber).withAlpha (0.55f));
        g.fillRoundedRectangle (track.withWidth (juce::jmax (2.0f, sliderPos - r.getX())), 2.5f);

        g.setColour (juce::Colour (kCream));
        g.fillRoundedRectangle (sliderPos - 4.0f, r.getY() + 1.0f, 8.0f, r.getHeight() - 2.0f, 2.5f);
        g.setColour (juce::Colour (0xff6b6252));
        g.drawRoundedRectangle (sliderPos - 4.0f, r.getY() + 1.0f, 8.0f, r.getHeight() - 2.0f, 2.5f, 1.0f);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b,
                               const juce::Colour&, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (1.0f);
        const bool on = b.getToggleState();

        juce::Colour fill = on ? juce::Colour (0xff4a3f2c) : juce::Colour (kPanel);
        const auto blink = b.getProperties()["blinkColour"];
        if (blink.isInt()) fill = juce::Colour ((juce::uint32) (int) blink);
        if (down) fill = fill.brighter (0.12f);
        else if (over) fill = fill.brighter (0.06f);

        g.setColour (fill);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (on ? juce::Colour (kAmber) : juce::Colour (0xff4a443b));
        g.drawRoundedRectangle (r, 4.0f, 1.2f);
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + 3.0f, r.getRight() - 3.0f);
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b,
                           bool over, bool) override
    {
        auto r = b.getLocalBounds().toFloat();
        auto lamp = r.removeFromLeft (r.getHeight()).reduced (5.0f);
        const bool on = b.getToggleState();
        const float alpha = b.isEnabled() ? 1.0f : 0.35f;

        g.setColour (juce::Colour (kDark));
        g.fillEllipse (lamp);
        g.setColour (on ? juce::Colour (kAmber) : juce::Colour (0xff3a352e));
        g.fillEllipse (lamp.reduced (2.0f));
        if (on)
        {
            g.setColour (juce::Colour (kAmber).withAlpha (0.35f));
            g.fillEllipse (lamp.expanded (2.0f));
        }
        g.setColour (juce::Colour (kCream).withAlpha ((on || over ? 1.0f : 0.8f) * alpha));
        g.setFont (juce::FontOptions (12.0f));
        g.drawText (b.getButtonText(), r.reduced (2.0f, 0.0f),
                    juce::Justification::centredLeft);
    }
};

class NotchListPanel;

// ===========================================================================
// Editor
// ===========================================================================
class CleanFeedEditor : public juce::AudioProcessorEditor,
                        private juce::Timer
{
public:
    explicit CleanFeedEditor (CleanFeedProcessor&);
    ~CleanFeedEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void timerCallback() override;

    // dev/test helper: open the optional panels programmatically
    void debugOpenPanels (bool sens, bool bb, bool list);
    void debugSelectFirstNotch();

private:
    CleanFeedProcessor& proc;
    juce::AudioProcessorValueTreeState& apvts;
    CleanFeedLNF lnf;

    juce::Slider depth, hold, output, mix;
    juce::Slider softThr, hardThr, staticThr, fastThr;
    juce::Slider bbThr, bbAtk, bbRel, duckThr, duckDepth;
    juce::Slider selFreq, selQ, selDepth;

    juce::TextButton sensBtn { "SENS" };
    juce::TextButton modeNotchBtn  { "NOTCH" };
    juce::TextButton modeDuckBtn   { "DUCK" };
    juce::TextButton modeHybridBtn { "HYBRID" };
    juce::TextButton bbBtn   { "SAFETY" };
    juce::TextButton listBtn { "NOTCHES" };
    juce::TextButton liveBtn { "LIVE" };
    juce::TextButton smartBtn { "SMART" };
    juce::TextButton capBtn   { "CAPTURE" };

    juce::ToggleButton humButton  { "50 Hz hum" };
    juce::ToggleButton hpButton   { "HP 100 Hz" };
    juce::TextButton   lockButton { "Lock notches" };
    juce::TextButton   bypassButton { "BYPASS" };
    juce::TextButton   clearHardButton  { "Clear hard" };
    juce::TextButton   clearStaticButton { "Clear static" };
    juce::TextButton   selOnBtn { "ON" };
    juce::TextButton   selManualBtn { "MANUAL" };
    juce::TextButton   selLockBtn { "LOCK" };
    juce::TextButton   selPrevBtn { "<" };
    juce::TextButton   selNextBtn { ">" };

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>
        aDepth, aHold, aOut, aMix, aSoft, aHard, aStatic, aFast, aBbThr, aBbAtk, aBbRel, aDuckThr, aDuckDepth;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>
        aBypass, aHum, aLock, aHp, aLive, aSmart, aCapture;

    juce::Label title, subtitle;
    juce::Rectangle<int> spectrumArea, bbGraphArea, sensCaptionArea, bbModeArea, detailArea;
    std::unique_ptr<NotchListPanel> listPanel_;

    int  bbBlinkTick_ = 0;
    bool bbBlink_ = false;
    bool bbWasActive_ = false;
    bool bbBtnWasActive_ = false;
    bool sensOpen_ = false;
    bool bbOpen_   = false;
    bool listOpen_ = false;
    bool limiterActive_ = true;
    bool duckActive_    = true;

    int  selectedNotchId_ = 0;
    int  detailType_ = -1;
    int  detailIndex_ = 0, detailCount_ = 0;
    bool hasSelection_ = false;
    bool updatingDetail_ = false;
    juce::String detailTitle_;
    bool pendingAdd_ = false;
    int  pendingAddTicks_ = 0;
    std::vector<int> pendingAddIds_;

    void configureKnob (juce::Slider&, const juce::String& name,
                        double minV, double maxV, double midV, const juce::String& suffix);
    void configureFader (juce::Slider&);
    void setMode (int mode);
    void selectNotch (int id);
    void updateDetailPanel (bool force = false);
    void navigateNotch (int dir);
    void addNotchAt (float freq);
    bool graphPointToFreq (juce::Point<int> pos, float& outFreq) const;
    int  nearestGraphNotch (juce::Point<int> pos) const;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void updateSafetyState();
    void updateWindow();
    void paintSpectrum (juce::Graphics&);
    void paintHardware (juce::Graphics&);
    void paintLimiterGraph (juce::Graphics&);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CleanFeedEditor)
};