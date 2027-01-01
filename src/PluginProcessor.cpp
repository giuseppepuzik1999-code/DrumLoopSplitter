#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <juce_audio_processors_headless/format_types/VST3_SDK/pluginterfaces/vst/ivstunits.h>
using namespace juce;

static AudioProcessorValueTreeState::ParameterLayout layout()
{
    AudioProcessorValueTreeState::ParameterLayout l;
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "gain", 1 }, "Volume", NormalisableRange<float> (-36.0f, 12.0f, 0.1f, 2.0f), 0.0f, AudioParameterFloatAttributes().withLabel ("dB")));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "pitch", 1 }, "Pitch", NormalisableRange<float> (-24.0f, 24.0f, 0.01f), 0.0f, AudioParameterFloatAttributes().withLabel ("st")));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "gate", 1 }, "Stop on note off", false));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "mode", 1 }, "Keys play", StringArray { "Drums", "Slices" }, 0));
    return l;
}

// Tells the host when the names of the keys have changed, which JUCE has no call for.
struct Processor::NoteNames final : public VST3ClientExtensions
{
    ~NoteNames() override { setIComponentHandler (nullptr); }
    void setIComponentHandler (Steinberg::FUnknown* handler) override
    {
        if (host != nullptr) host->release();
        host = nullptr;
        if (handler != nullptr && handler->queryInterface (Steinberg::Vst::IUnitHandler_iid, (void**) &host) != Steinberg::kResultOk) host = nullptr;
        sent.clear();
    }
    void update (const Processor& p)
    {
        StringArray now;
        for (int n = firstNote; n < 128; ++n) now.add (const_cast<Processor&> (p).getNameForMidiNoteNumber (n, 1).value_or (String()));
        if (host == nullptr || now == sent) return;
        sent = now;
        constexpr int juceProgramList = 0x70727374;   // the list id of the JUCE wrapper, 'prst'
        host->notifyProgramListChange (juceProgramList, Steinberg::Vst::kAllProgramInvalid);
    }
    Steinberg::Vst::IUnitHandler* host = nullptr;
    StringArray sent;
};
VST3ClientExtensions* Processor::getVST3ClientExtensions() { return noteNames.get(); }

std::optional<String> Processor::getNameForMidiNoteNumber (int note, int)
{
    const auto k = getKit();
    const int i = note - firstNote;
    if (k == nullptr || i < 0 || note > 127) return {};
    if (getMode() == Slices) return i < (int) k->slices.size() ? std::optional<String> (k->sliceName (i)) : std::nullopt;
    return i < (int) k->pads.size() ? std::optional<String> (k->pads[(size_t) i].name) : std::nullopt;
}

Processor::Processor()
    : AudioProcessor (BusesProperties().withOutput ("Output", AudioChannelSet::stereo(), true)),
      params (*this, nullptr, "PARAMS", layout()), noteNames (std::make_unique<NoteNames>())
{
    formats.registerBasicFormats();
    gainParam  = dynamic_cast<AudioParameterFloat*> (params.getParameter ("gain"));
    pitchParam = dynamic_cast<AudioParameterFloat*> (params.getParameter ("pitch"));
    gateParam  = dynamic_cast<AudioParameterBool*> (params.getParameter ("gate"));
    modeParam  = dynamic_cast<AudioParameterChoice*> (params.getParameter ("mode"));
    startTimer (250);
}

Processor::~Processor()
{
    stopTimer();
    ++generation;
    pool.removeAllJobs (true, 30000);
    cancelPendingUpdate();
}

