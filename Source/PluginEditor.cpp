#include "PluginEditor.h"
#include <complex>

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

    juce::Rectangle<float> spectrumPlotRect (juce::Rectangle<int> area)
    {
        auto p = area.toFloat();
        return { p.getX() + 38.0f, p.getY() + 26.0f, p.getWidth() - 48.0f, p.getHeight() - 48.0f };
    }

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
// The frequency is a number, not a fader: single click selects the row,
// double click lets the user type a new frequency in Hz.
// ===========================================================================
class FreqLabel : public juce::Label
{
public:
    std::function<void()> onSingleClick;

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.getNumberOfClicks() == 1 && onSingleClick) onSingleClick();
    }
};

class NotchRow : public juce::Component
{
public:
    static constexpr int kNumberW = 16;
    static constexpr int kChipW = 46;

    NotchRow()
    {
        addAndMakeVisible (freqLabel);
        addAndMakeVisible (lock);
        addAndMakeVisible (palm);

        freqLabel.setEditable (false, true, false);
        freqLabel.setJustificationType (juce::Justification::centredLeft);
        freqLabel.setFont (juce::FontOptions (12.0f));
        freqLabel.setColour (juce::Label::textColourId, juce::Colour (kCream));
        freqLabel.setColour (juce::Label::backgroundColourId, juce::Colour (0xff151412));
        freqLabel.setColour (juce::Label::outlineColourId, juce::Colour (0xff4a443b));
        freqLabel.setColour (juce::Label::textWhenEditingColourId, juce::Colour (kCream));
        freqLabel.setColour (juce::Label::backgroundWhenEditingColourId, juce::Colour (0xff0b0d0b));
        freqLabel.setColour (juce::Label::outlineWhenEditingColourId, juce::Colour (kAmber));
        freqLabel.setBorderSize (juce::BorderSize<int> (0, 6, 0, 6));
        freqLabel.setTooltip ("Click to select  ·  double-click to type a frequency in Hz");
        freqLabel.onSingleClick = [this]
        {
            touch();
            if (onSelect) onSelect (id);
        };
        freqLabel.onTextChange = [this]
        {
            if (updating) return;
            const auto t = freqLabel.getText().trim();
            const float v = (float) t.getFloatValue();
            if (v <= 0.0f)
            {
                freqLabel.setText (juce::String (juce::roundToInt (shownFreq_)) + " Hz",
                                   juce::dontSendNotification);
                return;
            }
            const float f = juce::jlimit (100.0f, 16000.0f, v);
            shownFreq_ = f;
            touch();
            if (onFreq) onFreq (id, f);
        };

        lock.setButtonText ("L");
        lock.setClickingTogglesState (true);
        lock.setColour (juce::TextButton::textColourOnId, juce::Colour (kAmber));
        lock.setTooltip ("Lock this notch");
        lock.onClick = [this]
        {
            if (onSelect) onSelect (id);
            if (! updating && onLock) { touch(); onLock (id, lock.getToggleState()); }
        };

        palm.setTooltip ("Manual: user-owned frequency, Q and depth; never moves, repeats or releases on its own");
        palm.onClick = [this]
        {
            if (onSelect) onSelect (id);
            if (! updating && onManual) { touch(); onManual (id, palm.getToggleState()); }
        };
    }

    std::function<void (int, float)> onFreq;
    std::function<void (int, bool)>  onLock;
    std::function<void (int, bool)>  onManual;
    std::function<void (int, bool)>  onEnabled;
    std::function<void (int)>        onSelect;

    // True while the user is typing in this row: the list must not re-sort
    // or overwrite the field under the cursor.
    bool isBusy() const
    {
        const auto dt = juce::Time::getMillisecondCounter() - lastTouch_;
        return freqLabel.isBeingEdited() || dt < 400;
    }

