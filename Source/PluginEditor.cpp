#include "PluginEditor.h"

namespace
{
    constexpr juce::uint32 kFace   = 0xff1d1c1a;
    constexpr juce::uint32 kCream  = 0xffddd3bc;
    constexpr juce::uint32 kDim    = 0xff8f8674;
    constexpr juce::uint32 kGreen  = 0xff7fd99a;
    constexpr juce::uint32 kAmber  = 0xffe0a33c;
    constexpr juce::uint32 kRed    = 0xffd9534f;
    constexpr juce::uint32 kBlue   = 0xff6fa8dc;

    constexpr int kMargin = 20;
    constexpr float kFMin = 40.0f;
    constexpr float kFMax = 16000.0f;

    float logPos (float f) { return std::log (f / kFMin) / std::log (kFMax / kFMin); }
}

CleanFeedEditor::CleanFeedEditor (CleanFeedProcessor& p)
    : AudioProcessorEditor (&p), proc (p), apvts (p.getAPVTS())
{
    setLookAndFeel (&lnf);
    setSize (700, 560);

    title.setText ("CLEANFEED", juce::dontSendNotification);
    title.setFont (juce::FontOptions (26.0f, juce::Font::bold));
    title.setColour (juce::Label::textColourId, juce::Colour (kCream));
    addAndMakeVisible (title);

    subtitle.setText ("FEEDBACK SUPPRESSOR  ·  ALPHA SERIES", juce::dontSendNotification);
    subtitle.setFont (juce::FontOptions (10.0f));
    subtitle.setColour (juce::Label::textColourId, juce::Colour (kDim));
    addAndMakeVisible (subtitle);

    configureSens (softSens);
    configureSens (hardSens);
    configureSens (staticSens);

    configureKnob (depth,  "DEPTH",  0.0, 1.0, 0.5);
    configureKnob (hold,   "HOLD",   0.0, 1.0, 0.3742);
    configureKnob (output, "OUTPUT", -12.0, 12.0, 0.0);
    output.setTextValueSuffix (" dB");

    hold.textFromValueFunction = [] (double v)
    {
        const double m = 5.0 * std::pow (120.0, v);
        if (m < 60.0) return juce::String (juce::roundToInt (m)) + " m";
        return juce::String (m / 60.0, m < 600.0 ? 1 : 0) + " h";
    };
    hold.valueFromTextFunction = [] (const juce::String& t)
    {
        double m = t.getDoubleValue();
        if (t.containsIgnoreCase ("h")) m *= 60.0;
        m = juce::jlimit (5.0, 600.0, m);
        return std::log (m / 5.0) / std::log (120.0);
    };
    hold.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 92, 18);

    for (auto* k : { &depth, &hold, &output })
        addAndMakeVisible (*k);
    for (auto* k : { &softSens, &hardSens, &staticSens })
    {
        addChildComponent (*k);
        k->setVisible (showAdvanced_);
    }

    aSoft   = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>
                  (apvts, CleanFeedProcessor::ID_SOFT_SENS, softSens);
    aHard   = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>
                  (apvts, CleanFeedProcessor::ID_HARD_SENS, hardSens);
    aStatic = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>
                  (apvts, CleanFeedProcessor::ID_STATIC_SENS, staticSens);
    aDepth  = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>
                  (apvts, CleanFeedProcessor::ID_DEPTH, depth);
    aHold   = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>
                  (apvts, CleanFeedProcessor::ID_HOLD, hold);
    aOut    = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>
                  (apvts, CleanFeedProcessor::ID_OUTPUT, output);

    for (auto* t : { &humButton, &hpButton })
        addAndMakeVisible (*t);

    for (auto* b : { &lockButton, &bypassButton })
    {
        b->setClickingTogglesState (true);
        addAndMakeVisible (*b);
    }

    aHum    = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>
                  (apvts, CleanFeedProcessor::ID_HUM50, humButton);
    aBypass = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>
                  (apvts, CleanFeedProcessor::ID_BYPASS, bypassButton);
    aLock   = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>
                  (apvts, CleanFeedProcessor::ID_LOCK, lockButton);
    aHp     = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>
                  (apvts, CleanFeedProcessor::ID_HP, hpButton);

    advButton.setClickingTogglesState (true);
    advButton.onClick = [this] { toggleAdvanced(); };
    addAndMakeVisible (advButton);

    clearHardButton.onClick   = [this] { proc.requestClearHard(); };
    clearStaticButton.onClick = [this] { proc.requestClearStatic(); };
    addAndMakeVisible (clearHardButton);
    addAndMakeVisible (clearStaticButton);

    startTimerHz (20);
}