//============================================================================== loading and analysis
LoopPtr Processor::readFile (const File& file, String& error) const
{
    std::unique_ptr<AudioFormatReader> reader (const_cast<AudioFormatManager&> (formats).createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples < 64) { error = "Can't read " + file.getFileName(); return nullptr; }
    const auto limit = (int64) (reader->sampleRate * 120.0);
    if (reader->lengthInSamples > limit) error = "Only the first 2 minutes were loaded";
    AudioBuffer<float> audio ((int) jlimit (1u, 2u, reader->numChannels), (int) jmin (limit, reader->lengthInSamples));
    reader->read (&audio, 0, audio.getNumSamples(), 0, true, true);
    return makeLoop (file.getFileNameWithoutExtension(), std::move (audio), reader->sampleRate);
}

Kit::Ptr Processor::analyse (LoopPtr loop, std::vector<int>* positions, const Kit* previous) const
{
    const dls::Settings s { sensitivity.load(), grouping.load() };
    const auto channels = toChannels (*loop->audio);
    return Kit::fromResult (loop, positions != nullptr ? dls::analyseAt (channels, loop->sampleRate, *positions, s)
                                                            : dls::analyse (channels, loop->sampleRate, s), previous);
}

void Processor::startJob (std::function<Kit::Ptr()> work)
{
    busy = true;
    const int mine = ++generation;
    pool.addJob ([this, mine, work = std::move (work)]
    {
        if (mine != generation) return;
        auto result = work();
        const ScopedLock sl (resultLock);
        if (mine != generation) return;
        pending = result; finished = true;
        triggerAsyncUpdate();
    });
    sendChangeMessage();
}

void Processor::load (const File& file)
{
    manual = false; message = {};
    startJob ([this, file]() -> Kit::Ptr
    {
        String error;
        auto loop = readFile (file, error);
        { const ScopedLock sl (resultLock); pendingMessage = error; }
        return loop != nullptr ? analyse (loop, nullptr, nullptr) : nullptr;
    });
}

bool Processor::loadBlocking (const File& file)
{
    String error;
    auto loop = readFile (file, error);
    if (loop == nullptr) return false;
    manual = false;
    publish (analyse (loop, nullptr, nullptr));
    return true;
}

void Processor::reslice (bool keepMarkers)
{
    if (! keepMarkers) manual = false;
    auto current = getKit();
    if (current == nullptr) return;
    if (busy) { resliceQueued = true; return; }   // one run at a time while a slider moves
    startJob ([this, current, positions = manualPositions, useManual = manual]() mutable
              { return analyse (current->loop, useManual ? &positions : nullptr, current.get()); });
}

void Processor::setSlicePositions (std::vector<int> positions)
{
    manual = true; manualPositions = std::move (positions);
    reslice (true);
}

void Processor::handleAsyncUpdate()
{
    Kit::Ptr result;
    {
        const ScopedLock sl (resultLock);
        if (! finished) return;
        finished = false; result = pending; pending = nullptr;
        if (pendingMessage.isNotEmpty()) message = pendingMessage;
        pendingMessage = {};
    }
    busy = false;
    if (result != nullptr) { publish (result); updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true)); }
    else sendChangeMessage();
    if (resliceQueued) { resliceQueued = false; reslice (true); }
}

void Processor::publish (Kit::Ptr next)
{
    { const ScopedLock sl (kitLock); kit = next; if (next != nullptr) alive.add (next); }
    { const SpinLock::ScopedLockType sl (audioLock); std::swap (audioKit, next); }
    if (MessageManager::existsAndIsCurrentThread()) noteNames->update (*this);
    sendChangeMessage();
}

void Processor::timerCallback()
{
    noteNames->update (*this);
    const ScopedLock sl (kitLock);
    for (int i = alive.size(); --i >= 0;) if (alive.getObjectPointerUnchecked (i)->getReferenceCount() == 1) alive.remove (i);
}

Kit::Ptr Processor::getKit() const { const ScopedLock sl (kitLock); return kit; }