    void refresh (const dsp::FeedbackSuppressor::NotchInfo& n, int number)
    {
        updating = true;
        id   = n.id;
        type = n.type;
        number_ = number;
        shownFreq_ = n.freq;
        enabled_ = n.enabled;
        occupied = true;
        setAlpha (enabled_ ? 1.0f : 0.5f);
        if (! freqLabel.isBeingEdited())
            freqLabel.setText (juce::String (juce::roundToInt (n.freq)) + " Hz",
                               juce::dontSendNotification);
        lock.setToggleState ((type == 0 || type == 1) && n.locked, juce::dontSendNotification);
        palm.setToggleState ((type != 3) && n.manual, juce::dontSendNotification);
        freqLabel.setEnabled (true);
        lock.setEnabled (type == 0 || type == 1);
        palm.setEnabled (type != 3);
        freqLabel.setVisible (true);
        lock.setVisible (true);
        palm.setVisible (true);
        updating = false;
        repaint();
    }

    int rowId() const { return id; }
    bool isOccupied() const { return occupied; }
    void setSelected (bool s) { if (selected_ != s) { selected_ = s; repaint(); } }

    void clearRow()
    {
        updating = true;
        id = 0;
        type = -1;
        number_ = 0;
        shownFreq_ = 0.0f;
        enabled_ = true;
        selected_ = false;
        occupied = false;
        setAlpha (1.0f);
        freqLabel.setText ({}, juce::dontSendNotification);
        freqLabel.setEnabled (false);
        freqLabel.setVisible (false);
        lock.setEnabled (false);
        palm.setEnabled (false);
        lock.setVisible (false);
        palm.setVisible (false);
        lock.setToggleState (false, juce::dontSendNotification);
        palm.setToggleState (false, juce::dontSendNotification);
        updating = false;
        repaint();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! occupied) return;
        // Number column selects; the coloured type chip switches on/off.
        if (e.x >= kNumberW && e.x < kNumberW + kChipW)
        {
            if (onEnabled) onEnabled (id, ! enabled_);
        }
        else if (onSelect)
            onSelect (id);
    }

    void paint (juce::Graphics& g) override
    {
        if (occupied && selected_)
        {
            g.setColour (juce::Colour (kAmber).withAlpha (0.10f));
            g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f, 2.0f), 3.0f);
            g.setColour (juce::Colour (kAmber).withAlpha (0.8f));
            g.fillRect (0, 4, 2, getHeight() - 8);
        }

        if (number_ > 0)
        {
            g.setColour (selected_ ? juce::Colour (kAmber) : juce::Colour (kDim));
            g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
            g.drawText (juce::String (number_), 0, 0, kNumberW - 1, getHeight(),
                        juce::Justification::centred);
        }

        auto chip = juce::Rectangle<float> ((float) kNumberW + 2.0f, 5.0f,
                                            (float) kChipW - 4.0f, (float) getHeight() - 10.0f);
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
        r.removeFromLeft (kNumberW);
        lock.setBounds (r.removeFromRight (26).reduced (1, 3));
        palm.setBounds (r.removeFromRight (26).reduced (1, 3));
        r.removeFromLeft (kChipW);
        freqLabel.setBounds (r.reduced (2, 3));
    }

