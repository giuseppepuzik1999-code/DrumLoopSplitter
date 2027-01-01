// The immutable description of a loaded loop and the drums found in it.
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "core/Analysis.h"

using AudioPtr = std::shared_ptr<const juce::AudioBuffer<float>>;

struct Loop
{
    juce::String name;
    AudioPtr audio;
    double sampleRate = 44100.0;
    juce::MemoryBlock flac;                 // kept encoded, hosts ask for the state often
    double seconds() const { return audio->getNumSamples() / sampleRate; }
};
using LoopPtr = std::shared_ptr<const Loop>;

struct Pad
{
    juce::String name;
    std::vector<int> classes, hits, removed;   // classes/removed: dls::DrumClass values
    float confidence = 0.0f;
    AudioPtr isolated;                         // only for drums that were separated from a layer
    juce::MemoryBlock isolatedFlac;

    int   chosen = 0, best = 0;                // indices into hits: the one in use and the cleanest one
    float gainDb = 0.0f, semitones = 0.0f, length = 1.0f;
    float punch = 0.0f;                        // -1..1, transient quieter / louder
    static constexpr float lowCutOff = 20.0f, highCutOff = 20000.0f;   // these positions mean no filter
    float lowCut = lowCutOff, highCut = highCutOff;
    int   lowOrder = 2, highOrder = 2;         // Butterworth order, 6 dB/octave each
    bool  reverse = false, renamed = false;

    AudioPtr rendered;                         // exactly what is heard and dragged out
    int mainClass() const { return classes.empty() ? (int) dls::Perc : classes.front(); }
    void setHits (std::vector<int> newHits, int chosenSlice, int bestSlice);   // kept in the order they are played
    bool touched() const { return renamed || reverse || gainDb != 0.0f || semitones != 0.0f || length != 1.0f || chosen != best || punch != 0.0f || lowCut > lowCutOff || highCut < highCutOff; }
};

struct Slice { int start = 0, end = 0, pad = -1; };

struct Kit : juce::ReferenceCountedObject
{
    using Ptr = juce::ReferenceCountedObjectPtr<Kit>;
    Kit() = default;
    Kit (const Kit& o) : juce::ReferenceCountedObject(), loop (o.loop), slices (o.slices), pads (o.pads), bpm (o.bpm) {}

    LoopPtr loop;
    std::vector<Slice> slices;
    std::vector<Pad> pads;
    double bpm = 0.0;

    juce::String hitName (int pad, int hit) const;     // "Kick - Hit 3", or just "Crash" when there is only one
    juce::String sliceName (int slice) const;
    void renderPad (int index);
    AudioPtr renderSlice (int index) const;

    static Kit::Ptr fromResult (LoopPtr, const dls::Result&, const Kit* previous);
    juce::ValueTree toTree() const;
    static Kit::Ptr fromTree (const juce::ValueTree&);
};

// Transient shaper. Attack window and reaction are measured from the drum itself.
void shapeTransient (juce::AudioBuffer<float>&, double sampleRate, float amount);
void butterworth (juce::AudioBuffer<float>&, double sampleRate, double frequency, int order, bool highPass);
LoopPtr makeLoop (juce::String name, juce::AudioBuffer<float>, double sampleRate);
juce::MemoryBlock encodeFlac (const juce::AudioBuffer<float>&, double sampleRate);
bool decodeAudio (const juce::MemoryBlock&, juce::AudioBuffer<float>&, double& sampleRate);
dls::Channels toChannels (const juce::AudioBuffer<float>&);
// FL Studio counts octaves so that note 60 is C5.
inline juce::String flNoteName (int note) { return juce::MidiMessage::getMidiNoteName (note, true, true, 5); }
