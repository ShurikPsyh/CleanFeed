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
    constexpr juce::uint32 kDark   = 0xff141311;

    constexpr int kMargin = 16;
    constexpr float kFMin = 40.0f;
    constexpr float kFMax = 16000.0f;

    float logPos (float f) { return std::log (f / kFMin) / std::log (kFMax / kFMin); }

    juce::Colour typeColour (int type)
    {
        return type == 0 ? juce::Colour (kRed)
             : type == 1 ? juce::Colour (kAmber)
             : type == 2 ? juce::Colour (kBlue)
                         : juce::Colour (kGreen);
    }
    const char* typeName (int type)
    {
        return type == 0 ? "HARD" : type == 1 ? "STAT" : type == 2 ? "SOFT" : "FAST";
    }
}

// ===========================================================================
// Palm button: marks a notch as fully manual
// ===========================================================================
class PalmButton : public juce::Button
{
public:
    PalmButton() : juce::Button ("palm") { setClickingTogglesState (true); }

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        auto r = getLocalBounds().toFloat().reduced (2.0f);
        const bool on = getToggleState();
        const juce::Colour c = on ? juce::Colour (kAmber) : juce::Colour (0xff8f8674);

        g.setColour (juce::Colour (kDark));
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (on ? juce::Colour (kAmber) : juce::Colour (0xff4a443b));
        g.drawRoundedRectangle (r, 3.0f, 1.0f);

        auto palm = r.reduced (r.getWidth() * 0.26f, r.getHeight() * 0.30f);
        g.setColour (c.withAlpha (over ? 1.0f : 0.85f));
        g.fillRoundedRectangle (palm, 2.0f);
        for (int i = 0; i < 3; ++i)
        {
            const float x = palm.getX() + palm.getWidth() * (0.12f + 0.30f * (float) i);
            g.fillRoundedRectangle (x, palm.getY() - r.getHeight() * 0.20f,
                                    palm.getWidth() * 0.18f, palm.getHeight() * 0.7f, 1.4f);
        }
    }
};

// ===========================================================================
// One row of the notch list
// ===========================================================================
class NotchRow : public juce::Component
{
public:
    NotchRow()
    {
        addAndMakeVisible (freq);
        addAndMakeVisible (lock);
        addAndMakeVisible (palm);

        freq.setSliderStyle (juce::Slider::LinearHorizontal);
        freq.setTextBoxStyle (juce::Slider::TextBoxRight, false, 66, 18);
        freq.setRange (100.0, 20000.0, 1.0);
        freq.setSkewFactorFromMidPoint (1200.0);
        freq.setColour (juce::Slider::textBoxTextColourId, juce::Colour (kCream));
        freq.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff151412));
        freq.setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (0xff4a443b));
        freq.onValueChange = [this]
        {
            if (! updating && onFreq) { touch(); onFreq (id, (float) freq.getValue()); }
        };
        freq.onDragStart = [this] { dragging_ = true;  touch(); };
        freq.onDragEnd   = [this] { dragging_ = false; touch(); };

        lock.setButtonText ("L");
        lock.setClickingTogglesState (true);
        lock.setColour (juce::TextButton::textColourOnId, juce::Colour (kAmber));
        lock.setTooltip ("Lock this notch");
        lock.onClick = [this]
        {
            if (! updating && onLock) { touch(); onLock (id, lock.getToggleState()); }
        };

        palm.setTooltip ("Manual: frequency never changes by itself and the slot is never taken over");
        palm.onClick = [this]
        {
            if (! updating && onManual) { touch(); onManual (id, palm.getToggleState()); }
        };
    }

    std::function<void (int, float)> onFreq;
    std::function<void (int, bool)>  onLock;
    std::function<void (int, bool)>  onManual;
    std::function<void (int, bool)>  onEnabled;

    // True while the user is dragging or typing in this row: the list must
    // not re-sort under the cursor or the row would bind to another notch.
    bool isBusy() const
    {
        // Explicit drag state, with a time-based safety net so the list can
        // never stay frozen if a drag-end event is lost.
        const auto dt = juce::Time::getMillisecondCounter() - lastTouch_;
        return (dragging_ && dt < 3000) || dt < 400;
    }

    void refresh (const dsp::FeedbackSuppressor::NotchInfo& n)
    {
        updating = true;
        id   = n.id;
        type = n.type;
        enabled_ = n.enabled;
        occupied = true;
        setAlpha (enabled_ ? 1.0f : 0.5f);
        if (std::abs (freq.getValue() - (double) n.freq) > 0.5
            && ! (dragging_ && freq.isMouseButtonDown()))
            freq.setValue (n.freq, juce::dontSendNotification);
        // Soft and Fast always stay dynamic: only Hard/Static can be locked.
        // Fast has no manual mode; Hard/Static/Soft can be pinned by hand.
        const bool canLock   = (type == 0 || type == 1);
        const bool canManual = (type != 3);
        lock.setToggleState (canLock && n.locked, juce::dontSendNotification);
        palm.setToggleState (canManual && n.manual, juce::dontSendNotification);
        freq.setEnabled (true);
        lock.setEnabled (canLock);
        palm.setEnabled (canManual);
        freq.setVisible (true);
        lock.setVisible (true);
        palm.setVisible (true);
        updating = false;
        repaint();
    }

    void clearRow()
    {
        updating = true;
        id = 0;
        type = -1;
        enabled_ = true;
        occupied = false;
        setAlpha (1.0f);
        freq.setEnabled (false);
        lock.setEnabled (false);
        palm.setEnabled (false);
        freq.setVisible (false);
        lock.setVisible (false);
        palm.setVisible (false);
        lock.setToggleState (false, juce::dontSendNotification);
        palm.setToggleState (false, juce::dontSendNotification);
        updating = false;
        repaint();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        // Click on the coloured type chip = switch this notch on/off.
        if (occupied && e.x < 52 && onEnabled)
            onEnabled (id, ! enabled_);
    }

    void paint (juce::Graphics& g) override
    {
        auto chip = getLocalBounds().removeFromLeft (50).reduced (2, 5).toFloat();
        if (! occupied)
        {
            g.setColour (juce::Colour (0xff33302b));
            g.drawRoundedRectangle (chip, 3.0f, 1.0f);
            return;
        }
        const bool on = enabled_;
        g.setColour (typeColour (type).withAlpha (on ? 0.18f : 0.06f));
        g.fillRoundedRectangle (chip, 3.0f);
        g.setColour (typeColour (type).withAlpha (on ? 1.0f : 0.45f));
        g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
        g.drawText (typeName (type), chip, juce::Justification::centred);
        if (! on)
        {
            g.setColour (juce::Colours::black.withAlpha (0.65f));
            g.drawLine (chip.getX() + 4.0f, chip.getCentreY(),
                        chip.getRight() - 4.0f, chip.getCentreY(), 1.6f);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        r.removeFromLeft (52);
        lock.setBounds (r.removeFromRight (26).reduced (1, 3));
        palm.setBounds (r.removeFromRight (26).reduced (1, 3));
        freq.setBounds (r.reduced (0, 1));
    }

private:
    juce::Slider freq;
    juce::TextButton lock;
    PalmButton palm;
    int  id = 0, type = -1;
    bool occupied = false;
    bool enabled_ = true;
    bool updating = false;
    bool dragging_ = false;
    juce::uint32 lastTouch_ = 0;

    void touch() { lastTouch_ = juce::Time::getMillisecondCounter(); }
};

