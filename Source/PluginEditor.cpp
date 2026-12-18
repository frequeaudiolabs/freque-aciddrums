#include "PluginEditor.h"

namespace
{
constexpr int kStripW = 78, kMargin = 10, kTop = 44, kKnobH = 70, kCapH = 12;
constexpr int kNameY = kTop + 4, kHitY = kNameY + 20, kKnobsY = kHitY + 42;
constexpr int kBlockH = kCapH + kKnobH;
constexpr int kSmpY = kKnobsY + 3 * kBlockH + 2, kBtnY = kSmpY + 19;
constexpr int kW = kMargin * 2 + kStripW * (AcidDrumsProcessor::N + 1), kH = kBtnY + 18 + kMargin + 4;
const juce::Colour kOrange (0xffff5a1f);
}

AcidDrumsEditor::AcidDrumsEditor (AcidDrumsProcessor& p) : juce::AudioProcessorEditor (&p), proc (p)
{
    for (int i = 0; i < AcidDrumsProcessor::N; ++i)
    {
        auto& s = strips[(size_t) i];
        const juce::String id (i);
        s.name.setText (drumsynth::kNames[i], juce::dontSendNotification);
        s.name.setJustificationType (juce::Justification::centred);
        s.name.setFont (juce::FontOptions (15.f, juce::Font::bold));
        s.smp.setJustificationType (juce::Justification::centred);
        s.smp.setFont (juce::FontOptions (11.f));
        s.hit.onClick = [this, i] { proc.audition (i); };
        s.load.onClick = [this, i] { chooseFile (i); };
        s.reset.onClick = [this, i] { proc.resetPad (i); refreshNames(); };
        styleKnob (s.lv, " %", 0); styleKnob (s.pt, " st", 1); styleKnob (s.dc, " %", 0);
        s.a1 = std::make_unique<Att> (proc.apvts, "lv" + id, s.lv);
        s.a2 = std::make_unique<Att> (proc.apvts, "pt" + id, s.pt);
        s.a3 = std::make_unique<Att> (proc.apvts, "dc" + id, s.dc);
        for (juce::Component* c : { (juce::Component*) &s.name, (juce::Component*) &s.smp, (juce::Component*) &s.hit, (juce::Component*) &s.load,
                                    (juce::Component*) &s.reset, (juce::Component*) &s.lv, (juce::Component*) &s.pt, (juce::Component*) &s.dc })
            addAndMakeVisible (*c);
    }
    kitSave.onClick = [this] { saveKitDialog(); };
    kitLoad.onClick = [this] { loadKitDialog(); };
    addAndMakeVisible (kitSave); addAndMakeVisible (kitLoad);
    styleKnob (master, " %", 0);
    masterAtt = std::make_unique<Att> (proc.apvts, "master", master);
    addAndMakeVisible (master);
    refreshNames();
    setSize (kW, kH);
    startTimer (500);
}

AcidDrumsEditor::~AcidDrumsEditor() { stopTimer(); }

void AcidDrumsEditor::styleKnob (juce::Slider& s, const juce::String& suffix, int decimals)
{
    s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 62, 15);
    s.setTextValueSuffix (suffix);
    s.setNumDecimalPlacesToDisplay (decimals);
    s.setColour (juce::Slider::rotarySliderFillColourId, kOrange);
    s.setColour (juce::Slider::thumbColourId, juce::Colours::white);
    s.setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
    s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
}

void AcidDrumsEditor::refreshNames()
{
    for (int i = 0; i < AcidDrumsProcessor::N; ++i)
    {
        auto& s = strips[(size_t) i];
        const auto t = proc.padLabel (i);
        if (s.smp.getText() != t) s.smp.setText (t, juce::dontSendNotification);
        s.smp.setColour (juce::Label::textColourId, proc.isCustom (i) ? kOrange : juce::Colours::grey);
    }
}

void AcidDrumsEditor::timerCallback()
{
    refreshNames();
    if (statusTicks > 0 && --statusTicks == 0) { status = {}; repaint (200, 4, kW - 400, 34); }
}

void AcidDrumsEditor::saveKitDialog()
{
    chooser = std::make_unique<juce::FileChooser> ("Save kit file", proc.kitStartFolder().getChildFile ("acidmachine-kit.json"), "*.json");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (f == juce::File()) return;
                              if (f.getFileExtension().isEmpty()) f = f.withFileExtension ("json");
                              showStatus (proc.saveKit (f));
                          });
}