void Processor::editPad (int index, const std::function<void (Pad&)>& change)
{
    auto current = getKit();
    if (current == nullptr || ! isPositiveAndBelow (index, (int) current->pads.size())) return;
    Kit::Ptr next = new Kit (*current);
    change (next->pads[(size_t) index]);
    next->renderPad (index);
    publish (next);
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

static void removePad (Kit& k, int index)
{
    k.pads.erase (k.pads.begin() + index);
    for (auto& s : k.slices) if (s.pad > index) --s.pad;
}

void Processor::mergePads (int from, int into)
{
    auto current = getKit();
    if (current == nullptr || from == into || ! isPositiveAndBelow (from, (int) current->pads.size()) || ! isPositiveAndBelow (into, (int) current->pads.size())) return;
    Kit::Ptr next = new Kit (*current);
    for (auto& s : next->slices) if (s.pad == from) s.pad = into;
    auto& a = next->pads[(size_t) from]; auto& b = next->pads[(size_t) into];
    if (a.isolated == nullptr && b.isolated == nullptr) {
        const int chosen = b.hits[(size_t) b.chosen], best = b.hits[(size_t) b.best];
        auto all = b.hits; all.insert (all.end(), a.hits.begin(), a.hits.end());
        b.setHits (std::move (all), chosen, best);
    }
    removePad (*next, from);
    publish (next);
}

void Processor::moveSlice (int slice, int toPad)
{
    auto current = getKit();
    if (current == nullptr || ! isPositiveAndBelow (slice, (int) current->slices.size())) return;
    Kit::Ptr next = new Kit (*current);
    const int from = next->slices[(size_t) slice].pad;
    if (from == toPad || from < 0) return;
    auto& old = next->pads[(size_t) from];
    if (toPad < 0)
    {
        if (old.hits.size() < 2) return;
        Pad p; p.name = String (dls::className (old.mainClass())) + " (new)"; p.classes = old.classes; p.confidence = old.confidence;
        next->pads.push_back (p); toPad = (int) next->pads.size() - 1;
    }
    auto& source = next->pads[(size_t) from]; auto& target = next->pads[(size_t) toPad];
    if (target.isolated != nullptr) return;
    const auto at = [] (const Pad& p, int i) { return isPositiveAndBelow (i, (int) p.hits.size()) ? p.hits[(size_t) i] : -1; };
    auto rest = source.hits; rest.erase (std::remove (rest.begin(), rest.end(), slice), rest.end());
    source.setHits (std::move (rest), at (source, source.chosen), at (source, source.best));
    auto more = target.hits; more.push_back (slice);
    target.setHits (std::move (more), at (target, target.chosen), at (target, target.best));
    next->slices[(size_t) slice].pad = toPad;
    next->renderPad (toPad);
    if (source.hits.empty()) removePad (*next, from); else next->renderPad (from);
    publish (next);
}

void Processor::setMode (Mode m) { modeParam->beginChangeGesture(); *modeParam = (int) m; modeParam->endChangeGesture(); }

//============================================================================== export
File Processor::exportRoot() { return File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Drum Loop Splitter"); }

File Processor::exportFolder() const
{
    auto k = getKit();
    const auto name = k != nullptr ? File::createLegalFileName (k->loop->name).trim() : String();
    return name.isEmpty() ? exportRoot() : exportRoot().getChildFile (name);
}

// A file that a project may already use is never overwritten with different audio.
static File writeUnique (const File& folder, const String& name, const String& extension, const MemoryBlock& data)
{
    if (! folder.createDirectory()) return {};
    for (int i = 1; i < 1000; ++i)
    {
        const auto f = folder.getChildFile (name + (i > 1 ? " (" + String (i) + ")" : String()) + extension);
        if (f.existsAsFile())
        {
            MemoryBlock old;
            if (f.getSize() == (int64) data.getSize() && f.loadFileAsData (old) && old == data) return f;
            continue;
        }
        return f.replaceWithData (data.getData(), data.getSize()) ? f : File();
    }
    return {};
}

File Processor::writeWav (const String& name, const AudioBuffer<float>& audio, double rate) const
{
    MemoryBlock block;
    {
        std::unique_ptr<OutputStream> stream = std::make_unique<MemoryOutputStream> (block, false);
        // 24 bit, or float when a boosted drum goes over full scale and would clip.
        const bool hot = audio.getMagnitude (0, audio.getNumSamples()) >= 1.0f;
        auto writer = WavAudioFormat().createWriterFor (stream, AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (audio.getNumChannels()).withBitsPerSample (hot ? 32 : 24)
            .withSampleFormat (hot ? AudioFormatWriterOptions::SampleFormat::floatingPoint : AudioFormatWriterOptions::SampleFormat::integral));
        if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples())) return {};
    }
    auto legal = File::createLegalFileName (name).trim();
    return writeUnique (exportFolder(), legal.isEmpty() ? String ("Drum") : legal, ".wav", block);
}

