#include "Kit.h"
using namespace juce;

dls::Channels toChannels (const AudioBuffer<float>& b)
{
    dls::Channels c;
    for (int ch = 0; ch < b.getNumChannels(); ++ch) c.emplace_back (b.getReadPointer (ch), b.getReadPointer (ch) + b.getNumSamples());
    return c;
}

MemoryBlock encodeFlac (const AudioBuffer<float>& audio, double sampleRate)
{
    MemoryBlock block;
    std::unique_ptr<OutputStream> stream = std::make_unique<MemoryOutputStream> (block, false);
    const auto options = AudioFormatWriterOptions{}.withSampleRate (sampleRate).withNumChannels (audio.getNumChannels()).withBitsPerSample (24);
    if (auto writer = FlacAudioFormat().createWriterFor (stream, options))
        writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
    return block;
}

bool decodeAudio (const MemoryBlock& block, AudioBuffer<float>& audio, double& sampleRate)
{
    if (block.isEmpty()) return false;
    std::unique_ptr<AudioFormatReader> reader (FlacAudioFormat().createReaderFor (new MemoryInputStream (block, false), true));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->lengthInSamples > 1 << 28) return false;
    audio.setSize ((int) jlimit (1u, 2u, reader->numChannels), (int) reader->lengthInSamples);
    reader->read (&audio, 0, audio.getNumSamples(), 0, true, true);
    sampleRate = reader->sampleRate;
    return true;
}

LoopPtr makeLoop (String name, AudioBuffer<float> audio, double sampleRate)
{
    auto loop = std::make_shared<Loop>();
    loop->name = std::move (name);
    loop->sampleRate = sampleRate;
    loop->flac = encodeFlac (audio, sampleRate);
    loop->audio = std::make_shared<const AudioBuffer<float>> (std::move (audio));
    return loop;
}

static void fadeEdges (AudioBuffer<float>& b, int in, int out)
{
    const int n = b.getNumSamples();
    b.applyGainRamp (0, jmin (in, n), 0.0f, 1.0f);
    out = jmin (out, n);
    b.applyGainRamp (n - out, out, 1.0f, 0.0f);
}

void butterworth (AudioBuffer<float>& b, double rate, double frequency, int order, bool highPass)
{
    frequency = jlimit (5.0, rate * 0.49, frequency);
    const double w = std::tan (MathConstants<double>::pi * frequency / rate);
    auto run = [&b] (double b0, double b1, double b2, double a1, double a2)
    {
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
        {
            double z1 = 0, z2 = 0; float* x = b.getWritePointer (ch);
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const double in = x[i], y = b0 * in + z1;
                z1 = b1 * in - a1 * y + z2; z2 = b2 * in - a2 * y; x[i] = (float) y;
            }
        }
    };
    if (order % 2 == 1)
    {
        const double n = 1.0 / (1.0 + w);
        run (highPass ? n : w * n, highPass ? -n : w * n, 0.0, (w - 1.0) * n, 0.0);
    }
    for (int k = 0; k < order / 2; ++k)
    {
        const double damping = 2.0 * std::sin (MathConstants<double>::pi * (2.0 * k + 1.0) / (2.0 * order));   // 1/Q of this pole pair
        const double n = 1.0 / (1.0 + damping * w + w * w), g = highPass ? n : w * w * n;
        run (g, highPass ? -2.0 * g : 2.0 * g, g, 2.0 * (w * w - 1.0) * n, (1.0 - damping * w + w * w) * n);
    }
}

