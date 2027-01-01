// DrumLoopSplitter analysis core. Plain C++17, no JUCE, so the training scripts can load it too.
#pragma once
#include <array>
#include <string>
#include <vector>

namespace dls
{
enum DrumClass { Kick, Snare, Clap, ClosedHat, OpenHat, Tom, Crash, Ride, Rim, Perc, Shaker, NumClasses };
const char* className (int c);

constexpr int numBands  = 32;
constexpr int numFrames = 11;                                  // 1 before the hit + 10 after it
constexpr int numFeatures = numBands * numFrames + 1;          // + slice length

using Spectrum = std::array<float, numBands * numFrames>;      // dB per band, absolute
using Probs    = std::array<float, NumClasses>;

struct Hit
{
    int   start = 0, end = 0;      // samples
    Spectrum spec {};
    Probs probs {};
    float level = 0.0f;            // dB, loudest band after the hit
    float cleanliness = 0.0f;      // how far the hit stands out from the tail before it
    int   group = -1;
};

struct Group
{
    std::string name;
    std::vector<int> classes;      // one entry for a single drum, several for a layered hit
    std::vector<int> hits;         // indices, best-sounding first
    float confidence = 0.0f;
    std::vector<int> removed;      // classes that were taken out again (isolated drums only)
    std::vector<std::vector<float>> isolated;   // audio per channel, only for isolated drums
};

struct Settings { float sensitivity = 0.5f, grouping = 0.5f; }; // both 0..1

struct Result
{
    std::vector<Hit> hits;
    std::vector<Group> groups;
    double bpm = 0.0;
};

using Channels = std::vector<std::vector<float>>;

std::vector<float> toMono (const Channels&);
std::vector<int>   detectOnsets (const std::vector<float>& mono, double sampleRate, float sensitivity);
Spectrum           measure (const std::vector<float>& mono, double sampleRate, int start, int end);
std::array<float, numFeatures> features (const Spectrum&, double lengthSeconds);
Probs              classify (const std::array<float, numFeatures>&);
float              distance (const Hit&, const Hit&);
double             estimateBpm (const std::vector<int>& onsets, int length, double sampleRate);

Result analyse (const Channels&, double sampleRate, const Settings&);
// Same, but with slice positions the user has edited.
Result analyseAt (const Channels&, double sampleRate, std::vector<int> onsets, const Settings&);
}
