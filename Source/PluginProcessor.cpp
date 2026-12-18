#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
const int kPrimaryNote[AcidDrumsProcessor::N] = { 36, 38, 45, 47, 50, 37, 39, 42, 46, 49, 51 };
}

int AcidDrumsProcessor::noteForPad (int pad) { return kPrimaryNote[pad]; }

juce::AudioProcessorValueTreeState::ParameterLayout AcidDrumsProcessor::createLayout()
{
    using P = juce::AudioParameterFloat;
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    for (int i = 0; i < N; ++i)
    {
        const juce::String n = drumsynth::kNames[i], id = juce::String (i);
        const float defLevel = (i == 7 || i == 8) ? 40.f : 100.f;   // CH と OH は、HTML版と同じく小さめ
        l.add (std::make_unique<P> (juce::ParameterID { "lv" + id, 1 }, n + " Level", juce::NormalisableRange<float> (0.f, 200.f, .1f), defLevel));
        l.add (std::make_unique<P> (juce::ParameterID { "pt" + id, 1 }, n + " Pitch", juce::NormalisableRange<float> (-12.f, 12.f, .01f), 0.f));
        l.add (std::make_unique<P> (juce::ParameterID { "dc" + id, 1 }, n + " Decay", juce::NormalisableRange<float> (5.f, 100.f, .1f), 100.f));
    }
    l.add (std::make_unique<P> (juce::ParameterID { "master", 1 }, "Master", juce::NormalisableRange<float> (0.f, 200.f, .1f), 100.f));
    return l;
}

AcidDrumsProcessor::AcidDrumsProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    for (int i = 0; i < N; ++i)
    {
        const juce::String id (i);
        pLvl[i] = apvts.getRawParameterValue ("lv" + id);
        pPit[i] = apvts.getRawParameterValue ("pt" + id);
        pDec[i] = apvts.getRawParameterValue ("dc" + id);
        cur[i].store (nullptr);
        aud[i].store (false);
    }
    pMaster = apvts.getRawParameterValue ("master");

    // MIDIのノート番号 → どのドラムか（GM標準。よく使う別の番号も受ける）
    for (int& n : noteMap) n = -1;
    for (int i = 0; i < N; ++i) noteMap[kPrimaryNote[i]] = i;
    const int alias[][2] = { {35,0},{40,1},{41,2},{43,2},{48,3},{44,7},{52,9},{55,9},{57,9},{53,10},{59,10} };
    for (auto& a : alias) noteMap[a[0]] = a[1];

    ensureBuiltins (44100);
}

void AcidDrumsProcessor::ensureBuiltins (double sr)
{
    if (std::abs (sr - builtinSR) < 1.0) return;
    const juce::ScopedLock sl (ownedLock);
    for (int j = 0; j < N; ++j)
    {
        auto s = std::make_unique<Sample>();
        s->L = drumsynth::render (j, sr);
        s->R = s->L;
        s->sr = sr;
        s->name = "built-in";
        builtin[j] = s.get();
        owned.push_back (std::move (s));
        if (! isCustom (j)) cur[j].store (builtin[j]);
    }
    builtinSR = sr;
}

void AcidDrumsProcessor::prepareToPlay (double sampleRate, int)
{
    hostSR = sampleRate;
    ensureBuiltins (sampleRate);
    for (auto& v : voices) v.active = false;
}

bool AcidDrumsProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto o = l.getMainOutputChannelSet();
    return o == juce::AudioChannelSet::stereo() || o == juce::AudioChannelSet::mono();
}

bool AcidDrumsProcessor::loadSampleFile (int pad, const juce::File& f)
{
    if (pad < 0 || pad >= N) return false;
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
    if (r == nullptr || r->lengthInSamples < 2 || r->sampleRate <= 0) return false;

    const int len = (int) std::min<juce::int64> (r->lengthInSamples, (juce::int64) (r->sampleRate * 20.0));   // 長さは20秒まで
    const int ch = (int) std::min<unsigned int> (2u, r->numChannels);
    juce::AudioBuffer<float> b (ch, len);
    if (! r->read (&b, 0, len, 0, true, ch > 1)) return false;

    auto s = std::make_unique<Sample>();
    s->sr = r->sampleRate;
    s->L.assign (b.getReadPointer (0), b.getReadPointer (0) + len);
    s->R = ch > 1 ? std::vector<float> (b.getReadPointer (1), b.getReadPointer (1) + len) : s->L;
    s->name = f.getFileNameWithoutExtension();
    const Sample* p = s.get();
    {
        const juce::ScopedLock sl (ownedLock);
        owned.push_back (std::move (s));
    }
    customPath[pad] = f.getFullPathName();
    customName[pad] = f.getFileNameWithoutExtension();
    cur[pad].store (p);
    return true;
}

