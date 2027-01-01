// Self test for the plugin as built: analysis, playing, outputs, export, state, and a screenshot of the real editor.
#include "PluginEditor.h"
#include <iostream>
using namespace juce;

static int failures = 0;
static void check (bool ok, const String& what) { std::cout << (ok ? "ok    " : "FAIL  ") << what << std::endl; failures += ! ok; }

static AudioBuffer<float> play (Processor& p, std::initializer_list<int> notes, int blocks = 40)
{
    AudioBuffer<float> all (p.getTotalNumOutputChannels(), blocks * 512), block (p.getTotalNumOutputChannels(), 512);
    for (int b = 0; b < blocks; ++b)
    {
        MidiBuffer midi; if (b == 0) for (int n : notes) midi.addEvent (MidiMessage::noteOn (1, n, 1.0f), 0);
        block.clear(); p.processBlock (block, midi);
        for (int ch = 0; ch < all.getNumChannels(); ++ch) all.copyFrom (ch, b * 512, block, ch, 0, 512);
    }
    return all;
}
static float level (const AudioBuffer<float>& b, int bus) { return jmax (b.getMagnitude (bus * 2, 0, b.getNumSamples()), b.getMagnitude (bus * 2 + 1, 0, b.getNumSamples())); }

static void screenshot (Processor& p, const File& file, int w, int h, std::function<void (Editor&)> setup = {})
{
    std::unique_ptr<AudioProcessorEditor> e (p.createEditor());
    e->setSize (w, h);
    if (setup) setup (*dynamic_cast<Editor*> (e.get()));
    const auto image = e->createComponentSnapshot (e->getLocalBounds(), true, 2.0f);
    file.deleteFile(); FileOutputStream out (file); PNGImageFormat().writeImageToStream (image, out);
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    if (argc < 3) { std::cout << "DlsCheck <loop> <output folder>\n"; return 2; }
    const File loop = File::getCurrentWorkingDirectory().getChildFile (String::fromUTF8 (argv[1])), out = File::getCurrentWorkingDirectory().getChildFile (String::fromUTF8 (argv[2]));
    out.createDirectory();
    Processor p; p.setRateAndBufferSizeDetails (48000, 512); p.prepareToPlay (48000, 512);
    screenshot (p, out.getChildFile ("empty.png"), 1000, 680);
    const auto t = Time::getMillisecondCounterHiRes();
    check (p.loadBlocking (loop), "loop loads");
    std::cout << "analysis took " << (int) (Time::getMillisecondCounterHiRes() - t) << " ms\n";
    auto kit = p.getKit(); if (kit == nullptr) return 1;
    for (auto& pad : kit->pads) std::cout << "  " << pad.name << "  hits " << pad.hits.size() << "  confidence " << pad.confidence << (pad.isolated ? "  (separated)" : "") << "\n";
    std::cout << "  " << kit->bpm << " BPM, " << kit->slices.size() << " hits\n";
    check (kit->pads.size() >= 2 && kit->slices.size() >= 4, "finds several drums");

    check (p.getTotalNumOutputChannels() == 32, "16 stereo outputs");
    auto a = play (p, { 60 });
    check (level (a, 0) > 0.01f && level (a, 1) == 0.0f, "a drum plays on the main output");
    p.setSeparateOutputs (true);
    a = play (p, { 60 }); auto b = play (p, { 61 });
    check (level (a, 0) == 0.0f && level (a, 1) > 0.01f && level (a, 2) == 0.0f, "separate outputs: drum 1 only on output 2");
    check (level (b, 1) == 0.0f && level (b, 2) > 0.01f, "separate outputs: drum 2 only on output 3");

    auto crest = [&] { auto& r = *p.getKit()->pads[0].rendered; return r.getMagnitude (0, r.getNumSamples()) / jmax (1.0e-6f, r.getRMSLevel (0, 0, r.getNumSamples())); };
    const float normal = crest(); p.editPad (0, [] (Pad& x) { x.punch = 1; }); const float louder = crest(); p.editPad (0, [] (Pad& x) { x.punch = -1; }); const float softer = crest();
    std::cout << "  peak/RMS: soft " << softer << ", normal " << normal << ", punchy " << louder << "\n";
    check (louder > normal * 1.1f && softer < normal * 0.95f, "punch changes the transient both ways");

    // Filters: -3 dB at the cutoff, then 6 dB per octave and order.
    for (int order : { 1, 2, 3, 4, 8 }) for (bool high : { false, true })
    {
        auto gainAt = [&] (double hz)
        {
            AudioBuffer<float> s (1, 48000); for (int i = 0; i < 48000; ++i) s.setSample (0, i, (float) std::sin (MathConstants<double>::twoPi * hz * i / 48000.0));
            butterworth (s, 48000, 1000, order, high); return Decibels::gainToDecibels (s.getRMSLevel (0, 24000, 24000) * std::sqrt (2.0f), -200.0f);
        };
        const double at = gainAt (1000), pass = gainAt (high ? 8000 : 125), octave = gainAt (high ? 250 : 2000) - gainAt (high ? 500 : 2000 * 2);
        const double expected = high ? -6.0 * order : 6.0 * order;
        check (std::abs (at + 3.01) < 0.2 && pass > -0.3 && std::abs (octave - expected) < 0.25 * std::abs (expected) + 0.5, String (high ? "low" : "high") + " cut order " + String (order) + ": " + String (at, 2) + " dB at cutoff, " + String (octave, 1) + " dB per octave");
    }
    p.editPad (0, [] (Pad& x) { x.lowCut = 90; x.lowOrder = 4; });
    p.editPad (0, [] (Pad& x) { x.punch = 0.35f; x.name = "My drum"; x.renamed = true; });

    const auto wav = p.writePad (0); AudioFormatManager f; f.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> r (f.createReaderFor (wav));
    check (r != nullptr && r->lengthInSamples == p.getKit()->pads[0].rendered->getNumSamples(), "WAV export: " + wav.getFullPathName());
    check (p.writePad (0) == wav, "same audio reuses the file");
    p.editPad (0, [] (Pad& x) { x.gainDb = -3; }); check (p.writePad (0) != wav, "changed audio never overwrites an exported file");
    const auto mid = p.writeMidi(); MidiFile m; FileInputStream in (mid); check (in.openedOk() && m.readFrom (in) && m.getTrack (0)->getNumEvents() >= 8, "MIDI export");

    MemoryBlock state; p.getStateInformation (state);
    Processor q; q.setRateAndBufferSizeDetails (48000, 512); q.prepareToPlay (48000, 512); q.setStateInformation (state.getData(), (int) state.getSize());
    auto k2 = q.getKit(); auto k1 = p.getKit();
    check (k2 != nullptr && k2->pads.size() == k1->pads.size() && k2->pads[0].name == "My drum" && k2->pads[0].punch == 0.35f && k2->pads[0].lowCut == 90.0f && k2->pads[0].lowOrder == 4 && k2->pads[0].output == 1 && q.hasSeparateOutputs(), "project state survives a reload");
    if (k2 != nullptr) { const auto x = play (p, { 60 }), y = play (q, { 60 }); float d = 0; for (int i = 0; i < x.getNumSamples(); ++i) d = jmax (d, std::abs (x.getSample (2, i) - y.getSample (2, i))); check (d < 1.0e-3f, "and sounds the same"); }
    q.setMode (Processor::Slices); q.setSeparateOutputs (false);
    check (level (play (q, { 60 }), 0) > 0.001f, "slices are playable");
    q.toggleLoop(); play (q, {}, 4); check (q.isLoopPlaying(), "original loop plays"); q.toggleLoop(); play (q, {}, 4); check (! q.isLoopPlaying(), "and stops");

    p.loadBlocking (loop);
    screenshot (p, out.getChildFile ("screenshot.png"), 1000, 680);
    screenshot (p, out.getChildFile ("small.png"), 640, 440);
    screenshot (p, out.getChildFile ("large.png"), 1700, 900);
    p.setMode (Processor::Slices); screenshot (p, out.getChildFile ("slices.png"), 1000, 680, [] (Editor& e) { e.selectSlice (2); });
    std::cout << (failures == 0 ? "All checks passed" : String (failures) + " checks failed") << std::endl;
    return failures == 0 ? 0 : 1;
}