File Processor::writePad (int i) const
{
    auto k = getKit();
    return k != nullptr && isPositiveAndBelow (i, (int) k->pads.size()) ? writeWav (k->hitName (i, k->pads[(size_t) i].chosen), *k->pads[(size_t) i].rendered, k->loop->sampleRate) : File();
}

File Processor::writeSlice (int i) const
{
    auto k = getKit();
    if (k == nullptr || ! isPositiveAndBelow (i, (int) k->slices.size())) return {};
    return writeWav (k->sliceName (i), *k->renderSlice (i), k->loop->sampleRate);
}

File Processor::writeLoop() const
{
    auto k = getKit();
    return k != nullptr ? writeWav (k->loop->name, *k->loop->audio, k->loop->sampleRate) : File();
}

Array<File> Processor::writeAllPads() const
{
    Array<File> files;
    if (auto k = getKit()) for (int i = 0; i < (int) k->pads.size(); ++i) { auto f = writePad (i); if (f != File()) files.add (f); }
    return files;
}

File Processor::writeMidi() const
{
    auto k = getKit();
    if (k == nullptr || k->slices.empty()) return {};
    const double bpm = k->bpm > 0 ? k->bpm : 120.0, ticks = 960.0 * bpm / 60.0 / k->loop->sampleRate;
    const bool slices = getMode() == Slices;
    float loudest = 1.0e-6f; std::vector<float> peaks;
    for (auto& s : k->slices) { peaks.push_back (k->loop->audio->getMagnitude (s.start, s.end - s.start)); loudest = jmax (loudest, peaks.back()); }
    MidiMessageSequence seq;
    seq.addEvent (MidiMessage::tempoMetaEvent (roundToInt (60000000.0 / bpm)));
    for (size_t i = 0; i < k->slices.size(); ++i)
    {
        const auto& s = k->slices[i];
        const int note = firstNote + (slices ? (int) i : s.pad);
        if (note > 127) continue;
        // Slices already carry their own level; drums play one sample, so the level goes into the velocity.
        float velocity = 1.0f;
        if (! slices)
        {
            const auto& pad = k->pads[(size_t) s.pad];
            const float reference = pad.hits.empty() ? loudest : peaks[(size_t) pad.hits[(size_t) pad.chosen]];
            velocity = jlimit (0.1f, 1.0f, peaks[i] / jmax (reference, 1.0e-6f));
        }
        seq.addEvent (MidiMessage::noteOn (1, note, velocity), s.start * ticks);
        seq.addEvent (MidiMessage::noteOff (1, note), jmax (s.start * ticks + 1, s.end * ticks - 1));
    }
    seq.updateMatchedPairs();
    MidiFile midi; midi.setTicksPerQuarterNote (960); midi.addTrack (seq);
    MemoryOutputStream out; midi.writeTo (out, 0);
    return writeUnique (exportFolder(), File::createLegalFileName (k->loop->name) + (slices ? " slices" : " drums"), ".mid", out.getMemoryBlock());
}