// ===========================================================================
// Scrollable notch list
// ===========================================================================
class NotchListPanel : public juce::Component
{
public:
    static constexpr int kRows = 38;

    explicit NotchListPanel (CleanFeedProcessor& p)
        : proc (p)
    {
        viewport.setViewedComponent (&content, false);
        addAndMakeVisible (viewport);
        viewport.setScrollBarsShown (true, false, true);
        viewport.getVerticalScrollBar().setColour (juce::ScrollBar::thumbColourId,
                                                   juce::Colour (kAmber).withAlpha (0.45f));
        viewport.getVerticalScrollBar().setColour (juce::ScrollBar::trackColourId,
                                                   juce::Colour (0xff141311));
        viewport.setColour (juce::ScrollBar::thumbColourId, juce::Colour (kAmber).withAlpha (0.4f));

        for (int i = 0; i < kRows; ++i)
        {
            rows[i] = std::make_unique<NotchRow>();
            rows[i]->onFreq   = [this] (int id, float f) { proc.setNotchFreq (id, f); };
            rows[i]->onLock   = [this] (int id, bool l)  { proc.setNotchLocked (id, l); };
            rows[i]->onManual = [this] (int id, bool m)  { proc.setNotchManual (id, m); };
            rows[i]->onEnabled = [this] (int id, bool e) { proc.setNotchEnabled (id, e); };
            rows[i]->clearRow();
            content.addAndMakeVisible (*rows[i]);
        }
    }

    void refresh()
    {
        dsp::FeedbackSuppressor::NotchInfo n[kRows];
        const int count = proc.getNotchList (n, kRows);

        bool present[kRows] = {};
        for (int i = 0; i < count; ++i)
            if (n[i].slot >= 0 && n[i].slot < kRows) present[n[i].slot] = true;

        // Fixed table: a slot keeps its row forever, so nothing ever jumps.
        for (int r = 0; r < kRows; ++r)
        {
            if (rows[r]->isBusy()) continue;
            if (! present[r]) rows[r]->clearRow();
        }
        for (int i = 0; i < count; ++i)
        {
            if (n[i].slot < 0 || n[i].slot >= kRows) continue;
            auto& row = rows[n[i].slot];
            if (! row->isBusy()) row->refresh (n[i]);
        }

        lastCount_ = count;
        repaint();
    }

    void resized() override
    {
        viewport.setBounds (getLocalBounds().withTrimmedTop (28));
        content.setSize (juce::jmax (10, viewport.getWidth() - 12), kRows * 30);
        layoutRows();
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (juce::Colour (0xff0e0d0c));
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 5.0f);
        g.setColour (juce::Colour (0xff3a352e));
        g.drawRoundedRectangle (getLocalBounds().toFloat(), 5.0f, 1.0f);

        g.setColour (juce::Colour (kCream));
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText ("NOTCH LIST", getLocalBounds().removeFromTop (26).reduced (10, 0),
                    juce::Justification::centredLeft);
        g.setColour (juce::Colour (kDim));
        g.setFont (juce::FontOptions (9.0f));
        g.drawText (juce::String (lastCount_) + "  ·  click type: on/off",
                    getLocalBounds().removeFromTop (26).reduced (10, 0),
                    juce::Justification::centredRight);
    }

