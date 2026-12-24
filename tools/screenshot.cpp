/*
 * Dev tool: builds the plugin editor off-screen and writes a PNG.
 * Used to verify the UI compiles, lays out and paints without a host.
 */
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <juce_gui_basics/juce_gui_basics.h>

class ShotApp : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return "CleanFeedShot"; }
    const juce::String getApplicationVersion() override { return "1.0"; }

    void initialise (const juce::String&) override
    {
        proc = std::make_unique<CleanFeedProcessor>();
        proc->prepareToPlay (48000.0, 512);

        juce::AudioBuffer<float> buf (1, 512);
        juce::MidiBuffer midi;
        for (int blk = 0; blk < 300; ++blk)
        {
            for (int i = 0; i < 512; ++i)
            {
                const double t = (blk * 512 + i) / 48000.0;
                float v = (float) (0.05 * std::sin (2.0 * M_PI * 700.0 * t)
                                 + 0.02 * std::sin (2.0 * M_PI * 2500.0 * t));
                if (t >= 3.02 && t < 3.04)           // short burst: Soft-tier only
                    v += 0.16f * (float) std::sin (2.0 * M_PI * 6000.0 * t);
                buf.setSample (0, i, v);
            }
            proc->processBlock (buf, midi);
        }

        auto* ed = proc->createEditorIfNeeded();
        auto* cf = dynamic_cast<CleanFeedEditor*> (ed);
        const bool openPanels = juce::JUCEApplication::getCommandLineParameters().contains ("--open");
        if (cf != nullptr && openPanels) cf->debugOpenPanels (true, true, true);
        ed->setSize (openPanels ? 1000 : 700, openPanels ? 670 : 520);
        ed->resized();
        if (cf != nullptr && openPanels)
        {
            cf->debugOpenPanels (true, true, true);
            cf->debugSelectFirstNotch();
        }

        const int imgW = ed->getWidth() + 20;
        const int imgH = ed->getHeight() + 20;
        juce::Image img (juce::Image::ARGB, imgW, imgH, true);
        juce::Graphics g (img);
        g.fillAll (juce::Colours::black);
        ed->paintEntireComponent (g, true);

        const auto out = juce::File::getCurrentWorkingDirectory().getChildFile ("ui.png");
        out.deleteFile();
        juce::FileOutputStream fos (out);
        juce::PNGImageFormat().writeImageToStream (img, fos);
        std::printf ("wrote %s\n", out.getFullPathName().toRawUTF8());
        quit();
    }

    void shutdown() override { proc.reset(); }

private:
    std::unique_ptr<CleanFeedProcessor> proc;
};

START_JUCE_APPLICATION (ShotApp)