void AcidDrumsProcessor::resetPad (int pad)
{
    if (pad < 0 || pad >= N) return;
    customPath[pad] = {};
    customName[pad] = {};
    cur[pad].store (builtin[pad]);
}

// ---- キットのファイル ----
// { "app":"acidmachine-kit", "v":1, "drums": { "bd": { "file":"kick.wav", "size":26504, "path":"/..../kick.wav" }, ... } }
// ブラウザ版は file と size だけを使う。プラグインは path も書き足す（読むときは、まず path、なければキットのフォルダの中を探す）。
juce::File AcidDrumsProcessor::kitStartFolder() const
{
    for (int i = 0; i < N; ++i)
        if (customPath[i].isNotEmpty() && juce::File (customPath[i]).existsAsFile()) return juce::File (customPath[i]).getParentDirectory();
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
}

juce::String AcidDrumsProcessor::saveKit (const juce::File& f)
{
    auto* drums = new juce::DynamicObject();
    int n = 0;
    for (int i = 0; i < N; ++i)
    {
        const juce::File wf (customPath[i]);
        if (customPath[i].isEmpty() || ! wf.existsAsFile()) continue;
        auto* o = new juce::DynamicObject();
        o->setProperty ("file", wf.getFileName());
        o->setProperty ("size", (juce::int64) wf.getSize());
        o->setProperty ("path", wf.getFullPathName());
        drums->setProperty (juce::String (drumsynth::kNames[i]).toLowerCase(), juce::var (o));
        ++n;
    }
    if (n == 0) { delete drums; return "No loaded samples to save"; }
    auto* root = new juce::DynamicObject();
    root->setProperty ("app", "acidmachine-kit");
    root->setProperty ("v", 1);
    root->setProperty ("drums", juce::var (drums));
    if (! f.replaceWithText (juce::JSON::toString (juce::var (root), false), false, false, "\n")) return "Could not write " + f.getFileName();
    return "Kit saved: " + juce::String (n) + " sample" + (n == 1 ? "" : "s");
}

juce::String AcidDrumsProcessor::loadKit (const juce::File& f)
{
    const auto v = juce::JSON::parse (f);
    auto* drums = v["drums"].getDynamicObject();
    if (! v.isObject() || v["app"].toString() != "acidmachine-kit" || drums == nullptr) return "Not a kit file";

    struct Found { int pad; juce::File file; };
    std::vector<Found> found;
    juce::StringArray missing;
    const auto folder = f.getParentDirectory();
    for (int i = 0; i < N; ++i)
    {
        const juce::String key = juce::String (drumsynth::kNames[i]).toLowerCase();
        if (! drums->hasProperty (key)) continue;
        const auto info = drums->getProperty (key);
        const juce::String name = info["file"].toString();
        const juce::int64 size = (juce::int64) info["size"];
        juce::File hit;
        const juce::String path = info["path"].toString();
        if (path.isNotEmpty())   // 1. 保存したときの場所に、同じ名前・同じ大きさのファイルがあればそれ
        {
            const juce::File pf (path);
            if (pf.existsAsFile() && pf.getFileName() == name && pf.getSize() == size) hit = pf;
        }
        if (hit == juce::File() && name.isNotEmpty())   // 2. キットのファイルがあるフォルダ（と、その中のフォルダ）から探す
        {
            int visited = 0;
            for (const auto& e : juce::RangedDirectoryIterator (folder, true, "*", juce::File::findFiles))
            {
                if (++visited > 20000) break;
                if (e.getFileSize() == size && e.getFile().getFileName() == name) { hit = e.getFile(); break; }
            }
        }
        if (hit != juce::File()) found.push_back ({ i, hit }); else missing.add (drumsynth::kNames[i]);
    }
    for (int i = 0; i < N; ++i) resetPad (i);   // キットにないドラムは、元の音に戻す
    int ok = 0;
    for (auto& fd : found)
        if (loadSampleFile (fd.pad, fd.file)) ++ok; else missing.add (drumsynth::kNames[fd.pad]);
    auto msg = "Kit loaded: " + juce::String (ok) + " sample" + (ok == 1 ? "" : "s");
    if (missing.size() > 0) msg += " (not found, using built-in: " + missing.joinIntoString (", ") + ")";
    return msg;
}