private:
    void layoutRows()
    {
        int y = 0;
        for (int i = 0; i < kRows; ++i)
        {
            rows[i]->setBounds (0, y, content.getWidth(), 30);
            y += 30;
        }
    }

    CleanFeedProcessor& proc;
    juce::Component content;
    juce::Viewport viewport;
    std::unique_ptr<NotchRow> rows[kRows];
    int lastCount_ = 0;
};

// ===========================================================================
// Editor
// ===========================================================================
CleanFeedEditor::CleanFeedEditor (CleanFeedProcessor& p)
    : AudioProcessorEditor (&p), proc (p), apvts (p.getAPVTS())
{
    setLookAndFeel (&lnf);
    setSize (700, 520);

    title.setText ("CLEANFEED", juce::dontSendNotification);
    title.setFont (juce::FontOptions (26.0f, juce::Font::bold));
    title.setColour (juce::Label::textColourId, juce::Colour (kCream));
    addAndMakeVisible (title);

    subtitle.setText ("FEEDBACK SUPPRESSOR  ·  ALPHA SERIES", juce::dontSendNotification);
    subtitle.setFont (juce::FontOptions (10.0f));
    subtitle.setColour (juce::Label::textColourId, juce::Colour (kDim));
    addAndMakeVisible (subtitle);

    configureKnob (depth,  "DEPTH",  0.0, 100.0, 50.0, " %");
    configureKnob (hold,   "HOLD",   0.0, 1.0, 0.3742, "");
    configureKnob (output, "OUTPUT", -12.0, 12.0, 0.0, " dB");
    configureKnob (mix,    "MIX",    0.0, 100.0, 50.0, " %");
    mix.setNumDecimalPlacesToDisplay (0);
    mix.setTooltip ("Blend between the dry signal (0 %) and the processed signal (100 %)");
    depth.setRange (0.0, 100.0, 1.0);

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

    configureFader (softThr);
    configureFader (hardThr);
    configureFader (staticThr);
    configureFader (fastThr);
    for (auto* s : { &softThr, &hardThr, &staticThr, &fastThr })
    {
        // Sensitivity in percent, reversed: left = less sensitive, right = more.
        // 0 % = OFF; the parameter itself is stored in percent and mapped to dB
        // in the processor.
        s->setRange (0.0, 100.0, 1.0);
        s->textFromValueFunction = [] (double v)
        {
            return v < 0.5 ? juce::String ("OFF") : juce::String (juce::roundToInt (v)) + " %";
        };
        s->valueFromTextFunction = [] (const juce::String& t)
        {
            if (t.containsIgnoreCase ("off")) return 0.0;
            return juce::jlimit (0.0, 100.0, t.getDoubleValue());
        };
    }
    softThr.setTooltip   ("Soft tier sensitivity: more % = more sensitive; 0 % = OFF");
    hardThr.setTooltip   ("Hard tier sensitivity: more % = more sensitive; 0 % = OFF");
    staticThr.setTooltip ("Static tier sensitivity: more % = more sensitive; 0 % = OFF");
    fastThr.setTooltip   ("Fast tier sensitivity: more % = more sensitive; 0 % = OFF");

    configureKnob (bbThr, "THRESH", -24.0, 0.0, -12.0, " dB");
    configureKnob (bbAtk, "ATTACK", 0.0, 100.0, 10.0, " ms");
    configureKnob (bbRel, "RELEASE", 40.0, 1000.0, 200.0, " ms");
    configureKnob (duckThr,   "DUCK THR",  -60.0, 0.0, -40.0, " dB");
    configureKnob (duckDepth, "DUCK DEPTH",  0.0, 18.0, 12.0, " dB");
    duckThr.setNumDecimalPlacesToDisplay (0);
    duckDepth.setNumDecimalPlacesToDisplay (0);
    bbAtk.setNumDecimalPlacesToDisplay (0);
    bbRel.setNumDecimalPlacesToDisplay (0);
    bbThr.setTooltip ("Limiter ceiling: signal above this level is reduced");
    bbAtk.setTooltip ("Attack time - how fast the limiter clamps down");
    bbRel.setTooltip ("Release time - how fast it recovers");

    for (auto* k : { &depth, &hold, &output, &mix })
        addAndMakeVisible (*k);
    for (auto* k : { &softThr, &hardThr, &staticThr, &fastThr })
    {
        addChildComponent (*k);
        k->setVisible (false);
    }
    for (auto* k : { &bbThr, &bbAtk, &bbRel, &duckThr, &duckDepth })
    {
        addChildComponent (*k);
        k->setVisible (false);
    }

    aDepth = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>
                 (apvts, CleanFeedProcessor::ID_DEPTH, depth);
    aHold  = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>
                 (apvts, CleanFeedProcessor::ID_HOLD, hold);
    aOut   = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>
                 (apvts, CleanFeedProcessor::ID_OUTPUT, output);
    aMix   = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>
                 (apvts, CleanFeedProcessor::ID_MIX, mix);
    aSoft  = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>
                 (apvts, CleanFeedProcessor::ID_SOFT_THR, softThr);
    aHard  = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>
                 (apvts, CleanFeedProcessor::ID_HARD_THR, hardThr);
    aStatic = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>
                 (apvts, CleanFeedProcessor::ID_STATIC_THR, staticThr);
    aFast   = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>
                 (apvts, CleanFeedProcessor::ID_FAST_THR, fastThr);
    aBbThr = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>
                 (apvts, CleanFeedProcessor::ID_BB_THR, bbThr);
    aBbAtk = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>
                 (apvts, CleanFeedProcessor::ID_BB_ATTACK, bbAtk);
    aBbRel = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>
                 (apvts, CleanFeedProcessor::ID_BB_RELEASE, bbRel);
    aDuckThr   = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>
                     (apvts, CleanFeedProcessor::ID_DUCK_THR, duckThr);
    aDuckDepth = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>
                     (apvts, CleanFeedProcessor::ID_DUCK_DEPTH, duckDepth);

    for (auto* b : { &sensBtn, &bbBtn, &listBtn, &liveBtn, &smartBtn, &capBtn })
    {
        b->setClickingTogglesState (true);
        addAndMakeVisible (*b);
    }
    for (auto* b : { &modeNotchBtn, &modeDuckBtn, &modeHybridBtn })
    {
        b->setClickingTogglesState (false);
        addChildComponent (*b);
    }
    modeNotchBtn.onClick  = [this] { setMode (0); };
    modeDuckBtn.onClick   = [this] { setMode (1); };
    modeHybridBtn.onClick = [this] { setMode (2); };
    modeNotchBtn.setTooltip  ("Notch mode: permanent bank off; soft/fast dynamic notches only");
    modeDuckBtn.setTooltip   ("Duck mode: duck + limiter; hard/static bank bypassed; soft/fast dynamics remain");
    modeHybridBtn.setTooltip ("Hybrid: notches + duck/limiter (default)");
    liveBtn.setTooltip ("Live: faster triggers, fixed notches, safety duck. Studio is experimental.");
    smartBtn.setTooltip ("Harmonic / music protection, on by default. Turn off to compare or to ring out monitors (only hard notches, everything else off).");
    capBtn.setTooltip ("Ring-out: acquire every room mode, fix it, then switch to SHOW");
    capBtn.setColour (juce::TextButton::textColourOnId, juce::Colour (kRed));
    liveBtn.setColour (juce::TextButton::textColourOnId, juce::Colour (kRed));
    sensBtn.setTooltip ("Sensitivity of the Soft / Hard / Static / Fast tiers (more % = more sensitive; 0 % = OFF)");
    bbBtn.setTooltip ("Safety: mode (Notch / Duck / Hybrid), limiter and duck");
    listBtn.setTooltip ("Show the notch list");

    sensBtn.onClick = [this] { sensOpen_ = sensBtn.getToggleState(); updateWindow(); };
    bbBtn.onClick   = [this] { bbOpen_   = bbBtn.getToggleState();   updateWindow(); };
    listBtn.onClick = [this] { listOpen_ = listBtn.getToggleState(); updateWindow(); };

    aLive = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>
                (apvts, CleanFeedProcessor::ID_LIVE, liveBtn);
    aSmart = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>
                (apvts, CleanFeedProcessor::ID_SMART, smartBtn);
    aCapture = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>
                (apvts, CleanFeedProcessor::ID_CAPTURE, capBtn);

    for (auto* t : { &humButton, &hpButton })
        addAndMakeVisible (*t);

    lockButton.setClickingTogglesState (true);
    bypassButton.setClickingTogglesState (true);
    addAndMakeVisible (lockButton);
    addAndMakeVisible (bypassButton);

    aHum    = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>
                  (apvts, CleanFeedProcessor::ID_HUM50, humButton);
    aHp     = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>
                  (apvts, CleanFeedProcessor::ID_HP, hpButton);
    aLock   = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>
                  (apvts, CleanFeedProcessor::ID_LOCK, lockButton);
    aBypass = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>
                  (apvts, CleanFeedProcessor::ID_BYPASS, bypassButton);

    clearHardButton.onClick   = [this] { proc.requestClearHard(); };
    clearStaticButton.onClick = [this] { proc.requestClearStatic(); };
    addAndMakeVisible (clearHardButton);
    addAndMakeVisible (clearStaticButton);

    listPanel_ = std::make_unique<NotchListPanel> (proc);
    addChildComponent (*listPanel_);

    updateSafetyState();
    startTimerHz (12);
}

