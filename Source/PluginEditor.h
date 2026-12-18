#pragma once
#include "PluginProcessor.h"
#include <array>

class AcidDrumsEditor : public juce::AudioProcessorEditor,
                        public juce::FileDragAndDropTarget,
                        private juce::Timer
{
public:
    explicit AcidDrumsEditor (AcidDrumsProcessor&);
    ~AcidDrumsEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray& files, int x, int y) override;

private:
    using Att = juce::AudioProcessorValueTreeState::SliderAttachment;
    struct Strip
    {
        juce::Label name, smp;
        juce::TextButton hit { "HIT" }, load { "Load" }, reset { "Reset" };
        juce::Slider lv, pt, dc;
        std::unique_ptr<Att> a1, a2, a3;
    };
    void timerCallback() override;
    void refreshNames();
    void chooseFile (int pad);
    void saveKitDialog();
    void loadKitDialog();
    void showStatus (const juce::String& t) { status = t; statusTicks = 10; repaint(); }
    void styleKnob (juce::Slider&, const juce::String& suffix, int decimals);

    AcidDrumsProcessor& proc;
    std::array<Strip, AcidDrumsProcessor::N> strips;
    juce::TextButton kitSave { "Save Kit" }, kitLoad { "Load Kit" };
    juce::String status; int statusTicks = 0;
    juce::Slider master;
    std::unique_ptr<Att> masterAtt;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AcidDrumsEditor)
};