void shapeTransient (AudioBuffer<float>& b, double rate, float amount)
{
    const int n = b.getNumSamples();
    if (amount == 0.0f || n < 64) return;
    std::vector<float> level ((size_t) n);
    for (int i = 0; i < n; ++i) for (int ch = 0; ch < b.getNumChannels(); ++ch) level[(size_t) i] = jmax (level[(size_t) i], std::abs (b.getSample (ch, i)));
    const float peak = *std::max_element (level.begin(), level.end());
    if (peak < 1.0e-5f) return;

    // How long this drum's attack lasts: until its envelope has clearly fallen from the first peak.
    const auto coefficient = [rate] (double ms) { return (float) std::exp (-1.0 / (rate * ms * 0.001)); };
    const float hold = coefficient (8.0);
    float env = 0; int peakAt = -1, fallen = n;
    for (int i = 0; i < n; ++i)
    {
        env = jmax (level[(size_t) i], env * hold);
        if (peakAt < 0 && env > peak * 0.7f) peakAt = i;
        if (peakAt >= 0 && env < peak * 0.35f) { fallen = i; break; }
    }
    const double attackMs = jlimit (4.0, 35.0, 0.35 * 1000.0 * (fallen - jmax (0, peakAt)) / rate + 1000.0 * jmax (0, peakAt) / rate);

    // The fast envelope runs ahead of the slow one only during the attack.
    const float fastUp = coefficient (0.15), fastDown = coefficient (attackMs), slowUp = coefficient (attackMs * 2.0), slowDown = coefficient (attackMs * 4.0);
    const float floorLevel = peak * 0.01f;
    std::vector<float> lead ((size_t) n);
    float fast = floorLevel, slow = floorLevel, most = 0;
    for (int i = 0; i < n; ++i)
    {
        const float x = jmax (floorLevel, level[(size_t) i]);
        fast = x + (fast - x) * (x > fast ? fastUp : fastDown);
        slow = x + (slow - x) * (x > slow ? slowUp : slowDown);
        lead[(size_t) i] = jmax (0.0f, std::log (fast / slow));
        most = jmax (most, lead[(size_t) i]);
    }
    if (most < 1.0e-3f) return;
    const int ahead = (int) (rate * 0.0005);               // the gain opens just before the attack
    const float smooth = coefficient (0.4);
    float shape = lead[(size_t) jmin (n - 1, ahead)] / most, highest = 0;
    for (int i = 0; i < n; ++i)
    {
        const float target = lead[(size_t) jmin (n - 1, i + ahead)] / most;
        shape = target + (shape - target) * smooth;
        const float g = Decibels::decibelsToGain (amount * 12.0f * shape);
        for (int ch = 0; ch < b.getNumChannels(); ++ch) { const float v = b.getSample (ch, i) * g; b.setSample (ch, i, v); highest = jmax (highest, std::abs (v)); }
    }
    const float ceiling = jmax (0.98f, peak);              // louder transients must not clip
    if (highest > ceiling) b.applyGain (ceiling / highest);
}

AudioPtr Kit::renderSlice (int index) const
{
    const auto& s = slices[(size_t) index];
    auto out = std::make_shared<AudioBuffer<float>> (loop->audio->getNumChannels(), jmax (1, s.end - s.start));
    for (int ch = 0; ch < out->getNumChannels(); ++ch) out->copyFrom (ch, 0, *loop->audio, ch, s.start, s.end - s.start);
    fadeEdges (*out, 16, (int) (loop->sampleRate * 0.004));
    return out;
}

void Pad::setHits (std::vector<int> newHits, int chosenSlice, int bestSlice)
{
    hits = std::move (newHits);
    std::sort (hits.begin(), hits.end());
    auto find = [this] (int s) { const auto i = std::find (hits.begin(), hits.end(), s); return i != hits.end() ? (int) (i - hits.begin()) : 0; };
    best = find (bestSlice);
    chosen = std::find (hits.begin(), hits.end(), chosenSlice) != hits.end() ? find (chosenSlice) : best;
}

String Kit::hitName (int pad, int hit) const
{
    const auto& p = pads[(size_t) pad];
    return p.isolated != nullptr || p.hits.size() < 2 ? p.name : p.name + " - Hit " + String (hit + 1);
}

String Kit::sliceName (int slice) const
{
    const int pad = slices[(size_t) slice].pad;
    const auto& hits = pads[(size_t) pad].hits;
    return hitName (pad, (int) (std::find (hits.begin(), hits.end(), slice) - hits.begin()));
}

void Kit::renderPad (int index)
{
    auto& pad = pads[(size_t) index];
    if (pad.hits.empty()) { pad.rendered = std::make_shared<AudioBuffer<float>> (1, 1); return; }
    pad.chosen = jlimit (0, (int) pad.hits.size() - 1, pad.chosen);
    AudioPtr source = pad.isolated != nullptr ? pad.isolated : renderSlice (pad.hits[(size_t) pad.chosen]);
    if (pad.gainDb == 0.0f && pad.semitones == 0.0f && pad.length >= 0.999f && ! pad.reverse && pad.punch == 0.0f && pad.lowCut <= Pad::lowCutOff && pad.highCut >= Pad::highCutOff)
    {
        pad.rendered = source;                             // untouched, so identical to the slice itself
        return;
    }
    if (pad.punch != 0.0f)
    {
        auto shaped = std::make_shared<AudioBuffer<float>> (*source);
        shapeTransient (*shaped, loop->sampleRate, pad.punch);
        source = shaped;
    }

    const double ratio = std::pow (2.0, pad.semitones / 12.0);
    const int inLength = source->getNumSamples();
    const int outLength = jmax (32, (int) (inLength / ratio * jlimit (0.02f, 1.0f, pad.length)));
    auto out = std::make_shared<AudioBuffer<float>> (source->getNumChannels(), outLength);
    for (int ch = 0; ch < out->getNumChannels(); ++ch)
    {
        const float* in = source->getReadPointer (ch);
        float* dst = out->getWritePointer (ch);
        auto at = [in, inLength, &pad] (int i) { if (pad.reverse) i = inLength - 1 - i; return i >= 0 && i < inLength ? in[i] : 0.0f; };
        for (int i = 0; i < outLength; ++i)
        {
            const double p = i * ratio; const int k = (int) p; const float t = (float) (p - k);
            if (t == 0.0f) { dst[i] = at (k); continue; }
            const float a = at (k - 1), b = at (k), c = at (k + 1), d = at (k + 2);
            dst[i] = b + 0.5f * t * (c - a + t * (2.0f * a - 5.0f * b + 4.0f * c - d + t * (3.0f * (b - c) + d - a)));
        }
    }
    if (pad.lowCut > Pad::lowCutOff)   butterworth (*out, loop->sampleRate, pad.lowCut, pad.lowOrder, true);
    if (pad.highCut < Pad::highCutOff) butterworth (*out, loop->sampleRate, pad.highCut, pad.highOrder, false);
    out->applyGain (Decibels::decibelsToGain (pad.gainDb));
    fadeEdges (*out, 16, pad.length < 0.999f ? outLength / 3 : (int) (loop->sampleRate * 0.004));
    pad.rendered = out;
}