CleanFeedEditor::~CleanFeedEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void CleanFeedEditor::configureKnob (juce::Slider& s, const juce::String& name,
                                     double minV, double maxV, double midV)
{
    s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 86, 18);
    s.setName (name);
    s.setRange (minV, maxV, 0.01);
    if (midV > minV && midV < maxV)
        s.setSkewFactorFromMidPoint (midV);
}

void CleanFeedEditor::configureSens (juce::Slider& s)
{
    s.setSliderStyle (juce::Slider::LinearHorizontal);
    s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 18);
    s.setRange (0.0, 1.0, 0.01);
}

void CleanFeedEditor::toggleAdvanced()
{
    showAdvanced_ = advButton.getToggleState();
    for (auto* sl : { &softSens, &hardSens, &staticSens })
        sl->setVisible (showAdvanced_);
    setSize (700, showAdvanced_ ? 534 : 500);
    resized();
}

void CleanFeedEditor::resized()
{
    auto area = getLocalBounds().reduced (16);

    auto header = area.removeFromTop (54);
    title.setBounds (header.removeFromTop (32));
    subtitle.setBounds (header);

    area.removeFromTop (8);          // accent line at y = 78
    area.removeFromTop (8);

    // ---- main row: SENS on the left, three knobs on the right ------------
    auto main = area.removeFromTop (150);

    auto leftCol = main.removeFromLeft (106);
    advButton.setBounds (leftCol.withSizeKeepingCentre (106, 30));

    main.removeFromLeft (14);
    const int w = main.getWidth() / 3;
    depth.setBounds  (main.removeFromLeft (w).reduced (6, 0));
    hold.setBounds   (main.removeFromLeft (w).reduced (6, 0));
    output.setBounds (main.reduced (6, 0));

    // ---- hidden sensitivity faders (shown by SENS) -----------------------
    if (showAdvanced_)
    {
        area.removeFromTop (6);
        auto sens = area.removeFromTop (26);
        const int sw = sens.getWidth() / 3;
        auto place = [&] (juce::Slider& sl)
        {
            auto cell = sens.removeFromLeft (sw);
            cell.removeFromLeft (52);
            sl.setBounds (cell.reduced (0, 1));
        };
        place (softSens); place (hardSens); place (staticSens);
    }

    // ---- spectrum (tall) --------------------------------------------------
    area.removeFromTop (8);
    const int bottomBlock = 26 + 8 + 28;      // lamps + gap + buttons
    spectrumArea = area.removeFromTop (area.getHeight() - bottomBlock - 8);

    area.removeFromTop (8);

    // ---- lamps under the spectrum ---------------------------------------
    auto lamps = area.removeFromTop (26);
    humButton.setBounds (lamps.removeFromLeft (124).reduced (0, 2));
    hpButton.setBounds  (lamps.removeFromLeft (116).reduced (0, 2));

    area.removeFromTop (8);

    // ---- resets + lock, bypass on the far right --------------------------
    auto row = area.removeFromTop (28);
    clearHardButton.setBounds   (row.removeFromLeft (118).reduced (0, 2));
    row.removeFromLeft (8);
    clearStaticButton.setBounds (row.removeFromLeft (118).reduced (0, 2));
    row.removeFromLeft (10);
    lockButton.setBounds        (row.removeFromLeft (140).reduced (0, 2));
    bypassButton.setBounds      (row.removeFromRight (98).reduced (0, 2));
}