CleanFeedEditor::~CleanFeedEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void CleanFeedEditor::configureKnob (juce::Slider& s, const juce::String& name,
                                     double minV, double maxV, double midV,
                                     const juce::String& suffix)
{
    s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 88, 18);
    s.setTextBoxIsEditable (true);
    s.setName (name);
    s.setRange (minV, maxV, 0.01);
    s.setNumDecimalPlacesToDisplay (2);
    if (suffix.isNotEmpty()) s.setTextValueSuffix (suffix);
    if (midV > minV && midV < maxV && midV > 0.0)   // log skew is undefined at 0
        s.setSkewFactorFromMidPoint (midV);
    s.setDoubleClickReturnValue (true, midV);
}

void CleanFeedEditor::configureFader (juce::Slider& s)
{
    s.setSliderStyle (juce::Slider::LinearHorizontal);
    s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 58, 18);
    s.setTextBoxIsEditable (true);
    s.setRange (0.0, 1.0, 0.01);
}

void CleanFeedEditor::setMode (int mode)
{
    if (auto* p = apvts.getParameter (CleanFeedProcessor::ID_MODE))
        p->setValueNotifyingHost (p->convertTo0to1 ((float) mode));
    updateSafetyState();
    repaint();
}

void CleanFeedEditor::updateSafetyState()
{
    const int modeNow = (int) apvts.getRawParameterValue (CleanFeedProcessor::ID_MODE)->load();
    const bool liveNow = apvts.getRawParameterValue (CleanFeedProcessor::ID_LIVE)->load() > 0.5f;
    const bool capturing = apvts.getRawParameterValue (CleanFeedProcessor::ID_CAPTURE)->load() > 0.5f;

    limiterActive_ = (modeNow != 0) && ! capturing;
    duckActive_    = ! capturing && (modeNow == 1 || (modeNow == 2 && liveNow));

    for (auto* s : { &bbThr, &bbAtk, &bbRel })
    {
        s->setEnabled (limiterActive_);
        s->setAlpha (limiterActive_ ? 1.0f : 0.35f);
    }
    for (auto* s : { &duckThr, &duckDepth })
    {
        s->setEnabled (duckActive_);
        s->setAlpha (duckActive_ ? 1.0f : 0.35f);
    }
    modeNotchBtn.setToggleState  (modeNow == 0, juce::dontSendNotification);
    modeDuckBtn.setToggleState   (modeNow == 1, juce::dontSendNotification);
    modeHybridBtn.setToggleState (modeNow == 2, juce::dontSendNotification);
}