Kit::Ptr Kit::fromResult (LoopPtr loop, const dls::Result& result, const Kit* previous)
{
    Kit::Ptr kit = new Kit();
    kit->loop = loop;
    kit->bpm = result.bpm;
    for (auto& h : result.hits) kit->slices.push_back ({ h.start, h.end, h.group });
    for (auto& g : result.groups)
    {
        Pad p;
        p.name = g.name; p.classes = g.classes; if (! g.hits.empty()) p.setHits (g.hits, g.hits.front(), g.hits.front()); p.removed = g.removed; p.confidence = g.confidence;
        if (! g.isolated.empty())
        {
            AudioBuffer<float> b ((int) g.isolated.size(), (int) g.isolated[0].size());
            for (int ch = 0; ch < b.getNumChannels(); ++ch) b.copyFrom (ch, 0, g.isolated[(size_t) ch].data(), b.getNumSamples());
            p.isolatedFlac = encodeFlac (b, loop->sampleRate);
            p.isolated = std::make_shared<const AudioBuffer<float>> (std::move (b));
        }
        kit->pads.push_back (std::move (p));
    }

    // Re-slicing the same loop keeps the names and settings the user has already made.
    if (previous != nullptr && previous->loop == loop)
    {
        std::vector<bool> taken (kit->pads.size(), false);
        for (auto& old : previous->pads)
        {
            if (! old.touched()) continue;
            int best = -1, bestShared = 0;
            for (size_t i = 0; i < kit->pads.size(); ++i)
            {
                if (taken[i] || (kit->pads[i].isolated != nullptr) != (old.isolated != nullptr)) continue;
                int shared = 0;
                for (int a : old.hits) for (int b : kit->pads[i].hits)
                    shared += std::abs (previous->slices[(size_t) a].start - kit->slices[(size_t) b].start) < 64;
                if (shared > bestShared) { bestShared = shared; best = (int) i; }
            }
            if (best < 0) continue;
            taken[(size_t) best] = true;
            auto& p = kit->pads[(size_t) best];
            p.gainDb = old.gainDb; p.semitones = old.semitones; p.length = old.length; p.reverse = old.reverse; p.punch = old.punch;
            p.lowCut = old.lowCut; p.highCut = old.highCut; p.lowOrder = old.lowOrder; p.highOrder = old.highOrder;
            if (old.renamed) { p.name = old.name; p.renamed = true; }
            const int start = previous->slices[(size_t) old.hits[(size_t) old.chosen]].start;
            for (size_t h = 0; h < p.hits.size(); ++h) if (std::abs (kit->slices[(size_t) p.hits[h]].start - start) < 64) p.chosen = (int) h;
        }
    }
    for (size_t i = 0; i < kit->pads.size(); ++i) kit->renderPad ((int) i);
    return kit;
}

static String join (const std::vector<int>& v) { StringArray a; for (int i : v) a.add (String (i)); return a.joinIntoString (" "); }
static std::vector<int> split (const String& s, int limit)
{
    std::vector<int> v;
    for (auto& t : StringArray::fromTokens (s, false)) if (t.isNotEmpty() && isPositiveAndBelow (t.getIntValue(), limit)) v.push_back (t.getIntValue());
    return v;
}