void CleanFeedEditor::paint (juce::Graphics& g)
{
    paintHardware (g);

    // knob captions
    g.setColour (juce::Colour (kDim));
    g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
    for (auto* s : { &depth, &hold, &output })
        g.drawText (s->getName(), s->getX(), s->getY() - 16, s->getWidth(), 13,
                    juce::Justification::centred);

    if (showAdvanced_)
    {
        const char* sensNames[3] = { "SOFT", "HARD", "STATIC" };
        juce::Slider* sensSliders[3] = { &softSens, &hardSens, &staticSens };
        for (int i = 0; i < 3; ++i)
        {
            auto* sl = sensSliders[i];
            g.setColour (juce::Colour (kDim));
            g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
            g.drawText (sensNames[i], sl->getX() - 50, sl->getY() + 2, 48, 14,
                        juce::Justification::left);
        }
    }

    paintSpectrum (g);

    g.setColour (juce::Colour (0xff6b6252));
    g.setFont (juce::FontOptions (9.0f));
    g.drawText ("v3.6.0", getLocalBounds().reduced (16), juce::Justification::bottomRight);
}

void CleanFeedEditor::paintHardware (juce::Graphics& g)
{
    auto full = getLocalBounds().toFloat();

    juce::ColourGradient bg (juce::Colour (0xff232120), 0.0f, 0.0f,
                             juce::Colour (0xff151412), 0.0f, full.getBottom(), false);
    g.setGradientFill (bg);
    g.fillRect (full);

    // brushed lines — cheap, once per paint
    g.setColour (juce::Colours::white.withAlpha (0.015f));
    for (int y = 0; y < getHeight(); y += 3)
        g.drawHorizontalLine (y, 0.0f, (float) getWidth());

    auto panel = full.reduced (8.0f);
    g.setColour (juce::Colour (kFace));
    g.fillRoundedRectangle (panel, 10.0f);

    // bevel
    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.drawHorizontalLine ((int) panel.getY() + 1, panel.getX() + 10.0f, panel.getRight() - 10.0f);
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.drawHorizontalLine ((int) panel.getBottom() - 1, panel.getX() + 10.0f, panel.getRight() - 10.0f);
    g.setColour (juce::Colour (0xff3a352e));
    g.drawRoundedRectangle (panel, 10.0f, 1.2f);

    // corner screws
    auto screw = [&g] (float x, float y)
    {
        g.setColour (juce::Colour (0xff2c2823));
        g.fillEllipse (x - 5.0f, y - 5.0f, 10.0f, 10.0f);
        g.setColour (juce::Colour (0xff4e463c));
        g.drawEllipse (x - 5.0f, y - 5.0f, 10.0f, 10.0f, 1.0f);
        g.drawLine (x - 3.0f, y, x + 3.0f, y, 1.2f);
    };
    const float m = 18.0f;
    screw (m, m); screw ((float) getWidth() - m, m);
    screw (m, (float) getHeight() - m); screw ((float) getWidth() - m, (float) getHeight() - m);

    // engraved separator under the header
    g.setColour (juce::Colour (0xff0e0d0c));
    g.fillRect (kMargin, 84, getWidth() - 2 * kMargin, 2);
    g.setColour (juce::Colours::white.withAlpha (0.05f));
    g.fillRect (kMargin, 86, getWidth() - 2 * kMargin, 1);
}