void CleanFeedEditor::updateWindow()
{
    const int w = listOpen_ ? 1000 : 700;
    int h = 570;
    if (sensOpen_) h += 48;
    if (bbOpen_)   h += 140;

    softThr.setVisible (sensOpen_);
    hardThr.setVisible (sensOpen_);
    staticThr.setVisible (sensOpen_);
    fastThr.setVisible (sensOpen_);
    bbThr.setVisible (bbOpen_);
    bbAtk.setVisible (bbOpen_);
    bbRel.setVisible (bbOpen_);
    duckThr.setVisible (bbOpen_);
    duckDepth.setVisible (bbOpen_);
    listPanel_->setVisible (listOpen_);
    modeNotchBtn.setVisible (bbOpen_);
    modeDuckBtn.setVisible (bbOpen_);
    modeHybridBtn.setVisible (bbOpen_);
    updateSafetyState();

    setSize (w, h);
    resized();
    // Whole-button blink: green = duck, red = limiter. Toggles every 4 ticks.
    {
        const float lim = proc.getLimiterReduction();
        const float dck = proc.getDuckReduction();
        const bool active = (lim > 0.5f) || (dck > 0.5f);

        if (++bbBlinkTick_ >= 4) { bbBlinkTick_ = 0; bbBlink_ = ! bbBlink_; }

        if (active && bbBlink_)
        {
            const juce::uint32 c = (lim > 0.5f) ? 0xcc5a2b2b : 0xcc2e5a3a;
            bbBtn.getProperties().set ("blinkColour", (int) c);
        }
        else
            bbBtn.getProperties().remove ("blinkColour");

        if (bbBtnWasActive_ != (active && bbBlink_) || active != bbWasActive_)
            bbBtn.repaint();
        bbWasActive_ = active;
        bbBtnWasActive_ = (active && bbBlink_);
    }

    if (listOpen_) listPanel_->refresh();
}

