// 画面なしで動かして、音の出かたを確かめる試験
#include "PluginProcessor.h"
#include <cstdio>
#include <cmath>

static int fails = 0, total = 0;
#define CHECK(cond, ...) do { ++total; if (!(cond)) { ++fails; std::printf ("  NG: "); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)

struct Out { std::vector<float> l, r; };

static void setParam (AcidDrumsProcessor& p, const juce::String& id, float v)
{
    if (auto* prm = p.apvts.getParameter (id)) prm->setValueNotifyingHost (prm->convertTo0to1 (v));
}

// ノートを1回鳴らして、secs 秒ぶんの音を返す（blockごとに処理）
static Out run (AcidDrumsProcessor& p, int note, int vel, double secs, int offset = 0, int block = 512, int noteOff2 = -1, int note2 = -1)
{
    p.prepareToPlay (p.getSampleRate(), block);   // 前の音の残りを消す
    const int total = (int) (secs * p.getSampleRate());
    Out o;
    juce::AudioBuffer<float> b (2, block);
    for (int pos = 0; pos < total; pos += block)
    {
        juce::MidiBuffer m;
        if (offset >= pos && offset < pos + block) m.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) vel), offset - pos);
        if (note2 >= 0 && noteOff2 >= pos && noteOff2 < pos + block) m.addEvent (juce::MidiMessage::noteOn (1, note2, (juce::uint8) 100), noteOff2 - pos);
        p.processBlock (b, m);
        for (int i = 0; i < block; ++i) { o.l.push_back (b.getSample (0, i)); o.r.push_back (b.getSample (1, i)); }
    }
    return o;
}
static float peak (const std::vector<float>& v, size_t a = 0, size_t b = (size_t) -1)
{
    float m = 0; for (size_t i = a; i < std::min (b, v.size()); ++i) m = std::max (m, std::abs (v[i])); return m;
}
static bool finite (const std::vector<float>& v) { for (float x : v) if (! std::isfinite (x)) return false; return true; }
// 音が小さくなった最後の位置（秒）
static double lastLoud (const Out& o, double sr, float thr = 1e-3f)
{
    for (size_t i = o.l.size(); i-- > 0;) if (std::abs (o.l[i]) > thr) return i / sr;
    return 0;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc > 2 && juce::String (argv[1]) == "--shot")   // 画面を画像にして保存する
    {
        AcidDrumsProcessor p;
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        auto img = ed->createComponentSnapshot (ed->getLocalBounds());
        juce::File out (argv[2]); out.deleteFile();
        juce::FileOutputStream os (out); juce::PNGImageFormat().writeImageToStream (img, os);
        std::printf ("editor %d x %d\n", ed->getWidth(), ed->getHeight());
        return 0;
    }
    const int notes[11] = { 36,38,45,47,50,37,39,42,46,49,51 };
    const char* nm[11] = { "BD","SD","LT","MT","HT","RS","CP","CH","OH","CC","RC" };

    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        std::printf ("== sample rate %.0f\n", sr);
        AcidDrumsProcessor p; p.setRateAndBufferSizeDetails (sr, 512); p.prepareToPlay (sr, 512);
        for (int i = 0; i < 11; ++i)
        {
            auto o = run (p, notes[i], 100, 1.6);
            CHECK (finite (o.l) && finite (o.r), "%s: not finite", nm[i]);
            const float pk = peak (o.l);
            CHECK (pk > 0.03f && pk < 1.2f, "%s: peak %.3f out of range", nm[i], pk);
            CHECK (peak (o.l, (size_t) (1.45 * sr)) < 1e-4f, "%s: tail not silent", nm[i]);
            CHECK (std::abs (peak (o.l) - peak (o.r)) < 1e-6f, "%s: L/R differ", nm[i]);
            std::printf ("  %s peak=%.3f end=%.3fs\n", nm[i], pk, lastLoud (o, sr));
        }
    }

    std::printf ("== parameters and MIDI\n");
    {
        const double sr = 48000; AcidDrumsProcessor p; p.setRateAndBufferSizeDetails (sr, 512); p.prepareToPlay (sr, 512);
        // 場所（サンプル単位の正確さ）
        auto o = run (p, 36, 100, 0.5, 777);
        size_t first = 0; while (first < o.l.size() && std::abs (o.l[first]) < 1e-9f) ++first;
        CHECK (first >= 777 && first <= 780, "note offset: first nonzero at %zu (want 777)", first);
        // ベロシティ
        auto a = run (p, 38, 127, .3), b = run (p, 38, 64, .3);
        const float ratio = peak (a.l) / peak (b.l);
        CHECK (std::abs (ratio - 127.f/64.f) < 0.02f, "velocity ratio %.3f", ratio);
        // 別名のノート
        auto c = run (p, 35, 100, .3), d = run (p, 36, 100, .3);
        CHECK (peak (c.l) > 0.05f && std::abs (peak (c.l) - peak (d.l)) < 1e-6f, "alias note 35");
        auto e = run (p, 60, 100, .3);
        CHECK (peak (e.l) == 0.f, "unmapped note should be silent");
        // ピッチ +12 で、長さが半分
        auto base = run (p, 45, 100, 1.0);
        setParam (p, "pt2", 12.f);
        auto up = run (p, 45, 100, 1.0);
        setParam (p, "pt2", -12.f);
        auto dn = run (p, 45, 100, 1.0);
        setParam (p, "pt2", 0.f);
        const double lb = lastLoud (base, sr, 1e-4f), lu = lastLoud (up, sr, 1e-4f), ld = lastLoud (dn, sr, 1e-4f);
        std::printf ("  LT length base=%.3f +12=%.3f -12=%.3f\n", lb, lu, ld);
        CHECK (std::abs (lu / lb - 0.5) < 0.06, "pitch +12 length ratio %.3f", lu / lb);
        CHECK (std::abs (ld / lb - 2.0) < 0.2, "pitch -12 length ratio %.3f", ld / lb);
        // ディケイ
        setParam (p, "dc9", 20.f);
        auto cc = run (p, 49, 100, 1.5);
        setParam (p, "dc9", 100.f);
        auto cf = run (p, 49, 100, 1.5);
        CHECK (lastLoud (cc, sr) < lastLoud (cf, sr) * 0.35, "decay 20%% not shorter: %.3f vs %.3f", lastLoud (cc, sr), lastLoud (cf, sr));
        // レベルとマスター
        setParam (p, "lv1", 50.f); setParam (p, "master", 50.f);
        auto q = run (p, 38, 100, .3);
        setParam (p, "lv1", 100.f); setParam (p, "master", 100.f);
        auto full = run (p, 38, 100, .3);
        CHECK (std::abs (peak (q.l) / peak (full.l) - 0.25f) < 0.01f, "level*master 0.5*0.5: %.3f", peak (q.l) / peak (full.l));
        // CH が OH を止める
        auto oh = run (p, 46, 100, 0.6);
        auto ch = run (p, 46, 100, 0.6, 0, 512, 4096, 42);
        const size_t at = 4096 + 3500, end = (size_t) (0.6 * sr);   // CH自身の音(約0.04秒)が終わったあと
        CHECK (peak (oh.l, at, end) > 1e-3f, "OH alone should ring (%.5f)", peak (oh.l, at, end));
        CHECK (peak (ch.l, at, end) < peak (oh.l, at, end) * 0.05f, "CH should choke OH (%.5f vs %.5f)", peak (ch.l, at, end), peak (oh.l, at, end));
        // ブロックの大きさに関係なく同じ音
        AcidDrumsProcessor p2; p2.setRateAndBufferSizeDetails (sr, 64); p2.prepareToPlay (sr, 64);
        auto x = run (p, 38, 100, .4, 100, 512), y = run (p2, 38, 100, .4, 100, 64);
        float md = 0; for (size_t i = 0; i < std::min (x.l.size(), y.l.size()); ++i) md = std::max (md, std::abs (x.l[i] - y.l[i]));
        CHECK (md < 1e-6f, "block size 64 vs 512 differ by %g", md);
        // 同時に鳴らしすぎても大丈夫（48音より多く）
        {
            juce::AudioBuffer<float> bb (2, 512); juce::MidiBuffer m;
            for (int k = 0; k < 200; ++k) m.addEvent (juce::MidiMessage::noteOn (1, notes[k % 11], (juce::uint8) 120), k * 2);
            p.processBlock (bb, m);
            CHECK (finite (std::vector<float> (bb.getReadPointer (0), bb.getReadPointer (0) + 512)), "many notes not finite");
        }
        // All Sound Off
        { juce::AudioBuffer<float> bb (2, 512); juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (1, 49, (juce::uint8) 100), 0); p.processBlock (bb, m);
          juce::MidiBuffer m2; m2.addEvent (juce::MidiMessage::allSoundOff (1), 0); p.processBlock (bb, m2);
          CHECK (peak (std::vector<float> (bb.getReadPointer (0), bb.getReadPointer (0) + 512)) == 0.f, "all sound off"); }
    }

    std::printf ("== custom sample, save and restore\n");
    {
        const double sr = 48000;
        // 試験用のwavを作る（22050Hz・ステレオ・0.5秒・440Hz）
        auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("acd_test.wav");
        f.deleteFile();
        {
            juce::WavAudioFormat wav; std::unique_ptr<juce::FileOutputStream> os (f.createOutputStream());
            std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), 22050.0, 2, 16, {}, 0));
            os.release();
            juce::AudioBuffer<float> b (2, 11025);
            for (int i = 0; i < 11025; ++i) { const float v = 0.5f * std::sin (2 * 3.14159265f * 440.f * i / 22050.f); b.setSample (0, i, v); b.setSample (1, i, -v); }
            w->writeFromAudioSampleBuffer (b, 0, 11025);
        }
        AcidDrumsProcessor p; p.setRateAndBufferSizeDetails (sr, 512); p.prepareToPlay (sr, 512);
        CHECK (p.loadSampleFile (3, f), "load wav");
        CHECK (p.padLabel (3) == "acd_test", "label '%s'", p.padLabel (3).toRawUTF8());
        auto o = run (p, 47, 100, 0.8);
        CHECK (std::abs (peak (o.l) - 0.5f) < 0.02f && std::abs (o.l[2000] + o.r[2000]) < 1e-4f, "stereo sample: peak %.3f", peak (o.l));
        CHECK (std::abs (lastLoud (o, sr, 0.01f) - 0.5) < 0.02, "sample length %.3f", lastLoud (o, sr, 0.01f));
        juce::MemoryBlock mb; p.getStateInformation (mb);
        AcidDrumsProcessor p2; p2.setRateAndBufferSizeDetails (sr, 512); p2.prepareToPlay (sr, 512);
        p2.setStateInformation (mb.getData(), (int) mb.getSize());
        auto o2 = run (p2, 47, 100, 0.8);
        float md = 0; for (size_t i = 0; i < o.l.size(); ++i) md = std::max (md, std::abs (o.l[i] - o2.l[i]));
        CHECK (md < 1e-6f, "restored sample differs %g", md);
        p.resetPad (3);
        auto o3 = run (p, 47, 100, 0.5);
        CHECK (peak (o3.l) > 0.1f && std::abs (peak (o3.l) - 0.5f) > 0.02f, "reset to built-in");
        // ファイルが消えていたら、組み込みに戻る
        f.deleteFile();
        AcidDrumsProcessor p3; p3.setRateAndBufferSizeDetails (sr, 512); p3.prepareToPlay (sr, 512);
        p3.setStateInformation (mb.getData(), (int) mb.getSize());
        CHECK (! p3.isCustom (3), "missing file falls back");
        // 壊れた状態
        const char junk[] = "not a state"; p3.setStateInformation (junk, sizeof junk);
        // 読めないファイル
        CHECK (! p3.loadSampleFile (3, juce::File ("/nonexistent/x.wav")), "bad file rejected");
    }

    std::printf ("\n%d checks, %d failed\n", total, fails);
    return fails ? 1 : 0;
}