void CleanFeedEditor::paintSpectrum (juce::Graphics& g)
{
    auto panel = spectrumArea.toFloat();
    g.setColour (juce::Colour (0xff0c0f0d));
    g.fillRoundedRectangle (panel, 5.0f);
    g.setColour (juce::Colour (0xff0a0908));
    g.drawRoundedRectangle (panel.expanded (1.0f), 6.0f, 2.0f);
    g.setColour (juce::Colours::white.withAlpha (0.05f));
    g.drawRoundedRectangle (panel.expanded (0.5f), 5.5f, 1.0f);
    g.setColour (juce::Colour (0xff3a352e));
    g.drawRoundedRectangle (panel, 5.0f, 1.0f);

    // header line
    const int nHard = proc.getHardNotches();
    const int nStat = proc.getStaticNotches();
    const int nSoft = proc.getSoftNotches();
    const bool byp  = apvts.getRawParameterValue (CleanFeedProcessor::ID_BYPASS)->load() > 0.5f;
    const float act = proc.getActivity();

    juce::Colour lamp = byp ? juce::Colour (0xff4e463c)
                            : (act > 0.55f ? juce::Colour (kRed)
                                           : (act > 0.15f ? juce::Colour (kAmber)
                                                          : juce::Colour (kGreen)));
    g.setColour (lamp.withAlpha (0.25f));
    g.fillEllipse (panel.getX() + 7.0f, panel.getY() + 5.0f, 14.0f, 14.0f);
    g.setColour (lamp);
    g.fillEllipse (panel.getX() + 10.0f, panel.getY() + 8.0f, 8.0f, 8.0f);

    g.setColour (juce::Colour (kCream));
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText (byp ? "BYPASS" : "ACTIVE", (int) panel.getX() + 26, (int) panel.getY() + 6,
                80, 14, juce::Justification::left);

    g.setColour (juce::Colour (kDim));
    g.setFont (juce::FontOptions (10.0f));
    g.drawText (juce::String (nHard) + " HARD   " + juce::String (nStat) + " STATIC   "
                  + juce::String (nSoft) + " SOFT",
                (int) panel.getRight() - 250, (int) panel.getY() + 6, 240, 14,
                juce::Justification::right);

    auto plot = juce::Rectangle<float> (panel.getX() + 38.0f, panel.getY() + 26.0f,
                                        panel.getWidth() - 48.0f, panel.getHeight() - 48.0f);

    g.setColour (juce::Colour (0xff080a09));
    g.fillRect (plot);

    // grid
    g.setFont (juce::FontOptions (8.0f));
    for (int db = 0; db >= -80; db -= 20)
    {
        const float y = plot.getBottom() - (float) (db + 80) / 80.0f * plot.getHeight();
        g.setColour (juce::Colour (0xff1c2a20));
        g.drawHorizontalLine ((int) y, plot.getX(), plot.getRight());
        g.setColour (juce::Colour (0xff5d6b5f));
        g.drawText (juce::String (db), (int) panel.getX() + 2, (int) y - 5, 32, 10,
                    juce::Justification::right);
    }

    const float ticks[] = { 50, 100, 250, 500, 1000, 2000, 5000, 10000 };
    const char* labels[] = { "50", "100", "250", "500", "1k", "2k", "5k", "10k" };
    for (int i = 0; i < 8; ++i)
    {
        const float x = plot.getX() + logPos (ticks[i]) * plot.getWidth();
        g.setColour (juce::Colour (0xff1c2a20));
        g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
        g.setColour (juce::Colour (0xff5d6b5f));
        g.drawText (labels[i], (int) x - 17, (int) plot.getBottom() + 3, 34, 10,
                    juce::Justification::centred);
    }

    // trace
    float spec[CleanFeedProcessor::kSpecBins] {};
    proc.copySpectrum (spec);

    juce::Path curve;
    for (int i = 0; i < CleanFeedProcessor::kSpecBins; ++i)
    {
        const float f = kFMin * std::pow (kFMax / kFMin,
                                          (float) i / (float) (CleanFeedProcessor::kSpecBins - 1));
        const float x = plot.getX() + logPos (f) * plot.getWidth();
        const float y = plot.getBottom() - spec[i] * plot.getHeight();
        if (i == 0) curve.startNewSubPath (x, y);
        else        curve.lineTo (x, y);
    }
    juce::Path filled (curve);
    filled.lineTo (plot.getRight(), plot.getBottom());
    filled.lineTo (plot.getX(), plot.getBottom());
    filled.closeSubPath();
    g.setColour (juce::Colour (kGreen).withAlpha (0.10f));
    g.fillPath (filled);
    g.setColour (juce::Colour (kGreen).withAlpha (0.85f));
    g.strokePath (curve, juce::PathStrokeType (1.2f));

    // bypass dims the whole analyser
    const bool bypassed = apvts.getRawParameterValue (CleanFeedProcessor::ID_BYPASS)->load() > 0.5f;
    if (bypassed)
    {
        g.setColour (juce::Colours::black.withAlpha (0.62f));
        g.fillRect (plot);
        g.setColour (juce::Colour (0xffd9534f).withAlpha (0.75f));
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText ("BYPASS", (int) plot.getX(), (int) plot.getCentreY() - 8,
                    (int) plot.getWidth(), 16, juce::Justification::centred);
    }

    // high-pass region
    const bool hpOn = apvts.getRawParameterValue (CleanFeedProcessor::ID_HP)->load() > 0.5f;
    if (hpOn)
    {
        const float x100 = plot.getX() + logPos (100.0f) * plot.getWidth();
        juce::Rectangle<float> cut (plot.getX(), plot.getY(),
                                    x100 - plot.getX(), plot.getHeight());
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRect (cut);
        g.setColour (juce::Colour (0xffff5544).withAlpha (0.06f));
        g.fillRect (cut);
        g.setColour (juce::Colour (0xffff5544).withAlpha (0.45f));
        g.drawVerticalLine ((int) x100, plot.getY(), plot.getBottom());
        g.setColour (juce::Colour (0xffff5544).withAlpha (0.7f));
        g.setFont (juce::FontOptions (8.0f));
        g.drawText ("HP", (int) cut.getX() + 3, (int) plot.getY() + 2, 24, 9,
                    juce::Justification::left);
    }

    // notch markers
    auto marker = [&] (float f, juce::Colour c)
    {
        if (f < kFMin || f > kFMax) return;
        const float x = plot.getX() + logPos (f) * plot.getWidth();
        g.setColour (c.withAlpha (0.9f));
        g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
    };

    float freqs[32] {};
    int n = proc.getHardFreqs (freqs);
    for (int i = 0; i < n; ++i) marker (freqs[i], juce::Colour (kRed));
    n = proc.getStaticFreqs (freqs);
    for (int i = 0; i < n; ++i) marker (freqs[i], juce::Colour (kAmber));
    n = proc.getSoftFreqs (freqs);
    for (int i = 0; i < n; ++i) marker (freqs[i], juce::Colour (kBlue).withAlpha (0.6f));

    // input level strip
    auto meter = juce::Rectangle<float> (plot.getX(), panel.getBottom() - 12.0f,
                                         plot.getWidth(), 3.0f);
    g.setColour (juce::Colour (0xff1c1a17));
    g.fillRect (meter);
    const float lvl = juce::jlimit (0.0f, 1.0f, proc.getInputLevel());
    g.setColour (lvl > 0.9f ? juce::Colour (kRed)
                            : (lvl > 0.65f ? juce::Colour (kAmber) : juce::Colour (kGreen)));
    g.fillRect (meter.withWidth (meter.getWidth() * lvl));
}

void CleanFeedEditor::timerCallback()
{
    // The 50 Hz hum notch is pointless while the 24 dB/oct high-pass is on.
    const bool hp = apvts.getRawParameterValue (CleanFeedProcessor::ID_HP)->load() > 0.5f;
    if (humButton.isEnabled() == hp)
    {
        humButton.setEnabled (! hp);
        humButton.repaint();
    }

    repaint (spectrumArea.expanded (4));
}