void CleanFeedEditor::resized()
{
    auto area = getLocalBounds().reduced (kMargin);

    if (listOpen_)
    {
        auto side = area.removeFromRight (290);
        area.removeFromRight (10);
        listPanel_->setBounds (side);
        listPanel_->resized();
    }

    auto header = area.removeFromTop (50);
    title.setBounds (header.removeFromTop (30));
    subtitle.setBounds (header);

    area.removeFromTop (8);
    area.removeFromTop (8);

    // ---- main row: buttons on the left, three knobs on the right --------
    auto main = area.removeFromTop (150);
    auto left = main.removeFromLeft (110);
    sensBtn.setBounds (left.removeFromTop (22).reduced (0, 1));
    left.removeFromTop (3);
    bbBtn.setBounds   (left.removeFromTop (22).reduced (0, 1));
    left.removeFromTop (3);
    listBtn.setBounds (left.removeFromTop (22).reduced (0, 1));
    left.removeFromTop (3);
    liveBtn.setBounds (left.removeFromTop (22).reduced (0, 1));
    left.removeFromTop (3);
    smartBtn.setBounds (left.removeFromTop (22).reduced (0, 1));
    left.removeFromTop (3);
    capBtn.setBounds (left.removeFromTop (22).reduced (0, 1));

    main.removeFromLeft (10);
    const int w = main.getWidth() / 4;
    depth.setBounds  (main.removeFromLeft (w).reduced (3, 0));
    hold.setBounds   (main.removeFromLeft (w).reduced (3, 0));
    output.setBounds (main.removeFromLeft (w).reduced (3, 0));
    mix.setBounds    (main.reduced (3, 0));

    // ---- sensitivity panel -----------------------------------------------
    if (sensOpen_)
    {
        area.removeFromTop (4);
        sensCaptionArea = area.removeFromTop (14);
        auto row = area.removeFromTop (30);
        const int sw = row.getWidth() / 4;
        auto place = [&] (juce::Slider& s, const char*)
        {
            auto cell = row.removeFromLeft (sw);
            cell.removeFromLeft (56);            // label gutter
            s.setBounds (cell.reduced (2, 2));
        };
        place (softThr, "");
        place (hardThr, "");
        place (staticThr, "");
        place (fastThr, "");
    }

    // ---- safety panel: mode + limiter + duck ----------------------------
    if (bbOpen_)
    {
        area.removeFromTop (4);
        auto panel = area.removeFromTop (140);
        auto modeRow = panel.removeFromTop (24);
        bbModeArea = modeRow;
        int mx = modeRow.getX() + 52;
        const int mbw = 66, mgap = 6;
        modeNotchBtn.setBounds  (mx, modeRow.getY() + 1, mbw, 21); mx += mbw + mgap;
        modeDuckBtn.setBounds   (mx, modeRow.getY() + 1, mbw, 21); mx += mbw + mgap;
        modeHybridBtn.setBounds (mx, modeRow.getY() + 1, mbw, 21);
        panel.removeFromTop (4);
        auto knobs = panel.removeFromLeft (panel.getWidth() - 190);
        knobs.removeFromTop (13);                 // caption strip
        const int kw = knobs.getWidth() / 5;
        bbThr.setBounds     (knobs.removeFromLeft (kw).reduced (1, 0));
        bbAtk.setBounds     (knobs.removeFromLeft (kw).reduced (1, 0));
        bbRel.setBounds     (knobs.removeFromLeft (kw).reduced (1, 0));
        duckThr.setBounds   (knobs.removeFromLeft (kw).reduced (1, 0));
        duckDepth.setBounds (knobs.reduced (1, 0));
        bbGraphArea = panel.reduced (4);
    }

    // ---- spectrum ---------------------------------------------------------
    area.removeFromTop (8);
    const int bottomBlock = 26 + 8 + 28;
    spectrumArea = area.removeFromTop (juce::jmax (80, area.getHeight() - bottomBlock - 8));

    area.removeFromTop (8);

    auto lamps = area.removeFromTop (26);
    humButton.setBounds (lamps.removeFromLeft (124).reduced (0, 2));
    hpButton.setBounds  (lamps.removeFromLeft (116).reduced (0, 2));

    area.removeFromTop (8);

    auto row = area.removeFromTop (28);
    clearHardButton.setBounds   (row.removeFromLeft (112).reduced (0, 2));
    row.removeFromLeft (6);
    clearStaticButton.setBounds (row.removeFromLeft (112).reduced (0, 2));
    row.removeFromLeft (8);
    lockButton.setBounds        (row.removeFromLeft (128).reduced (0, 2));
    bypassButton.setBounds      (row.removeFromRight (94).reduced (0, 2));
}

void CleanFeedEditor::paint (juce::Graphics& g)
{
    paintHardware (g);

    g.setColour (juce::Colour (kDim));
    g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
    for (auto* s : { &depth, &hold, &output, &mix })
        g.drawText (s->getName(), s->getX(), s->getY() - 15, s->getWidth(), 13,
                    juce::Justification::centred);

    if (sensOpen_)
    {
        g.setColour (juce::Colour (kDim));
        g.setFont (juce::FontOptions (9.0f));
        g.drawText ("SENSITIVITY  ·  left = less   →   right = more  ·  0 % = OFF",
                    sensCaptionArea.reduced (2, 0), juce::Justification::centredLeft);
        const char* names[4] = { "SOFT", "HARD", "STATIC", "FAST" };
        juce::Slider* sl[4] = { &softThr, &hardThr, &staticThr, &fastThr };
        for (int i = 0; i < 4; ++i)
        {
            g.setColour (juce::Colour (kDim));
            g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
            g.drawText (names[i], sl[i]->getX() - 54, sl[i]->getY() + 2, 52, 14,
                        juce::Justification::right);
        }
    }

    if (bbOpen_)
    {
        const int modeNow = (int) apvts.getRawParameterValue (CleanFeedProcessor::ID_MODE)->load();
        const bool capturing = apvts.getRawParameterValue (CleanFeedProcessor::ID_CAPTURE)->load() > 0.5f;
        const bool liveNow = apvts.getRawParameterValue (CleanFeedProcessor::ID_LIVE)->load() > 0.5f;
        g.setColour (juce::Colour (kDim));
        g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
        g.drawText ("MODE", bbModeArea.getX(), bbModeArea.getY(), 46, 22,
                    juce::Justification::centredLeft);
        juce::String hint;
        if (capturing) hint = "CAPTURE: hard only";
        else if (modeNow == 0) hint = "safety off";
        else if (modeNow == 2 && ! liveNow) hint = "duck: LIVE only";
        if (hint.isNotEmpty())
        {
            g.setColour (juce::Colour (kDim).withAlpha (0.9f));
            g.setFont (juce::FontOptions (9.0f));
            g.drawText (hint, bbModeArea.reduced (2, 0), juce::Justification::centredRight);
        }
        g.setColour (juce::Colour (kDim));
        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
        for (auto* s : { &bbThr, &bbAtk, &bbRel, &duckThr, &duckDepth })
            g.drawText (s->getName(), s->getX(), s->getY() - 13, s->getWidth(), 12,
                        juce::Justification::centred);
        paintLimiterGraph (g);
    }

    paintSpectrum (g);

    g.setColour (juce::Colour (0xff6b6252));
    g.setFont (juce::FontOptions (9.0f));
    g.drawText ("v3.9.25", juce::Rectangle<int> (kMargin, 62, 120, 12),
                juce::Justification::topLeft);
}