private:
    FreqLabel freqLabel;
    juce::TextButton lock;
    PalmButton palm;
    int  id = 0, type = -1, number_ = 0;
    bool occupied = false;
    bool enabled_ = true;
    bool selected_ = false;
    bool updating = false;
    float shownFreq_ = 0.0f;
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
            rows[i]->onSelect  = [this] (int id) { selectedId_ = id; if (onSelect) onSelect (id); };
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
            if (! row->isBusy()) row->refresh (n[i], i + 1);
        }

        for (int r = 0; r < kRows; ++r)
            rows[r]->setSelected (rows[r]->isOccupied() && rows[r]->rowId() == selectedId_);

        lastCount_ = count;
        repaint();
    }

    void setSelected (int id)
    {
        selectedId_ = id;
        int rowIndex = -1;
        for (int r = 0; r < kRows; ++r)
        {
            const bool on = rows[r]->isOccupied() && rows[r]->rowId() == selectedId_;
            rows[r]->setSelected (on);
            if (on && rowIndex < 0) rowIndex = r;
        }
        if (rowIndex >= 0)
        {
            const int maxY = juce::jmax (0, content.getHeight() - viewport.getHeight());
            viewport.setViewPosition (0, juce::jlimit (0, maxY,
                rowIndex * 30 - viewport.getHeight() / 2 + 15));
        }
    }

    std::function<void (int)> onSelect;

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
        g.drawText (juce::String (lastCount_) + "  ·  select · type: on/off",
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
    int selectedId_ = 0;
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
    listPanel_->onSelect = [this] (int id) { selectNotch (id); };

    configureKnob (selFreq, "FREQ", 100.0, 16000.0, 1000.0, " Hz");
    configureKnob (selQ, "Q", 4.0, 20.0, 10.0, "");
    configureKnob (selDepth, "DEPTH", -36.0, 0.0, -18.0, " dB");
    selFreq.setNumDecimalPlacesToDisplay (0);
    selQ.setNumDecimalPlacesToDisplay (1);
    selDepth.setNumDecimalPlacesToDisplay (1);
    selQ.setSkewFactor (1.0);
    selDepth.setSkewFactor (1.0);
    for (auto* s : { &selFreq, &selQ, &selDepth })
    {
        s->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 72, 16);
        addChildComponent (*s);
        s->setVisible (false);
    }
    for (auto* b : { &selOnBtn, &selManualBtn, &selLockBtn })
    {
        b->setClickingTogglesState (true);
        addChildComponent (*b);
        b->setVisible (false);
    }
    selOnBtn.setTooltip ("Switch this notch on/off");
    selManualBtn.setTooltip ("Manual: user-owned frequency, Q and depth; no auto moves, repeats or release");
    selLockBtn.setTooltip ("Lock: freeze this notch in the room map (global DEPTH still scales it)");
    selOnBtn.onClick = [this]
    {
        if (selectedNotchId_ == 0) return;
        proc.setNotchEnabled (selectedNotchId_, selOnBtn.getToggleState());
        selOnBtn.setButtonText (selOnBtn.getToggleState() ? "ON" : "OFF");
    };
    selManualBtn.onClick = [this]
    {
        if (selectedNotchId_ != 0) proc.setNotchManual (selectedNotchId_, selManualBtn.getToggleState());
    };
    selLockBtn.onClick = [this]
    {
        if (selectedNotchId_ != 0) proc.setNotchLocked (selectedNotchId_, selLockBtn.getToggleState());
    };
    for (auto* b : { &selPrevBtn, &selNextBtn })
    {
        b->setClickingTogglesState (false);
        addChildComponent (*b);
        b->setVisible (false);
    }
    selPrevBtn.setTooltip ("Previous notch in the list");
    selNextBtn.setTooltip ("Next notch in the list");
    selPrevBtn.onClick = [this] { navigateNotch (-1); };
    selNextBtn.onClick = [this] { navigateNotch (1); };
    selFreq.onValueChange = [this]
    {
        if (! updatingDetail_ && selectedNotchId_ != 0)
            proc.setNotchFreq (selectedNotchId_, (float) selFreq.getValue());
    };
    selQ.onValueChange = [this]
    {
        if (! updatingDetail_ && selectedNotchId_ != 0)
            proc.setNotchQ (selectedNotchId_, (float) selQ.getValue());
    };
    selDepth.onValueChange = [this]
    {
        if (! updatingDetail_ && selectedNotchId_ != 0)
            proc.setNotchDepth (selectedNotchId_, (float) selDepth.getValue());
    };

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

void CleanFeedEditor::selectNotch (int id)
{
    selectedNotchId_ = id;
    if (listPanel_ != nullptr) listPanel_->setSelected (id);
    updateDetailPanel (true);
    repaint();
}

void CleanFeedEditor::debugSelectFirstNotch()
{
    dsp::FeedbackSuppressor::NotchInfo list[40];
    const int nl = proc.getNotchList (list, 40);
    if (nl > 0) selectNotch (list[0].id);
}