ValueTree Kit::toTree() const
{
    ValueTree t ("KIT");
    t.setProperty ("name", loop->name, nullptr);
    t.setProperty ("bpm", bpm, nullptr);
    t.setProperty ("audio", var (loop->flac), nullptr);
    StringArray s; for (auto& x : slices) s.add (String (x.start) + " " + String (x.end) + " " + String (x.pad));
    t.setProperty ("slices", s.joinIntoString (";"), nullptr);
    for (auto& p : pads)
    {
        ValueTree c ("PAD");
        c.setProperty ("name", p.name, nullptr);           c.setProperty ("renamed", p.renamed, nullptr);
        c.setProperty ("classes", join (p.classes), nullptr); c.setProperty ("removed", join (p.removed), nullptr);
        c.setProperty ("hits", join (p.hits), nullptr);    c.setProperty ("chosen", p.chosen, nullptr); c.setProperty ("best", p.best, nullptr);
        c.setProperty ("gain", p.gainDb, nullptr);         c.setProperty ("pitch", p.semitones, nullptr);
        c.setProperty ("length", p.length, nullptr);       c.setProperty ("reverse", p.reverse, nullptr);
        c.setProperty ("punch", p.punch, nullptr);
        c.setProperty ("lowCut", p.lowCut, nullptr);       c.setProperty ("lowOrder", p.lowOrder, nullptr);
        c.setProperty ("highCut", p.highCut, nullptr);     c.setProperty ("highOrder", p.highOrder, nullptr);
        c.setProperty ("confidence", p.confidence, nullptr);
        if (p.isolated != nullptr) c.setProperty ("isolated", var (p.isolatedFlac), nullptr);
        t.appendChild (c, nullptr);
    }
    return t;
}

Kit::Ptr Kit::fromTree (const ValueTree& t)
{
    auto* data = t["audio"].getBinaryData();
    AudioBuffer<float> audio; double rate = 0;
    if (data == nullptr || ! decodeAudio (*data, audio, rate)) return nullptr;
    auto loop = std::make_shared<Loop>();
    loop->name = t["name"].toString(); loop->sampleRate = rate; loop->flac = *data;
    loop->audio = std::make_shared<const AudioBuffer<float>> (std::move (audio));

    Kit::Ptr kit = new Kit();
    kit->loop = loop; kit->bpm = t["bpm"];
    const int length = loop->audio->getNumSamples(), padCount = t.getNumChildren();
    for (auto& s : StringArray::fromTokens (t["slices"].toString(), ";", {}))
    {
        auto v = StringArray::fromTokens (s, false);
        if (v.size() != 3) continue;
        Slice x { v[0].getIntValue(), v[1].getIntValue(), v[2].getIntValue() };
        if (x.start < 0 || x.end <= x.start || x.end > length || ! isPositiveAndBelow (x.pad, padCount)) return nullptr;
        kit->slices.push_back (x);
    }
    for (auto c : t)
    {
        Pad p;
        p.name = c["name"].toString(); p.renamed = c["renamed"];
        p.classes = split (c["classes"].toString(), dls::NumClasses); p.removed = split (c["removed"].toString(), dls::NumClasses);
        p.hits = split (c["hits"].toString(), (int) kit->slices.size()); p.chosen = jmax (0, (int) c["chosen"]);
        p.gainDb = c["gain"]; p.semitones = c["pitch"]; p.length = c.getProperty ("length", 1.0f); p.reverse = c["reverse"]; p.confidence = c["confidence"];
        p.punch = jlimit (-1.0f, 1.0f, (float) c["punch"]);
        p.lowCut = jlimit (Pad::lowCutOff, Pad::highCutOff, (float) c.getProperty ("lowCut", Pad::lowCutOff)); p.lowOrder = jlimit (1, 8, (int) c.getProperty ("lowOrder", 2));
        p.highCut = jlimit (Pad::lowCutOff, Pad::highCutOff, (float) c.getProperty ("highCut", Pad::highCutOff)); p.highOrder = jlimit (1, 8, (int) c.getProperty ("highOrder", 2));
        // The first version stored the hits best first and had no "best".
        const auto at = [&p] (int i) { return isPositiveAndBelow (i, (int) p.hits.size()) ? p.hits[(size_t) i] : -1; };
        p.setHits (p.hits, at (p.chosen), at (c["best"]));
        if (auto* iso = c["isolated"].getBinaryData())
        {
            AudioBuffer<float> b; double r = 0;
            if (decodeAudio (*iso, b, r)) { p.isolatedFlac = *iso; p.isolated = std::make_shared<const AudioBuffer<float>> (std::move (b)); }
        }
        kit->pads.push_back (std::move (p));
    }
    for (size_t i = 0; i < kit->pads.size(); ++i) kit->renderPad ((int) i);
    return kit;
}
