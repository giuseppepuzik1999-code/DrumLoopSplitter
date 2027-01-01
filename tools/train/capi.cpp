// C interface for the Python training scripts.
#include "../../src/core/Analysis.h"
#include <cstring>
using namespace dls;
extern "C"
{
int dls_num_features() { return numFeatures; }
int dls_onsets (const float* x, int n, double sr, float sens, int* out, int max)
{
    auto o = detectOnsets ({ x, x + n }, sr, sens);
    int i = 0; for (; i < (int) o.size() && i < max; ++i) out[i] = o[(size_t) i];
    return i;
}
void dls_features (const float* x, int n, double sr, const int* on, int count, float* out)
{
    std::vector<float> m (x, x + n);
    for (int i = 0; i < count; ++i)
    {
        const int end = i + 1 < count ? on[i + 1] : n;
        auto f = features (measure (m, sr, on[i], end), (end - on[i]) / sr);
        std::memcpy (out + i * numFeatures, f.data(), sizeof (f));
    }
}
// Group index and probabilities per onset; names of the groups as a newline separated list.
int dls_analyse (const float* x, int n, double sr, const int* on, int count, float sens, float grouping, int* starts, int* groups, float* probs, int max, char* names, int namesMax, double* bpm)
{
    Channels c { { x, x + n } };
    Settings s { sens, grouping };
    auto r = count > 0 ? analyseAt (c, sr, { on, on + count }, s) : analyse (c, sr, s);
    std::string all; for (auto& g : r.groups) all += g.name + (g.removed.empty() ? "" : " (isolated)") + "|" + std::to_string (g.confidence) + "\n";
    std::strncpy (names, all.c_str(), (size_t) namesMax - 1); *bpm = r.bpm;
    int i = 0;
    for (; i < (int) r.hits.size() && i < max; ++i) { starts[i] = r.hits[(size_t) i].start; groups[i] = r.hits[(size_t) i].group; std::memcpy (probs + i * NumClasses, r.hits[(size_t) i].probs.data(), sizeof (Probs)); }
    return i;
}
}