void AcidDrumsEditor::loadKitDialog()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose a kit file", proc.kitStartFolder(), "*.json");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto f = fc.getResult();
                              if (! f.existsAsFile()) return;
                              showStatus (proc.loadKit (f));
                              refreshNames();
                          });
}

void AcidDrumsEditor::chooseFile (int pad)
{
    chooser = std::make_unique<juce::FileChooser> ("Choose a sample", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.m4a");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, pad] (const juce::FileChooser& fc)
                          {
                              const auto f = fc.getResult();
                              if (f.existsAsFile()) proc.loadSampleFile (pad, f);
                              refreshNames();
                          });
}

void AcidDrumsEditor::filesDropped (const juce::StringArray& files, int x, int)
{
    const int pad = (x - kMargin) / kStripW;
    if (pad < 0 || pad >= AcidDrumsProcessor::N || files.isEmpty()) return;
    proc.loadSampleFile (pad, juce::File (files[0]));
    refreshNames();
}

void AcidDrumsEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff262626));
    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (20.f, juce::Font::bold));
    g.drawText ("ACID DRUMS", kMargin, 8, 200, 28, juce::Justification::centredLeft);
    g.setFont (juce::FontOptions (12.f));
    g.setColour (status.isNotEmpty() ? kOrange : juce::Colours::grey);
    g.drawText (status.isNotEmpty() ? status : juce::String ("Drop a sound file on a drum to replace it"), 200, 8, kW - 200 - 2 * 86 - kMargin - 12, 28, juce::Justification::centredRight);

    for (int i = 0; i <= AcidDrumsProcessor::N; ++i)
    {
        const int x = kMargin + i * kStripW;
        g.setColour (juce::Colour (0xff353535));
        g.fillRoundedRectangle ((float) x + 2, (float) kTop, (float) kStripW - 4, (float) (kH - kTop - kMargin), 6.f);
        g.setColour (juce::Colours::lightgrey);
        g.setFont (juce::FontOptions (11.f));
        if (i == AcidDrumsProcessor::N)
        {
            g.drawText ("MASTER", x, kNameY, kStripW, 18, juce::Justification::centred);
            g.drawText ("LEVEL", x, kKnobsY, kStripW, kCapH, juce::Justification::centred);
            g.setColour (juce::Colours::grey);
            g.drawFittedText ("MIDI notes follow the GM drum map", x + 6, kKnobsY + kBlockH + 10, kStripW - 12, 60, juce::Justification::centredTop, 5);
        }
        else
        {
            const char* caps[3] = { "LEVEL", "PITCH", "DECAY" };
            for (int k = 0; k < 3; ++k)
                g.drawText (caps[k], x, kKnobsY + k * kBlockH, kStripW, kCapH, juce::Justification::centred);
            g.setColour (juce::Colours::grey);
            g.setFont (juce::FontOptions (10.f));
            g.drawText ("note " + juce::String (AcidDrumsProcessor::noteForPad (i)), x, kHitY + 24, kStripW, 12, juce::Justification::centred);
        }
    }
}

void AcidDrumsEditor::resized()
{
    for (int i = 0; i < AcidDrumsProcessor::N; ++i)
    {
        auto& s = strips[(size_t) i];
        const int x = kMargin + i * kStripW;
        s.name.setBounds (x, kNameY, kStripW, 18);
        s.hit.setBounds (x + 12, kHitY, kStripW - 24, 22);
        juce::Slider* ks[3] = { &s.lv, &s.pt, &s.dc };
        for (int k = 0; k < 3; ++k)
            ks[k]->setBounds (x + 4, kKnobsY + k * kBlockH + kCapH, kStripW - 8, kKnobH);
        s.smp.setBounds (x + 2, kSmpY, kStripW - 4, 16);
        s.load.setBounds (x + 4, kBtnY, 34, 18);
        s.reset.setBounds (x + 40, kBtnY, 34, 18);
    }
    kitLoad.setBounds (kW - kMargin - 82, 11, 82, 22);
    kitSave.setBounds (kW - kMargin - 82 * 2 - 4, 11, 82, 22);
    master.setBounds (kMargin + AcidDrumsProcessor::N * kStripW + 4, kKnobsY + kCapH, kStripW - 8, kKnobH);
}