void CleanFeedEditor::paintHardware (juce::Graphics& g)
{
    auto full = getLocalBounds().toFloat();

    juce::ColourGradient bg (juce::Colour (0xff232120), 0.0f, 0.0f,
                             juce::Colour (0xff151412), 0.0f, full.getBottom(), false);
    g.setGradientFill (bg);
    g.fillRect (full);

    g.setColour (juce::Colours::white.withAlpha (0.015f));
    for (int y = 0; y < getHeight(); y += 3)
        g.drawHorizontalLine (y, 0.0f, (float) getWidth());

    auto panel = full.reduced (8.0f);
    g.setColour (juce::Colour (kFace));
    g.fillRoundedRectangle (panel, 10.0f);

    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.drawHorizontalLine ((int) panel.getY() + 1, panel.getX() + 10.0f, panel.getRight() - 10.0f);
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.drawHorizontalLine ((int) panel.getBottom() - 1, panel.getX() + 10.0f, panel.getRight() - 10.0f);
    g.setColour (juce::Colour (0xff3a352e));
    g.drawRoundedRectangle (panel, 10.0f, 1.2f);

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

    g.setColour (juce::Colour (0xff0e0d0c));
    g.fillRect (kMargin, 78, getWidth() - 2 * kMargin, 2);
    g.setColour (juce::Colours::white.withAlpha (0.05f));
    g.fillRect (kMargin, 80, getWidth() - 2 * kMargin, 1);
}

