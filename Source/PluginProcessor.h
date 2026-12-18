#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <memory>
#include <vector>
#include "DrumSynth.h"

// 1つの音（組み込みの音も、読み込んだファイルも、これに入れて鳴らす）
struct Sample
{
    std::vector<float> L, R;   // モノラルなら R は L と同じ
    double sr = 48000;
    juce::String name;
    int size() const { return (int) L.size(); }
};

class AcidDrumsProcessor : public juce::AudioProcessor
{
public:
    static constexpr int N = drumsynth::kNumDrums;
    static constexpr int kMaxVoices = 48;

    AcidDrumsProcessor();
    ~AcidDrumsProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Freque-AcidDrums"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // 音の読み込み（画面の操作から呼ぶ）
    bool loadSampleFile (int pad, const juce::File& f);
    void resetPad (int pad);
    bool isCustom (int pad) const { return customPath[pad].isNotEmpty(); }
    juce::String padLabel (int pad) const { return isCustom (pad) ? customName[pad] : juce::String ("built-in"); }
    void audition (int pad) { aud[pad].store (true); }

    // キットのファイル（ACID MACHINE のブラウザ版と同じ形式の .json）
    // 返り値は、画面に出すメッセージ
    juce::String saveKit (const juce::File& jsonFile);
    juce::String loadKit (const juce::File& jsonFile);
    juce::File kitStartFolder() const;

    static int noteForPad (int pad);
    juce::AudioProcessorValueTreeState apvts;

private:
    struct Voice
    {
        bool active = false, killing = false;
        int pad = 0;
        const Sample* s = nullptr;
        double pos = 0, rate = 1, age = 0, fadeLen = 0;
        float gain = 1, killGain = 1;
        uint64_t stamp = 0;
    };

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void ensureBuiltins (double sr);
    void trigger (int pad, int vel);
    void renderRange (juce::AudioBuffer<float>&, int a, int b);

    std::vector<std::unique_ptr<Sample>> owned;   // 作った音は、終わりまで消さない（音の最中に消えないように）
    juce::CriticalSection ownedLock;
    const Sample* builtin[N] {};
    std::atomic<const Sample*> cur[N];
    juce::String customPath[N], customName[N];
    double builtinSR = 0, hostSR = 44100;

    Voice voices[kMaxVoices];
    uint64_t stampCounter = 0;
    std::atomic<bool> aud[N];
    int noteMap[128];
    std::atomic<float>* pLvl[N]; std::atomic<float>* pPit[N]; std::atomic<float>* pDec[N]; std::atomic<float>* pMaster = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AcidDrumsProcessor)
};