//============================================================================== playing
static void push (AbstractFifo& fifo, std::array<int, 64>& data, int value)
{
    const auto w = fifo.write (1);
    if (w.blockSize1 > 0) data[(size_t) w.startIndex1] = value;
}
void Processor::audition (int index) { push (commandFifo, commands, index); }
void Processor::toggleLoop() { push (commandFifo, commands, -1); }

void Processor::prepareToPlay (double rate, int)
{
    hostRate = rate;
    for (auto& v : voices) v = {};
    loopPosition = -1.0;
    outputGain.reset (rate, 0.02);
    outputGain.setCurrentAndTargetValue (Decibels::decibelsToGain (gainParam->get()));
}

bool Processor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainOutputChannelSet() == AudioChannelSet::stereo() || l.getMainOutputChannelSet() == AudioChannelSet::mono();
}

void Processor::startVoice (const Voice& wanted)
{
    Voice* target = nullptr;
    for (auto& v : voices)
    {
        if (v.source != nullptr && v.note == wanted.note && ! v.loop && v.releaseStep == 0) v.releaseStep = (float) (1.0 / (hostRate * 0.004));
        if (v.source == nullptr && target == nullptr) target = &v;
    }
    if (target == nullptr) { target = &voices[0]; for (auto& v : voices) if (v.age < target->age) target = &v; }
    *target = wanted;
    target->age = ++voiceAge;
}

void Processor::noteOn (int note, float velocity)
{
    if (audioKit == nullptr) return;
    const int index = note - firstNote;
    Voice v; v.kit = audioKit; v.note = note; v.gain = velocity;
    if (getMode() == Drums)
    {
        if (! isPositiveAndBelow (index, (int) audioKit->pads.size())) return;
        v.source = audioKit->pads[(size_t) index].rendered.get(); v.end = v.source->getNumSamples();
    }
    else
    {
        if (! isPositiveAndBelow (index, (int) audioKit->slices.size())) return;
        const auto& s = audioKit->slices[(size_t) index];
        v.source = audioKit->loop->audio.get(); v.position = s.start; v.end = s.end; v.fades = true;
    }
    v.step = audioKit->loop->sampleRate / hostRate;
    startVoice (v);
    if (note < 128) noteCount[(size_t) note].fetch_add (1);
}

void Processor::renderVoices (AudioBuffer<float>& out, int start, int count)
{
    const double bend = std::pow (2.0, pitchParam->get() / 12.0);
    for (auto& v : voices)
    {
        if (v.source == nullptr) continue;
        const auto& src = *v.source;
        const int length = src.getNumSamples(), channels = src.getNumChannels();
        const double step = v.step * bend, fade = v.fades ? v.step * hostRate * 0.004 : 0.0;
        const float* in[2] = { src.getReadPointer (0), src.getReadPointer (channels > 1 ? 1 : 0) };
        const int outChannels = jmin (2, out.getNumChannels());
        bool done = false;
        for (int i = 0; i < count; ++i)
        {
            if (v.position >= v.end) { done = true; break; }
            const int k = (int) v.position; const float t = (float) (v.position - k);
            float g = v.gain * v.release;
            if (fade > 0.0 && v.end - v.position < fade) g *= (float) ((v.end - v.position) / fade);
            for (int ch = 0; ch < outChannels; ++ch)
            {
                auto at = [&] (int p) { return p >= 0 && p < length ? in[ch][p] : 0.0f; };
                const float a = at (k - 1), b = at (k), c = at (k + 1), d = at (k + 2);
                out.addSample (ch, start + i, g * (b + 0.5f * t * (c - a + t * (2.0f * a - 5.0f * b + 4.0f * c - d + t * (3.0f * (b - c) + d - a)))));
            }
            v.position += step;
            if (v.releaseStep > 0.0f && (v.release -= v.releaseStep) <= 0.0f) { done = true; break; }
        }
        if (v.loop && v.releaseStep == 0) loopPosition = done ? -1.0 : v.position;
        if (done) v = {};
    }
}