void AcidDrumsProcessor::trigger (int pad, int vel)
{
    const Sample* s = cur[pad].load();
    if (s == nullptr || s->size() < 2) return;

    const double pitch = *pPit[pad], dec = *pDec[pad] / 100.0;
    const double rate = std::pow (2.0, pitch/12.0) * s->sr / hostSR;
    const double outLen = s->size() / rate;

    if (pad == 7)   // CH(閉じたハイハット)は、OH(開いたハイハット)を止める
        for (auto& v : voices) if (v.active && v.pad == 8) v.killing = true;

    Voice* t = nullptr;
    for (auto& v : voices) if (! v.active) { t = &v; break; }
    if (t == nullptr)   // 空きがなければ、いちばん古い音を使う
    {
        t = &voices[0];
        for (auto& v : voices) if (v.stamp < t->stamp) t = &v;
    }
    *t = Voice();
    t->active = true; t->pad = pad; t->s = s; t->rate = rate;
    t->gain = (float) (*pLvl[pad] / 100.0 * (double) vel / 100.0);   // ベロシティ100で、画面の音量どおり
    t->fadeLen = dec >= 0.999 ? 0.0 : dec * outLen;
    t->stamp = ++stampCounter;
}

void AcidDrumsProcessor::renderRange (juce::AudioBuffer<float>& buf, int a, int b)
{
    float* L = buf.getWritePointer (0);
    float* R = buf.getNumChannels() > 1 ? buf.getWritePointer (1) : nullptr;
    const float master = *pMaster / 100.f;
    for (auto& v : voices)
    {
        if (! v.active) continue;
        const int sz = v.s->size();
        const float* sl = v.s->L.data();
        const float* sr = v.s->R.data();
        for (int i = a; i < b; ++i)
        {
            const int ip = (int) v.pos;
            if (ip >= sz - 1) { v.active = false; break; }
            float g = v.gain * master;
            if (v.fadeLen > 0)
            {
                const double x = v.age / v.fadeLen;
                if (x >= 1.0) { v.active = false; break; }
                const float e = 1.f - (float) x;
                g *= e * e;
            }
            if (v.killing)
            {
                v.killGain -= 1.f / 256.f;
                if (v.killGain <= 0.f) { v.active = false; break; }
                g *= v.killGain;
            }
            const float fr = (float) (v.pos - ip);
            L[i] += (sl[ip] + (sl[ip+1] - sl[ip]) * fr) * g;
            if (R != nullptr) R[i] += (sr[ip] + (sr[ip+1] - sr[ip]) * fr) * g;
            v.pos += v.rate;
            v.age += 1.0;
        }
    }
}

void AcidDrumsProcessor::processBlock (juce::AudioBuffer<float>& buf, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buf.getNumSamples();
    buf.clear();
    for (int i = 0; i < N; ++i)
        if (aud[i].exchange (false)) trigger (i, 100);

    int pos = 0;
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        const int t = juce::jlimit (0, n, meta.samplePosition);
        if (t > pos) { renderRange (buf, pos, t); pos = t; }
        if (m.isNoteOn())
        {
            const int p = noteMap[m.getNoteNumber() & 127];
            if (p >= 0) trigger (p, m.getVelocity());
        }
        else if (m.isAllNotesOff() || m.isAllSoundOff())
            for (auto& v : voices) v.active = false;
    }
    if (pos < n) renderRange (buf, pos, n);
}

void AcidDrumsProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.removeChild (state.getChildWithName ("Samples"), nullptr);
    juce::ValueTree sm ("Samples");
    for (int i = 0; i < N; ++i)
        if (customPath[i].isNotEmpty()) sm.setProperty ("p" + juce::String (i), customPath[i], nullptr);
    state.appendChild (sm, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, dest);
}

void AcidDrumsProcessor::setStateInformation (const void* data, int size)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, size));
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
    const auto vt = juce::ValueTree::fromXml (*xml);
    apvts.replaceState (vt);
    const auto sm = vt.getChildWithName ("Samples");
    for (int i = 0; i < N; ++i)
    {
        const juce::String path = sm.getProperty ("p" + juce::String (i)).toString();
        if (path.isNotEmpty() && juce::File (path).existsAsFile() && loadSampleFile (i, juce::File (path))) continue;
        resetPad (i);   // 見つからないときは、組み込みの音に戻す
    }
}

juce::AudioProcessorEditor* AcidDrumsProcessor::createEditor() { return new AcidDrumsEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new AcidDrumsProcessor(); }