void CleanFeedEditor::updateDetailPanel (bool force)
{
    dsp::FeedbackSuppressor::NotchInfo list[40];
    const int nl = proc.getNotchList (list, 40);
    const dsp::FeedbackSuppressor::NotchInfo* n = nullptr;
    int selectedIndex = 0;
    for (int i = 0; i < nl; ++i)
        if (list[i].id == selectedNotchId_) { n = &list[i]; selectedIndex = i; break; }

    if (n == nullptr && selectedNotchId_ != 0)
    {
        selectedNotchId_ = 0;
        if (listPanel_ != nullptr) listPanel_->setSelected (0);
        force = true;
    }

    const bool show = listOpen_ && n != nullptr;
    const bool changed = (show != hasSelection_);
    hasSelection_ = show;

    if (! show)
    {
        for (auto* s : { &selFreq, &selQ, &selDepth }) s->setVisible (false);
        for (auto* b : { &selOnBtn, &selManualBtn, &selLockBtn, &selPrevBtn, &selNextBtn })
            b->setVisible (false);
        detailIndex_ = 0; detailCount_ = 0;
        if (changed || force) repaint();
        return;
    }

    updatingDetail_ = true;
    detailIndex_ = selectedIndex + 1;
    detailCount_ = nl;
    const int type = n->type;
    if (force || detailType_ != type)
    {
        detailType_ = type;
        selFreq.setRange (100.0, 16000.0, 1.0);
        selFreq.setSkewFactorFromMidPoint (1000.0);
        const float qLo = 1.0f;                    // manual Q may go as low as 1.0
        const float qHi = (type <= 1) ? 20.0f : (type == 2 ? 12.0f : 45.0f);
        selQ.setRange (qLo, qHi, 0.1);
        selQ.setSkewFactor (1.0);
        selDepth.setRange ((type == 2) ? -12.0 : -36.0, 0.0, 0.1);
        selDepth.setSkewFactor (1.0);
    }

    const bool dragging = selFreq.isMouseButtonDown()
                       || selQ.isMouseButtonDown()
                       || selDepth.isMouseButtonDown();
    if (force || ! dragging)
    {
        selFreq.setValue (n->freq, juce::dontSendNotification);
        selQ.setValue (n->q, juce::dontSendNotification);
        selDepth.setValue (juce::jlimit (selDepth.getMinimum(), selDepth.getMaximum(),
                                         (double) n->depthDb), juce::dontSendNotification);
    }

    const bool fast = (type == 3);
    selFreq.setEnabled (! fast);
    selDepth.setEnabled (! fast);
    selManualBtn.setEnabled (! fast);
    selLockBtn.setEnabled ((type <= 1) && ! n->manual);
    selOnBtn.setToggleState (n->enabled, juce::dontSendNotification);
    selOnBtn.setButtonText (n->enabled ? "ON" : "OFF");
    selManualBtn.setToggleState (n->manual, juce::dontSendNotification);
    selLockBtn.setToggleState (n->locked, juce::dontSendNotification);

    for (auto* s : { &selFreq, &selQ, &selDepth })
    {
        s->setAlpha (s->isEnabled() ? 1.0f : 0.35f);
        s->setVisible (show);
    }
    selPrevBtn.setEnabled (nl > 1);
    selNextBtn.setEnabled (nl > 1);
    for (auto* b : { &selOnBtn, &selManualBtn, &selLockBtn, &selPrevBtn, &selNextBtn })
    {
        b->setAlpha (b->isEnabled() ? 1.0f : 0.45f);
        b->setVisible (show);
    }

    static const char* tn[4] = { "HARD", "STATIC", "SOFT", "FAST" };
    detailTitle_ = juce::String (tn[juce::jlimit (0, 3, type)]) + "  "
                 + juce::String (juce::roundToInt (n->freq)) + " Hz";
    updatingDetail_ = false;
    if (changed || force) repaint();
}

void CleanFeedEditor::navigateNotch (int dir)
{
    dsp::FeedbackSuppressor::NotchInfo list[40];
    const int nl = proc.getNotchList (list, 40);
    if (nl <= 0) return;
    int idx = -1;
    for (int i = 0; i < nl; ++i)
        if (list[i].id == selectedNotchId_) { idx = i; break; }
    idx = (idx < 0) ? 0 : (idx + dir + nl) % nl;
    selectNotch (list[idx].id);
}

bool CleanFeedEditor::graphPointToFreq (juce::Point<int> pos, float& outFreq) const
{
    if (spectrumArea.isEmpty()) return false;
    const auto plot = spectrumPlotRect (spectrumArea);
    if (! plot.contains (pos.toFloat())) return false;
    const float t = juce::jlimit (0.0f, 1.0f, ((float) pos.x - plot.getX()) / plot.getWidth());
    outFreq = kFMin * std::pow (kFMax / kFMin, t);
    return true;
}