void Processor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    buffer.clear();
    const SpinLock::ScopedTryLockType lock (audioLock);
    if (lock.isLocked())
    {
        const auto r = commandFifo.read (commandFifo.getNumReady());
        r.forEach ([this] (int i)
        {
            const int command = commands[(size_t) i];
            if (command >= 0) { noteOn (firstNote + command, 1.0f); return; }
            bool stopped = false;
            for (auto& v : voices) if (v.loop && v.source != nullptr && v.releaseStep == 0) { v.releaseStep = (float) (1.0 / (hostRate * 0.01)); stopped = true; }
            loopPosition = -1.0;
            if (stopped || audioKit == nullptr) return;
            Voice v; v.kit = audioKit; v.source = audioKit->loop->audio.get(); v.end = v.source->getNumSamples();
            v.step = audioKit->loop->sampleRate / hostRate; v.gain = 1.0f; v.loop = true; v.note = -2;
            startVoice (v);
        });
    }

    int position = 0;
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        const int at = jlimit (position, buffer.getNumSamples(), meta.samplePosition);
        renderVoices (buffer, position, at - position); position = at;
        if (m.isNoteOn()) { if (lock.isLocked()) noteOn (m.getNoteNumber(), m.getFloatVelocity()); }
        else if (m.isNoteOff() ? gateParam->get() : (m.isAllNotesOff() || m.isAllSoundOff()))
            for (auto& v : voices)
                if (v.source != nullptr && (! m.isNoteOff() || v.note == m.getNoteNumber()) && v.releaseStep == 0) v.releaseStep = (float) (1.0 / (hostRate * 0.008));
    }
    renderVoices (buffer, position, buffer.getNumSamples() - position);
    outputGain.setTargetValue (Decibels::decibelsToGain (gainParam->get()));
    outputGain.applyGain (buffer, buffer.getNumSamples());
}

//============================================================================== state
void Processor::getStateInformation (MemoryBlock& block)
{
    ValueTree state ("DRUMLOOPSPLITTER");
    state.setProperty ("version", 1, nullptr);
    state.setProperty ("sensitivity", sensitivity.load(), nullptr);
    state.setProperty ("grouping", grouping.load(), nullptr);
    state.setProperty ("width", editorSize.x, nullptr);
    state.setProperty ("height", editorSize.y, nullptr);
    state.appendChild (params.copyState(), nullptr);
    if (auto k = getKit()) state.appendChild (k->toTree(), nullptr);
    MemoryOutputStream out (block, false);
    state.writeToStream (out);
}

void Processor::setStateInformation (const void* data, int size)
{
    const auto state = ValueTree::readFromData (data, (size_t) size);
    if (! state.hasType ("DRUMLOOPSPLITTER")) return;
    sensitivity = jlimit (0.0f, 1.0f, (float) state.getProperty ("sensitivity", 0.5f));
    grouping = jlimit (0.0f, 1.0f, (float) state.getProperty ("grouping", 0.5f));
    editorSize = { jlimit (640, 4000, (int) state.getProperty ("width", 1000)), jlimit (440, 3000, (int) state.getProperty ("height", 680)) };
    if (auto p = state.getChildWithName ("PARAMS"); p.isValid()) params.replaceState (p);
    ++generation;                                           // drops an analysis that is still running
    { const ScopedLock sl (resultLock); pending = nullptr; finished = false; }
    busy = false; manual = false;
    auto restored = Kit::fromTree (state.getChildWithName ("KIT"));
    if (restored != nullptr)                                 // markers as saved, also when regrouping later
    {
        manual = true; manualPositions.clear();
        for (auto& s : restored->slices) manualPositions.push_back (s.start);
    }
    publish (restored);
}

AudioProcessorEditor* Processor::createEditor() { return new Editor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Processor(); }
