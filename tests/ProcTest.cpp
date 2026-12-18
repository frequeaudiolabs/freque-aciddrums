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


static void makeWav (const juce::File& f, double sr, int ch, double secs, double freq)
{
    f.getParentDirectory().createDirectory(); f.deleteFile();
    juce::WavAudioFormat wav; std::unique_ptr<juce::FileOutputStream> os (f.createOutputStream());
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), sr, (unsigned) ch, 16, {}, 0));
    os.release();
    const int n = (int) (sr * secs); juce::AudioBuffer<float> b (ch, n);
    for (int i = 0; i < n; ++i) for (int c = 0; c < ch; ++c) b.setSample (c, i, 0.5f * std::sin (2 * 3.14159265 * freq * i / sr));
    w->writeFromAudioSampleBuffer (b, 0, n);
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

    if (argc > 2 && juce::String (argv[1]) == "--kitdump")   // プラグインで作ったキットを、ブラウザ版でも読めるか確かめる用
    {
        juce::File dir (argv[2]); dir.deleteRecursively(); dir.createDirectory();
        makeWav (dir.getChildFile ("kick.wav"), 44100, 1, .3, 100); makeWav (dir.getChildFile ("snare.wav"), 22050, 2, .2, 300);
        AcidDrumsProcessor p; p.prepareToPlay (48000, 512);
        p.loadSampleFile (0, dir.getChildFile ("kick.wav")); p.loadSampleFile (1, dir.getChildFile ("snare.wav"));
        std::printf ("%s\n", p.saveKit (dir.getChildFile ("plugin-kit.json")).toRawUTF8());
        return 0;
    }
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


    std::printf ("== kit files (save / load)\n");
    {
        const double sr = 48000;
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("acd_kit_test");
        dir.deleteRecursively(); dir.createDirectory();
        makeWav (dir.getChildFile ("kick.wav"), 44100, 1, .3, 100); makeWav (dir.getChildFile ("snare.wav"), 22050, 2, .2, 300);
        const auto kick = dir.getChildFile ("kick.wav"), snare = dir.getChildFile ("snare.wav");
        AcidDrumsProcessor a; a.setRateAndBufferSizeDetails (sr, 512); a.prepareToPlay (sr, 512);
        CHECK (a.saveKit (dir.getChildFile ("none.json")).startsWith ("No loaded"), "empty kit should not be saved");
        a.loadSampleFile (0, kick); a.loadSampleFile (1, snare);
        const auto kitFile = dir.getChildFile ("my kit.json");
        const auto msg = a.saveKit (kitFile);
        CHECK (msg == "Kit saved: 2 samples", "save message '%s'", msg.toRawUTF8());
        // 中身が、ブラウザ版と同じ形になっている
        const auto j = juce::JSON::parse (kitFile);
        CHECK (j["app"].toString() == "acidmachine-kit" && (int) j["v"] == 1, "kit header");
        CHECK (j["drums"]["bd"]["file"].toString() == "kick.wav" && (juce::int64) j["drums"]["bd"]["size"] == kick.getSize(), "bd entry");
        CHECK (j["drums"]["sd"]["file"].toString() == "snare.wav" && (juce::int64) j["drums"]["sd"]["size"] == snare.getSize(), "sd entry");
        CHECK (! j["drums"].getDynamicObject()->hasProperty ("lt"), "only loaded drums are written");
        auto ref = run (a, 36, 100, .5); auto ref2 = run (a, 38, 100, .4);

        // 別のプラグインで読む（保存した場所そのまま）
        AcidDrumsProcessor b; b.setRateAndBufferSizeDetails (sr, 512); b.prepareToPlay (sr, 512);
        b.loadSampleFile (2, kick);   // キットにないドラムは、元に戻るはず
        const auto m2 = b.loadKit (kitFile);
        CHECK (m2 == "Kit loaded: 2 samples", "load message '%s'", m2.toRawUTF8());
        CHECK (b.padLabel (0) == "kick" && b.padLabel (1) == "snare" && ! b.isCustom (2), "labels after load");
        auto r1 = run (b, 36, 100, .5), r2 = run (b, 38, 100, .4);
        float md = 0; for (size_t i = 0; i < ref.l.size(); ++i) md = std::max (md, std::abs (ref.l[i] - r1.l[i]));
        for (size_t i = 0; i < ref2.l.size(); ++i) md = std::max (md, std::abs (ref2.l[i] - r2.l[i]));
        CHECK (md < 1e-6f, "kit sounds differ after load (%g)", md);

        // ブラウザ版が作った形(path なし)も、同じフォルダの中から見つけて読める
        const auto browserKit = dir.getChildFile ("browser-kit.json");
        browserKit.replaceWithText ("{ \"app\": \"acidmachine-kit\", \"v\": 1, \"drums\": { \"bd\": { \"file\": \"kick.wav\", \"size\": " + juce::String (kick.getSize()) + " } } }");
        AcidDrumsProcessor c; c.setRateAndBufferSizeDetails (sr, 512); c.prepareToPlay (sr, 512);
        c.loadSampleFile (1, snare);   // キットにないので、元に戻る
        CHECK (c.loadKit (browserKit) == "Kit loaded: 1 sample" && c.padLabel (0) == "kick" && ! c.isCustom (1), "browser-style kit");

        // wavを、キットのフォルダの中のサブフォルダに動かしても見つかる
        auto sub = dir.getChildFile ("sub/deeper"); sub.createDirectory();
        kick.copyFileTo (sub.getChildFile ("kick.wav")); kick.deleteFile();
        AcidDrumsProcessor d; d.setRateAndBufferSizeDetails (sr, 512); d.prepareToPlay (sr, 512);
        CHECK (d.loadKit (kitFile).startsWith ("Kit loaded: 2") && d.isCustom (0), "found in subfolder: %s", d.padLabel (0).toRawUTF8());

        // 見つからない（消えた）・大きさが違う（中身が変わった）ときは、元の音のまま
        sub.getChildFile ("kick.wav").deleteFile();
        AcidDrumsProcessor e; e.setRateAndBufferSizeDetails (sr, 512); e.prepareToPlay (sr, 512);
        const auto m3 = e.loadKit (kitFile);
        CHECK (m3.contains ("not found") && m3.contains ("BD") && ! e.isCustom (0) && e.isCustom (1), "missing file: %s", m3.toRawUTF8());
        makeWav (dir.getChildFile ("kick.wav"), 44100, 1, .5, 100);   // 同じ名前だけど、別のもの
        AcidDrumsProcessor f2; f2.setRateAndBufferSizeDetails (sr, 512); f2.prepareToPlay (sr, 512);
        CHECK (! f2.loadKit (kitFile).startsWith ("Kit loaded: 2") && ! f2.isCustom (0), "changed file must be ignored");

        // キットではないファイル・壊れたファイルは、何も変えない
        dir.getChildFile ("junk.json").replaceWithText ("{ \"hello\": 1 }");
        dir.getChildFile ("broken.json").replaceWithText ("{ not json");
        CHECK (f2.loadKit (dir.getChildFile ("junk.json")) == "Not a kit file" && f2.isCustom (1), "junk kit");
        CHECK (f2.loadKit (dir.getChildFile ("broken.json")) == "Not a kit file" && f2.isCustom (1), "broken kit");
        CHECK (f2.loadKit (dir.getChildFile ("nonexistent.json")) == "Not a kit file", "nonexistent kit");
        // 日本語の名前
        const auto jp = dir.getChildFile (juce::String::fromUTF8 ("バスドラ.wav")); makeWav (jp, 48000, 1, .1, 80);
        AcidDrumsProcessor g; g.setRateAndBufferSizeDetails (sr, 512); g.prepareToPlay (sr, 512);
        g.loadSampleFile (0, jp); const auto jk = dir.getChildFile (juce::String::fromUTF8 ("キット.json")); g.saveKit (jk);
        AcidDrumsProcessor h; h.setRateAndBufferSizeDetails (sr, 512); h.prepareToPlay (sr, 512);
        CHECK (h.loadKit (jk) == "Kit loaded: 1 sample" && h.padLabel (0) == juce::String::fromUTF8 ("バスドラ"), "japanese names");
        dir.deleteRecursively();
    }

    std::printf ("\n%d checks, %d failed\n", total, fails);
    return fails ? 1 : 0;
}