int CleanFeedEditor::nearestGraphNotch (juce::Point<int> pos) const
{
    if (spectrumArea.isEmpty()) return 0;
    const auto plot = spectrumPlotRect (spectrumArea);
    if (! plot.contains (pos.toFloat())) return 0;
    dsp::FeedbackSuppressor::NotchInfo list[40];
    const int nl = proc.getNotchList (list, 40);
    int bestId = 0;
    float bestD = 18.0f;   // click radius in pixels
    for (int i = 0; i < nl; ++i)
    {
        if (list[i].freq < kFMin || list[i].freq > kFMax) continue;
        const float cx = plot.getX() + logPos (list[i].freq) * plot.getWidth();
        const float d = std::abs (cx - (float) pos.x);
        if (d <= bestD) { bestD = d; bestId = list[i].id; }
    }
    return bestId;
}

void CleanFeedEditor::addNotchAt (float freq)
{
    if (! listOpen_)
    {
        listOpen_ = true;
        listBtn.setToggleState (true, juce::dontSendNotification);
        updateWindow();
    }
    dsp::FeedbackSuppressor::NotchInfo list[40];
    const int nl = proc.getNotchList (list, 40);
    pendingAddIds_.clear();
    for (int i = 0; i < nl; ++i) pendingAddIds_.push_back (list[i].id);
    pendingAdd_ = true;
    pendingAddTicks_ = 0;
    proc.addManualNotch (juce::jlimit (100.0f, 16000.0f, freq));
}

void CleanFeedEditor::mouseDown (const juce::MouseEvent& e)
{
    if (e.getNumberOfClicks() != 1) return;
    float f = 0.0f;
    if (! graphPointToFreq (e.getPosition(), f)) return;
    const int id = nearestGraphNotch (e.getPosition());
    if (id != 0)
    {
        if (! listOpen_)
        {
            listOpen_ = true;
            listBtn.setToggleState (true, juce::dontSendNotification);
            updateWindow();
        }
        selectNotch (id);
    }
    else if (selectedNotchId_ != 0)
        selectNotch (0);
}

void CleanFeedEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    float f = 0.0f;
    if (! graphPointToFreq (e.getPosition(), f)) return;
    if (nearestGraphNotch (e.getPosition()) != 0) return;   // selection, not adding
    addNotchAt (f);
}