void CleanFeedEditor::paintLimiterGraph (juce::Graphics& g)
{
    if (! bbOpen_ || bbGraphArea.isEmpty()) return;

    g.setOpacity (limiterActive_ ? 1.0f : 0.35f);
    auto p = bbGraphArea.toFloat();
    g.setColour (juce::Colour (0xff0c0f0d));
    g.fillRoundedRectangle (p, 4.0f);
    g.setColour (juce::Colour (0xff3a352e));
    g.drawRoundedRectangle (p, 4.0f, 1.0f);

    auto plot = p.reduced (6.0f);
    const float thr = bbThr.getValue();

    // transfer curve: input dB (min .. max) with the same scale on both axes
    juce::Path curve;
    for (int i = 0; i <= 40; ++i)
    {
        const float t   = (float) i / 40.0f;
        const float inDb = -48.0f + t * 48.0f;
        const float outDb = std::min (inDb, thr);
        const float x = plot.getX() + t * plot.getWidth();
        const float y = plot.getBottom() - (outDb + 48.0f) / 48.0f * plot.getHeight();
        if (i == 0) curve.startNewSubPath (x, y); else curve.lineTo (x, y);
    }
    g.setColour (juce::Colour (kGreen).withAlpha (0.85f));
    g.strokePath (curve, juce::PathStrokeType (1.4f));

    const float ty = plot.getBottom() - (thr + 48.0f) / 48.0f * plot.getHeight();
    g.setColour (juce::Colour (kAmber).withAlpha (0.55f));
    g.drawHorizontalLine ((int) ty, plot.getX(), plot.getRight());

    g.setColour (juce::Colour (kDim));
    g.setFont (juce::FontOptions (8.0f));
    g.drawText ("IN → OUT", (int) plot.getX(), (int) plot.getY() + 1, 60, 9,
                juce::Justification::left);
    g.setOpacity (1.0f);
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

    const int nHard = proc.getHardNotches();
    const int nStat = proc.getStaticNotches();
    const int nSoft = proc.getSoftNotches();
    const int nFast = proc.getFastNotches();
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
    const bool capturing = apvts.getRawParameterValue (CleanFeedProcessor::ID_CAPTURE)->load() > 0.5f;
    juce::String status = juce::String (nHard) + " HARD   " + juce::String (nStat) + " STATIC   "
                        + juce::String (nSoft) + " SOFT   " + juce::String (nFast) + " FAST";
    if (capturing || proc.getCapturedCount() > 0)
        status = juce::String (proc.getCapturedCount()) + " CAPTURED   |   " + status;
    g.setColour (capturing ? juce::Colour (kRed) : juce::Colour (kDim));
    g.drawText (status, (int) panel.getRight() - 330, (int) panel.getY() + 6, 320, 14,
                juce::Justification::right);

    auto plot = juce::Rectangle<float> (panel.getX() + 38.0f, panel.getY() + 26.0f,
                                        panel.getWidth() - 48.0f, panel.getHeight() - 48.0f);

    g.setColour (juce::Colour (0xff080a09));
    g.fillRect (plot);

    g.setFont (juce::FontOptions (8.0f));
    for (int db = 0; db >= -50; db -= 10)
    {
        const float y = plot.getBottom() - (float) (db + 50) / 50.0f * plot.getHeight();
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

    // Notch bells: x = frequency, width = f/Q, height = depth in dB (0 dB top).
    {
        dsp::FeedbackSuppressor::NotchInfo list[40];
        const int nl = proc.getNotchList (list, 40);
        const int modeNow = (int) apvts.getRawParameterValue (CleanFeedProcessor::ID_MODE)->load();
        const bool capturing = apvts.getRawParameterValue (CleanFeedProcessor::ID_CAPTURE)->load() > 0.5f;
        auto tierApplied = [&] (int type)
        {
            if (type == 0) return modeNow != 1 || capturing;   // hard
            if (type == 1) return modeNow != 1 && ! capturing;  // static
            return ! capturing;                                // soft, fast
        };
        const float pxPerLog = plot.getWidth() / std::log2 (kFMax / kFMin);
        g.saveState();
        g.reduceClipRegion (plot.toNearestInt());
        for (int i = 0; i < nl; ++i)
        {
            const auto& n = list[i];
            if (n.freq <= kFMin || n.freq >= kFMax) continue;
            const bool on = n.enabled && tierApplied (n.type);
            const float q  = std::max (0.5f, n.q);
            const float bw = n.freq / q;
            const float ratio = std::max (1.001f, (n.freq + bw * 0.5f) / std::max (1.0f, n.freq - bw * 0.5f));
            const float halfPx = std::max (2.5f, 0.5f * std::log2 (ratio) * pxPerLog);
            const float cx = plot.getX() + logPos (n.freq) * plot.getWidth();
            const float depthPx = juce::jlimit (0.0f, plot.getHeight(),
                                                (std::max (0.0f, -n.depthDb) / 50.0f) * plot.getHeight());
            const juce::Colour col = typeColour (n.type);
            const float lineA = on ? (n.type == 2 ? 0.45f : 0.85f) : 0.22f;
            const float fillA = on ? (n.type == 2 ? 0.05f : 0.13f) : 0.03f;
            if (depthPx > 0.5f)
            {
                juce::Path bell;
                const int steps = 28;
                for (int s = 0; s <= steps; ++s)
                {
                    const float t = -2.5f + 5.0f * (float) s / (float) steps;
                    const float x = cx + t * halfPx;
                    const float amp = std::exp (-std::log (2.0f) * t * t);   // FWHM at t = ±1
                    const float y = plot.getY() + depthPx * amp;
                    if (s == 0) bell.startNewSubPath (x, y); else bell.lineTo (x, y);
                }
                juce::Path fill (bell);
                fill.lineTo (cx + 2.5f * halfPx, plot.getY());
                fill.lineTo (cx - 2.5f * halfPx, plot.getY());
                fill.closeSubPath();
                g.setColour (col.withAlpha (fillA));
                g.fillPath (fill);
                g.setColour (col.withAlpha (lineA));
                g.strokePath (bell, juce::PathStrokeType (1.3f));
            }
            // centre tick so frequency stays visible for a shallow/off notch
            g.setColour (col.withAlpha (lineA * 0.8f));
            g.drawVerticalLine ((int) cx, plot.getY(), plot.getY() + 6.0f);
        }
        g.restoreState();
    }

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

    const bool bypassed = byp;
    if (bypassed)
    {
        g.setColour (juce::Colours::black.withAlpha (0.62f));
        g.fillRect (plot);
        g.setColour (juce::Colour (kRed).withAlpha (0.75f));
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText ("BYPASS", (int) plot.getX(), (int) plot.getCentreY() - 8,
                    (int) plot.getWidth(), 16, juce::Justification::centred);
    }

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

    auto meter = juce::Rectangle<float> (plot.getX(), panel.getBottom() - 12.0f,
                                         plot.getWidth(), 3.0f);
    g.setColour (juce::Colour (0xff1c1a17));
    g.fillRect (meter);
    const float lvl = juce::jlimit (0.0f, 1.0f, proc.getInputLevel());
    g.setColour (lvl > 0.9f ? juce::Colour (kRed)
                            : (lvl > 0.65f ? juce::Colour (kAmber) : juce::Colour (kGreen)));
    g.fillRect (meter.withWidth (meter.getWidth() * lvl));
}

void CleanFeedEditor::debugOpenPanels (bool sens, bool bb, bool list)
{
    sensBtn.setToggleState (sens, juce::dontSendNotification);
    bbBtn.setToggleState   (bb,   juce::dontSendNotification);
    listBtn.setToggleState (list, juce::dontSendNotification);
    sensOpen_ = sens; bbOpen_ = bb; listOpen_ = list;
    updateWindow();
}

void CleanFeedEditor::timerCallback()
{
    updateSafetyState();
    const bool hp = apvts.getRawParameterValue (CleanFeedProcessor::ID_HP)->load() > 0.5f;
    if (humButton.isEnabled() == hp)
    {
        humButton.setEnabled (! hp);
        humButton.repaint();
    }

    // Whole-button blink: green = duck, red = limiter. Toggles every 4 ticks.
    {
        const float lim = proc.getLimiterReduction();
        const float dck = proc.getDuckReduction();
        const bool active = (lim > 0.5f) || (dck > 0.5f);

        if (++bbBlinkTick_ >= 4) { bbBlinkTick_ = 0; bbBlink_ = ! bbBlink_; }

        if (active && bbBlink_)
        {
            const juce::uint32 c = (lim > 0.5f) ? 0xcc5a2b2b : 0xcc2e5a3a;
            bbBtn.getProperties().set ("blinkColour", (int) c);
        }
        else
            bbBtn.getProperties().remove ("blinkColour");

        if (bbBtnWasActive_ != (active && bbBlink_) || active != bbWasActive_)
            bbBtn.repaint();
        bbWasActive_ = active;
        bbBtnWasActive_ = (active && bbBlink_);
    }

    if (listOpen_) listPanel_->refresh();

    repaint (spectrumArea.expanded (4));
    if (bbOpen_) repaint (bbGraphArea.expanded (4));
}