void CleanFeedEditor::updateWindow()
{
    const int w = listOpen_ ? 1000 : 700;
    int h = 570;
    if (sensOpen_) h += 48;
    if (bbOpen_)   h += 140;
    if (listOpen_) h += 94;   // selected-notch strip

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
    updateDetailPanel (true);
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

    // ---- selected-notch detail strip ------------------------------------
    if (listOpen_)
    {
        area.removeFromTop (6);
        detailArea = area.removeFromTop (88);
        auto d = detailArea;
        d.removeFromLeft (104);
        for (auto* s : { &selFreq, &selQ, &selDepth })
        {
            auto cell = d.removeFromLeft (96);
            cell.removeFromTop (14);
            s->setBounds (cell.reduced (10, 0));
        }
        d.removeFromLeft (8);
        const int bw = 68, gap = 6;
        const int by = detailArea.getCentreY() - 12;
        int bx = d.getX();
        selOnBtn.setBounds (bx, by, bw, 24); bx += bw + gap;
        selManualBtn.setBounds (bx, by, bw, 24); bx += bw + gap;
        selLockBtn.setBounds (bx, by, bw, 24);
        selPrevBtn.setBounds (detailArea.getX() + 12, detailArea.getY() + 54, 26, 22);
        selNextBtn.setBounds (detailArea.getX() + 42, detailArea.getY() + 54, 26, 22);
    }
    else
        detailArea = {};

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

    if (listOpen_ && ! detailArea.isEmpty())
    {
        auto d = detailArea.toFloat();
        g.setColour (juce::Colour (0xff0c0f0d));
        g.fillRoundedRectangle (d, 5.0f);
        g.setColour (juce::Colour (0xff3a352e));
        g.drawRoundedRectangle (d, 5.0f, 1.0f);
        if (! hasSelection_)
        {
            g.setColour (juce::Colour (kDim));
            g.setFont (juce::FontOptions (10.0f));
            g.drawText ("SELECT A NOTCH IN THE LIST OR ON THE GRAPH  ·  DOUBLE-CLICK EMPTY GRAPH TO ADD",
                        detailArea.reduced (12, 0), juce::Justification::centred);
        }
        else
        {
            g.setColour (juce::Colour (kDim));
            g.setFont (juce::FontOptions (8.0f, juce::Font::bold));
            g.drawText ("SELECTED  " + juce::String (detailIndex_) + " / " + juce::String (detailCount_),
                        detailArea.getX() + 12, detailArea.getY() + 18, 92, 10,
                        juce::Justification::centredLeft);
            g.setColour (juce::Colour (kCream));
            g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.drawText (detailTitle_, detailArea.getX() + 12, detailArea.getY() + 32, 92, 14,
                        juce::Justification::centredLeft);
            for (auto* s : { &selFreq, &selQ, &selDepth })
            {
                g.setColour (juce::Colour (kDim));
                g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
                g.drawText (s->getName(), s->getX(), s->getY() - 14, s->getWidth(), 12,
                            juce::Justification::centred);
            }
        }
    }

    paintSpectrum (g);

    g.setColour (juce::Colour (0xff6b6252));
    g.setFont (juce::FontOptions (9.0f));
    g.drawText ("v3.9.27", juce::Rectangle<int> (kMargin, 62, 120, 12),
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

    // Notch bells: exact magnitude response of the actual biquad (RBJ notch)
    // including the dry/wet mix that sets the depth. x = log frequency,
    // y = attenuation in dB on the 0…−50 dB scale. Width is therefore the real
    // f/Q behaviour, not a stylised Gaussian; soft is lifted a little (min 3.5 dB)
    // and drawn brighter so the shallow tier stays visible.
    {
        dsp::FeedbackSuppressor::NotchInfo list[40];
        const int nl = proc.getNotchList (list, 40);
        const int modeNow = (int) apvts.getRawParameterValue (CleanFeedProcessor::ID_MODE)->load();
        const bool capturing = apvts.getRawParameterValue (CleanFeedProcessor::ID_CAPTURE)->load() > 0.5f;
        const double sr = (proc.getSampleRate() > 1000.0 ? proc.getSampleRate() : 48000.0);
        auto tierApplied = [&] (int type)
        {
            if (type == 0) return modeNow != 1 || capturing;   // hard
            if (type == 1) return modeNow != 1 && ! capturing;  // static
            return ! capturing;                                // soft, fast
        };
        auto responseDb = [&] (double f, double f0, double q, double depthDb) -> double
        {
            f0 = juce::jlimit (30.0, sr * 0.45, f0);
            q  = std::max (0.5, q);
            const double w0 = 2.0 * M_PI * f0 / sr;
            const double cw = std::cos (w0);
            const double alpha = std::sin (w0) / (2.0 * q);
            const double a0 = 1.0 + alpha;
            const double b0 = 1.0 / a0, b1 = -2.0 * cw / a0, b2 = 1.0 / a0;
            const double a1 = -2.0 * cw / a0, a2 = (1.0 - alpha) / a0;
            const double w = 2.0 * M_PI * f / sr;
            const double c1 = std::cos (w), s1 = std::sin (w);
            const double c2 = std::cos (2.0 * w), s2 = std::sin (2.0 * w);
            const std::complex<double> z1 (c1, -s1), z2 (c2, -s2);
            const std::complex<double> num = b0 + b1 * z1 + b2 * z2;
            const std::complex<double> den = 1.0 + a1 * z1 + a2 * z2;
            const std::complex<double> h = num / den;
            const double amp = std::pow (10.0, depthDb / 20.0);
            const double mix = juce::jlimit (0.0, 0.99999, 1.0 - amp);
            const std::complex<double> he = (1.0 - mix) + mix * h;
            return -20.0 * std::log10 (std::max (1.0e-9, std::abs (he)));
        };

        g.saveState();
        g.reduceClipRegion (plot.toNearestInt());
        // Drop the 0 dB tail line: only the part of the response that actually
        // attenuates something is interesting (and the top edge stays clean).
        auto bellClip = plot.toNearestInt();
        bellClip.removeFromTop (2);
        g.reduceClipRegion (bellClip);
        for (int i = 0; i < nl; ++i)
        {
            const auto& n = list[i];
            if (n.freq <= kFMin || n.freq >= kFMax) continue;
            const bool on = n.enabled && tierApplied (n.type);
            const bool sel = (n.id == selectedNotchId_);
            const float q  = std::max (0.5f, n.q);
            const float bw = n.freq / q;
            float depthDb = n.depthDb;
            if (n.type == 2 && depthDb < 0.0f) depthDb = std::min (depthDb, -3.5f); // soft visibility
            const float halfLog = 0.5f * std::log2 (std::max (1.001f,
                                      (n.freq + bw * 0.5f) / std::max (1.0f, n.freq - bw * 0.5f)));
            const float h4 = std::min (1.30f, 4.0f * halfLog);

            std::vector<float> offs;
            offs.reserve (90);
            if (h4 < 1.29f)
                for (int s = 0; s < 10; ++s) offs.push_back (-1.30f + (1.30f - h4) * (float) s / 10.0f);
            for (int s = 0; s <= 64; ++s) offs.push_back (-h4 + 2.0f * h4 * (float) s / 64.0f);
            if (h4 < 1.29f)
                for (int s = 1; s <= 10; ++s) offs.push_back (h4 + (1.30f - h4) * (float) s / 10.0f);

            // Sample the response, then trim the 0 dB tails: only the part that
            // actually attenuates keeps the plot clean (no baseline along the top).
            const float trimDb = std::min (1.5f, std::max (0.3f, -depthDb * 0.4f));
            std::vector<float> xs, ys;
            std::vector<double> as;
            xs.reserve (offs.size()); ys.reserve (offs.size()); as.reserve (offs.size());
            for (float off : offs)
            {
                const double f = (double) n.freq * std::pow (2.0, (double) off);
                const float x = plot.getX() + logPos ((float) f) * plot.getWidth();
                const double att = responseDb (f, n.freq, q, depthDb);
                const float y = plot.getY()
                              + juce::jlimit (0.0f, 50.0f, (float) att) / 50.0f * plot.getHeight();
                xs.push_back (x); ys.push_back (y); as.push_back (att);
            }
            int i0 = -1, i1 = -1;
            for (int k = 0; k < (int) as.size(); ++k)
            {
                if (as[(size_t) k] >= (double) trimDb) { if (i0 < 0) i0 = k; i1 = k; }
            }
            if (i0 < 0 || i1 <= i0) continue;

            juce::Path curve;
            for (int k = i0; k <= i1; ++k)
            {
                if (k == i0) curve.startNewSubPath (xs[(size_t) k], ys[(size_t) k]);
                else         curve.lineTo (xs[(size_t) k], ys[(size_t) k]);
            }
            juce::Path fill (curve);
            fill.lineTo (xs[(size_t) i1], plot.getY());
            fill.lineTo (xs[(size_t) i0], plot.getY());
            fill.closeSubPath();

            const juce::Colour col = typeColour (n.type);
            float lineA = on ? (n.type == 2 ? 0.90f : 0.86f) : 0.20f;
            float fillA = on ? (n.type == 2 ? 0.16f : 0.13f) : 0.03f;
            if (sel) { lineA = std::max (lineA, on ? 1.0f : 0.55f); fillA += 0.06f; }
            g.setColour (col.withAlpha (fillA));
            g.fillPath (fill);
            g.setColour (col.withAlpha (lineA));
            g.strokePath (curve, juce::PathStrokeType (sel ? 2.0f : 1.35f));

            const float cx = plot.getX() + logPos (n.freq) * plot.getWidth();
            g.setColour (col.withAlpha (lineA * 0.8f));
            g.drawVerticalLine ((int) cx, plot.getY(), plot.getY() + (sel ? 10.0f : 6.0f));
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

    if (pendingAdd_)
    {
        dsp::FeedbackSuppressor::NotchInfo list[40];
        const int nl = proc.getNotchList (list, 40);
        bool done = false;
        for (int i = 0; i < nl && ! done; ++i)
        {
            bool known = false;
            for (int id : pendingAddIds_) if (id == list[i].id) { known = true; break; }
            if (! known) { pendingAdd_ = false; done = true; selectNotch (list[i].id); }
        }
        if (! done && ++pendingAddTicks_ > 12) pendingAdd_ = false;   // no free hard slot
    }

    updateDetailPanel();
    if (listOpen_) listPanel_->refresh();

    repaint (spectrumArea.expanded (4));
    if (bbOpen_) repaint (bbGraphArea.expanded (4));
}