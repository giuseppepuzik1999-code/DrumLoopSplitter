#include "Analysis.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <map>
#include <numeric>
#if ! defined (DLS_NO_MODEL)
 #include "Model.h"
#endif

namespace dls
{
namespace
{
constexpr float pi = 3.14159265358979f;
using cf = std::complex<float>;

struct FFT
{
    explicit FFT (int size) : n (size), rev ((size_t) size), tw ((size_t) size / 2)
    {
        int bits = 0; while ((1 << bits) < n) ++bits;
        for (int i = 0; i < n; ++i) { int r = 0; for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b); rev[(size_t) i] = r; }
        for (int i = 0; i < n / 2; ++i) tw[(size_t) i] = std::polar (1.0f, -2.0f * pi * (float) i / (float) n);
    }
    void run (std::vector<cf>& a, bool inverse = false) const
    {
        for (int i = 0; i < n; ++i) if (rev[(size_t) i] > i) std::swap (a[(size_t) i], a[(size_t) rev[(size_t) i]]);
        for (int len = 2; len <= n; len <<= 1)
            for (int i = 0, step = n / len; i < n; i += len)
                for (int k = 0; k < len / 2; ++k)
                {
                    auto w = tw[(size_t) (k * step)]; if (inverse) w = std::conj (w);
                    const auto x = a[(size_t) (i + k + len / 2)];
                    const cf v (x.real() * w.real() - x.imag() * w.imag(), x.real() * w.imag() + x.imag() * w.real());
                    const auto u = a[(size_t) (i + k)];
                    a[(size_t) (i + k)] = u + v; a[(size_t) (i + k + len / 2)] = u - v;
                }
        if (inverse) for (auto& v : a) v /= (float) n;
    }
    int n; std::vector<int> rev; std::vector<cf> tw;
};

// Band energies of one Hann-windowed frame, in dB.
struct BandAnalyser
{
    BandAnalyser (double sr, int bandCount, float lo, float hi)
        : window (pickWindow (sr)), fft (window * 2), buf ((size_t) window * 2), hann ((size_t) window), bands (bandCount), edges ((size_t) bandCount + 1)
    {
        for (int i = 0; i < window; ++i) hann[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * pi * ((float) i + 0.5f) / (float) window);
        for (int b = 0; b <= bands; ++b)   // evenly spaced on a scale between mel and log
        {
            const float t = (float) b / (float) bands;
            auto warp = [] (float f) { return std::log (1.0f + f / 200.0f); };
            const float f = 200.0f * (std::exp (warp (lo) + t * (warp (hi) - warp (lo))) - 1.0f);
            edges[(size_t) b] = f * (float) fft.n / (float) sr;
        }
    }
    static int pickWindow (double sr) { int w = 512; while ((double) w / sr < 0.018) w *= 2; return w; }

    void frame (const std::vector<float>& x, int start, float* out, int stride = 1)
    {
        const int len = (int) x.size();
        for (int i = 0; i < fft.n; ++i)
        {
            const int p = start + i;
            buf[(size_t) i] = (i < window && p >= 0 && p < len) ? x[(size_t) p] * hann[(size_t) i] : 0.0f;
        }
        fft.run (buf);
        const float norm = 4.0f / ((float) window * (float) window);
        for (int b = 0; b < bands; ++b)
        {
            const float a = edges[(size_t) b], z = edges[(size_t) b + 1];
            float e = 0;
            for (int k = (int) a; k <= (int) z && k < fft.n / 2; ++k)
            {
                const float w = std::min (z, (float) k + 1.0f) - std::max (a, (float) k);
                if (w > 0) e += w * std::norm (buf[(size_t) k]);
            }
            out[b * stride] = 10.0f * std::log10 (e * norm + 1.0e-10f);
        }
    }
    int window; FFT fft; std::vector<cf> buf; std::vector<float> hann; int bands; std::vector<float> edges;
};

constexpr float frameTimes[numFrames] = { -1.0f, 0.0f, 0.005f, 0.012f, 0.022f, 0.036f, 0.056f, 0.085f, 0.130f, 0.200f, 0.300f };

Spectrum measureWith (BandAnalyser& an, const std::vector<float>& mono, double sr, int start, int end)
{
    Spectrum s {};
    an.frame (mono, start - an.window - (int) (0.001 * sr), s.data());
    const float* last = nullptr;
    for (int f = 1; f < numFrames; ++f)
    {
        float* dst = s.data() + f * numBands;
        const int p = start + (int) (frameTimes[f] * sr);
        // A frame that would run into the next hit repeats the last clean one.
        if (f > 1 && p + an.window * 3 / 4 > end) std::copy (last, last + numBands, dst);
        else an.frame (mono, p, dst);
        last = dst;
    }
    return s;
}

int refineOnset (const std::vector<float>& x, double sr, int approx)
{
    const int step = std::max (1, (int) (sr * 0.0005)), len = (int) x.size();
    const int from = std::max (0, approx - (int) (sr * 0.020)), to = std::min (len - 1, approx + (int) (sr * 0.020));
    std::vector<float> env;
    for (int p = from; p < to; p += step)
    {
        float m = 1.0e-5f;
        for (int i = p; i < std::min (to, p + step * 2); ++i)
            m = std::max (m, std::abs (x[(size_t) i]) * 0.3f + std::abs (x[(size_t) i] - (i > 0 ? x[(size_t) i - 1] : 0.0f)));
        env.push_back (std::log (m));
    }
    const int n = (int) env.size();
    if (n < 12) return std::max (0, approx);
    // Steepest rise: the following 4 ms against the preceding 4 ms.
    int best = 0; float bestRise = -1.0f;
    std::vector<float> rises;
    for (int i = 0; i < n - 2; ++i)
    {
        float before = 0, after = 0; int nb = 0, na = 0;
        for (int k = std::max (0, i - 8); k < i; ++k) { before += env[(size_t) k]; ++nb; }
        for (int k = i; k < std::min (n, i + 8); ++k) { after += env[(size_t) k]; ++na; }
        if (nb == 0) { before = from == 0 ? std::log (1.0e-5f) : env[0]; nb = 1; }
        const float rise = after / (float) na - before / (float) nb;
        rises.push_back (rise);
        bestRise = std::max (bestRise, rise);
    }
    // Take the first rise that is nearly as steep: the click of a drum comes before its body.
    while (best < (int) rises.size() - 1 && rises[(size_t) best] < bestRise * 0.8f) ++best;
    while (best < (int) rises.size() - 1 && rises[(size_t) best + 1] > rises[(size_t) best]) ++best;
    int p = from + best * step;
    // Step back to the nearest zero crossing so slices start without a click.
    for (int i = p; i > std::max (1, p - (int) (sr * 0.0015)); --i)
        if ((x[(size_t) i] >= 0) != (x[(size_t) i - 1] >= 0)) return i;
    return p;
}

// Takes a known drum out of a layered hit by scaling its spectrum and masking it away.
Channels subtractDrum (const Channels& audio, double sr, const Hit& layered, const Hit& other)
{
    const int size = BandAnalyser::pickWindow (sr), hop = size / 4;
    FFT fft (size);
    std::vector<float> win ((size_t) size);
    for (int i = 0; i < size; ++i) win[(size_t) i] = std::sqrt (0.5f - 0.5f * std::cos (2.0f * pi * (float) i / (float) size));
    const int len = layered.end - layered.start, otherLen = other.end - other.start, frames = (len + size) / hop + 1, bins = size / 2 + 1;

    auto spectrum = [&] (const std::vector<float>& x, int start, int length, int f, std::vector<cf>& out)
    {
        for (int i = 0; i < size; ++i)
        {
            const int p = f * hop - size + hop + i;
            out[(size_t) i] = (p >= 0 && p < length) ? x[(size_t) (start + p)] * win[(size_t) i] : 0.0f;
        }
        fft.run (out);
    };

    Channels result;
    for (auto& x : audio)
    {
        std::vector<std::vector<cf>> C ((size_t) frames, std::vector<cf> ((size_t) size));
        std::vector<std::vector<float>> H ((size_t) frames, std::vector<float> ((size_t) bins));
        std::vector<cf> tmp ((size_t) size);
        for (int f = 0; f < frames; ++f)
        {
            spectrum (x, layered.start, len, f, C[(size_t) f]);
            spectrum (x, other.start, otherLen, f, tmp);
            for (int k = 0; k < bins; ++k) H[(size_t) f][(size_t) k] = std::norm (tmp[(size_t) k]);
        }
        // Level of the other drum inside the layer: a low percentile of the ratio, over its own strongest bins.
        float peak = 0; for (auto& r : H) for (float v : r) peak = std::max (peak, v);
        std::vector<float> ratios;
        for (int f = 0; f < std::min (frames, 24); ++f)
            for (int k = 3; k + 3 < bins; k += 3)
            {
                float h = 0, c = 0;
                for (int j = -2; j <= 2; ++j) { h += H[(size_t) f][(size_t) (k + j)]; c += std::norm (C[(size_t) f][(size_t) (k + j)]); }
                if (h > peak * 0.01f) ratios.push_back (c / h);
            }
        float gain = 1.0f;
        if (! ratios.empty()) { auto m = ratios.begin() + (long) (ratios.size() * 35 / 100); std::nth_element (ratios.begin(), m, ratios.end()); gain = std::min (4.0f, *m); }

        std::vector<float> out ((size_t) len, 0.0f);
        for (int f = 0; f < frames; ++f)
        {
            auto& c = C[(size_t) f];
            std::vector<float> mask ((size_t) bins);
            for (int k = 0; k < bins; ++k)
            {
                float h = 0, e = 1.0e-12f;
                for (int j = std::max (0, k - 2); j <= std::min (bins - 1, k + 2); ++j) { h += H[(size_t) f][(size_t) j]; e += std::norm (c[(size_t) j]); }
                mask[(size_t) k] = std::sqrt (std::max (0.0004f, 1.0f - 1.6f * gain * h / e));
            }
            for (int k = 0; k < size; ++k) c[(size_t) k] *= mask[(size_t) (k < bins ? k : size - k)];
            fft.run (c, true);
            for (int i = 0; i < size; ++i)
            {
                const int p = f * hop - size + hop + i;
                if (p >= 0 && p < len) out[(size_t) p] += c[(size_t) i].real() * win[(size_t) i] * 0.5f;
            }
        }
        result.push_back (std::move (out));
    }
    return result;
}
} // namespace

const char* className (int c)
{
    static const char* names[] = { "Kick", "Snare", "Clap", "Closed Hat", "Open Hat", "Tom", "Crash", "Ride", "Rim", "Perc", "Shaker" };
    return c >= 0 && c < NumClasses ? names[c] : "Drum";
}

std::vector<float> toMono (const Channels& ch)
{
    if (ch.empty()) return {};
    std::vector<float> m (ch[0].size(), 0.0f);
    for (auto& c : ch) for (size_t i = 0; i < m.size() && i < c.size(); ++i) m[i] += c[i] / (float) ch.size();
    return m;
}

std::vector<int> detectOnsets (const std::vector<float>& mono, double sr, float sensitivity)
{
    const int len = (int) mono.size();
    if (len < (int) (sr * 0.03)) return len > 0 ? std::vector<int> { 0 } : std::vector<int> {};
    constexpr int bands = 32;
    BandAnalyser an (sr, bands, 30.0f, 16000.0f);
    const int hop = std::max (1, (int) (sr * 0.003)), lag = 3;
    const int lead = an.window / hop + lag + 1;                   // silent frames, so a hit at 0 counts
    const int frames = len / hop + lead + 1;
    std::vector<float> L ((size_t) (frames * bands));
    float top = -100.0f;
    for (int f = 0; f < frames; ++f)
    {
        an.frame (mono, (f - lead) * hop, &L[(size_t) (f * bands)]);
        for (int b = 0; b < bands; ++b) top = std::max (top, L[(size_t) (f * bands + b)]);
    }
    if (top < -75.0f) return {};
    const float floorDb = top - 60.0f;                            // ignore anything far below the loudest hit
    for (auto& v : L) v = std::max (v, floorDb) - floorDb;

    std::vector<float> flux ((size_t) frames, 0.0f);
    for (int f = lag; f < frames; ++f)
        for (int b = 0; b < bands; ++b)
        {
            float ref = 0;
            for (int j = std::max (0, b - 1); j <= std::min (bands - 1, b + 1); ++j) ref = std::max (ref, L[(size_t) ((f - lag) * bands + j)]);
            flux[(size_t) f] += std::max (0.0f, L[(size_t) (f * bands + b)] - ref) / bands;
        }

    const float s = std::clamp (sensitivity, 0.0f, 1.0f);
    const float absolute = 1.7f * std::pow (8.0f, 0.5f - s);      // mean dB rise a hit must show
    const float relative = 0.058f * std::pow (6.0f, 0.5f - s);     // share of a typical strong hit
    std::vector<float> sorted (flux); std::sort (sorted.begin(), sorted.end());
    const float strong = sorted[(size_t) ((double) (sorted.size() - 1) * 0.985)];
    const int reach = std::max (1, (int) (0.024 * sr) / hop), around = std::max (4, (int) (0.10 * sr) / hop);

    // Flams and the bursts of a clap belong to one hit, unless the user asks for more detail.
    const int gap = (int) (sr * (0.022 + 0.046 * (1.0 - std::max (0.5f, s))));
    std::vector<int> out;
    for (int f = lag; f < frames; ++f)
    {
        const float v = flux[(size_t) f];
        if (v < absolute || v < strong * relative) continue;
        bool isPeak = true; float mean = 0; int count = 0;
        for (int k = std::max (0, f - around); k <= std::min (frames - 1, f + around); ++k)
        {
            mean += flux[(size_t) k]; ++count;
            if (std::abs (k - f) <= reach && (flux[(size_t) k] > v || (flux[(size_t) k] == v && k < f))) { isPeak = false; break; }
        }
        if (! isPeak || v < mean / (float) count * (1.1f + (0.5f - s))) continue;
        // The flux peaks while the hit slides into the window; its middle is a good first guess.
        const int p = refineOnset (mono, sr, (f - lead) * hop + an.window * 3 / 4);
        if (len - p < (int) (sr * 0.02)) continue;
        if (! out.empty() && p - out.back() <= gap) continue;
        // Noise in a decaying tail wobbles too: a real hit makes at least one wide region clearly louder.
        float before[bands], after[bands], rise = -100.0f;
        an.frame (mono, p - an.window, before); an.frame (mono, p, after);
        for (int r = 0; r < 4; ++r)
        {
            float a = 1.0e-9f, b = 1.0e-9f;
            for (int k = r * 8; k < r * 8 + 8; ++k) { b += std::pow (10.0f, before[k] * 0.1f); a += std::pow (10.0f, after[k] * 0.1f); }
            if (10.0f * std::log10 (a) > top - 60.0f) rise = std::max (rise, 10.0f * std::log10 (a / b));
        }
        if (rise >= 3.0f * (1.5f - s)) out.push_back (p);
    }
    return out;
}

Spectrum measure (const std::vector<float>& mono, double sr, int start, int end)
{
    BandAnalyser an (sr, numBands, 30.0f, 16000.0f);
    return measureWith (an, mono, sr, start, end);
}

std::array<float, numFeatures> features (const Spectrum& s, double seconds)
{
    std::array<float, numFeatures> f {};
    float top = -100.0f;
    for (int i = numBands; i < numBands * numFrames; ++i) top = std::max (top, s[(size_t) i]);
    for (int i = 0; i < numBands * numFrames; ++i) f[(size_t) i] = std::max (-1.5f, (std::max (s[(size_t) i] - top, -70.0f) + 30.0f) / 20.0f);
    f[numFeatures - 1] = (float) std::log2 (std::clamp (seconds, 0.03, 1.0) / 0.2);
    return f;
}

Probs classify (const std::array<float, numFeatures>& in)
{
    Probs p {};
   #if ! defined (DLS_NO_MODEL)
    std::vector<float> a (in.begin(), in.end()), b;
    const float* w = model::weights;
    for (int l = 0; l < model::numLayers; ++l)
    {
        const int ni = model::sizes[l], no = model::sizes[l + 1];
        b.assign ((size_t) no, 0.0f);
        for (int o = 0; o < no; ++o)
        {
            float sum = *w++;
            for (int i = 0; i < ni; ++i) sum += a[(size_t) i] * *w++;
            b[(size_t) o] = l + 1 < model::numLayers ? std::max (0.0f, sum) : 1.0f / (1.0f + std::exp (-sum));
        }
        a.swap (b);
    }
    for (int i = 0; i < NumClasses; ++i) p[(size_t) i] = a[(size_t) i];
   #else
    (void) in;
   #endif
    return p;
}

// Mean spectral difference in dB, level-independent and blind to bands masked by earlier tails.
float distance (const Hit& a, const Hit& b)
{
    float num = 0, den = 0, offset = 0, offW = 0;
    static const float frameWeight[numFrames] = { 0, 0.7f, 0.7f, 0.7f, 0.7f, 0.6f, 0.5f, 0.35f, 0.2f, 0.12f, 0.08f };
    std::array<float, numBands * numFrames> w {}, d {};
    for (int f = 1; f < numFrames; ++f)
        for (int k = 0; k < numBands; ++k)
        {
            const size_t i = (size_t) (f * numBands + k);
            const float la = std::max (a.spec[i] - a.level, -45.0f), lb = std::max (b.spec[i] - b.level, -45.0f);
            const float headA = a.spec[i] - a.spec[(size_t) k], headB = b.spec[i] - b.spec[(size_t) k];
            const float head = std::clamp ((std::min (headA, headB) + 1.0f) / 7.0f, 0.05f, 1.0f);
            w[i] = frameWeight[f] * head * (0.15f + std::clamp ((std::max (la, lb) + 45.0f) / 30.0f, 0.0f, 1.0f));
            d[i] = la - lb;
            offset += d[i] * w[i]; offW += w[i];
        }
    offset = std::clamp (offset / std::max (offW, 1.0e-6f), -6.0f, 6.0f);
    for (size_t i = numBands; i < w.size(); ++i) { num += w[i] * std::abs (d[i] - offset); den += w[i]; }
    return num / std::max (den, 1.0e-6f);
}

double estimateBpm (const std::vector<int>& on, int length, double sr)
{
    const double secs = length / sr;
    if (on.size() < 3 || secs < 0.5) return 0.0;
    double best = 0, bestScore = -1;
    // A loop is almost always a whole number of beats, so only those tempos are tried.
    for (int beats = 2; beats <= 256; ++beats)
    {
        const double bpm = 60.0 * beats / secs;
        if (bpm < 65 || bpm > 190) continue;
        const double grid = sr * 60.0 / bpm / 4.0;
        double fit = 0;
        for (int p : on) { const double x = (p - on[0]) / grid, e = std::abs (x - std::round (x)); fit += std::max (0.0, 1.0 - e * 5.0); }
        fit /= (double) on.size();
        const double musical = beats % 16 == 0 ? 1.0 : beats % 8 == 0 ? 0.97 : beats % 4 == 0 ? 0.92 : beats % 2 == 0 ? 0.75 : 0.6;
        const double prior = std::exp (-0.5 * std::pow (std::log2 (bpm / 118.0) / 0.6, 2.0));
        const double score = (fit + 0.1) * musical * (0.55 + 0.45 * prior);
        if (score > bestScore) { bestScore = score; best = bpm; }
    }
    return best;
}

Result analyse (const Channels& audio, double sr, const Settings& settings)
{
    return analyseAt (audio, sr, detectOnsets (toMono (audio), sr, settings.sensitivity), settings);
}

Result analyseAt (const Channels& audio, double sr, std::vector<int> onsets, const Settings& settings)
{
    Result r;
    const auto mono = toMono (audio);
    const int len = (int) mono.size();
    std::sort (onsets.begin(), onsets.end());
    onsets.erase (std::unique (onsets.begin(), onsets.end()), onsets.end());
    onsets.erase (std::remove_if (onsets.begin(), onsets.end(), [len] (int p) { return p < 0 || p >= len - 16; }), onsets.end());
    if (onsets.empty()) return r;
    r.bpm = estimateBpm (onsets, len, sr);

    BandAnalyser an (sr, numBands, 30.0f, 16000.0f);
    const int n = (int) onsets.size();
    for (int i = 0; i < n; ++i)
    {
        Hit h;
        h.start = onsets[(size_t) i]; h.end = i + 1 < n ? onsets[(size_t) i + 1] : len;
        h.spec = measureWith (an, mono, sr, h.start, h.end);
        h.level = *std::max_element (h.spec.begin() + numBands, h.spec.end());
        float head = 0, weight = 0;
        for (int k = 0; k < numBands; ++k)
        {
            const float v = h.spec[(size_t) (numBands + k)], w = std::max (0.0f, v - h.level + 40.0f);
            head += w * std::clamp (v - h.spec[(size_t) k], 0.0f, 40.0f); weight += w;
        }
        h.cleanliness = weight > 0 ? head / weight : 0;
        h.probs = classify (features (h.spec, (h.end - h.start) / sr));
        r.hits.push_back (h);
    }

    // Average-linkage clustering on how the hits sound plus what the classifier heard in them.
    std::vector<std::vector<float>> D ((size_t) n, std::vector<float> ((size_t) n, 0.0f));
    for (int i = 0; i < n; ++i) for (int j = 0; j < i; ++j)
    {
        float pd = 0; for (size_t c = 0; c < NumClasses; ++c) pd += std::abs (r.hits[(size_t) i].probs[c] - r.hits[(size_t) j].probs[c]);
        D[(size_t) i][(size_t) j] = D[(size_t) j][(size_t) i] = distance (r.hits[(size_t) i], r.hits[(size_t) j]) + 2.5f * pd;
    }
    const float limit = 5.0f * std::pow (5.0f, std::clamp (settings.grouping, 0.0f, 1.0f) - 0.5f);
    std::vector<std::vector<int>> cl; for (int i = 0; i < n; ++i) cl.push_back ({ i });
    while (cl.size() > 1)
    {
        float best = 1.0e9f; size_t ba = 0, bb = 0;
        for (size_t a = 0; a < cl.size(); ++a) for (size_t b = 0; b < a; ++b)
            if (D[a][b] < best) { best = D[a][b]; ba = a; bb = b; }
        if (best > limit) break;
        const float na = (float) cl[ba].size(), nb = (float) cl[bb].size();
        for (size_t k = 0; k < cl.size(); ++k) if (k != ba && k != bb)
            D[bb][k] = D[k][bb] = (D[ba][k] * na + D[bb][k] * nb) / (na + nb);
        cl[bb].insert (cl[bb].end(), cl[ba].begin(), cl[ba].end());
        cl.erase (cl.begin() + (long) ba); D.erase (D.begin() + (long) ba);
        for (auto& row : D) row.erase (row.begin() + (long) ba);
    }

    float loudest = -200; for (auto& h : r.hits) loudest = std::max (loudest, h.level);
    auto quality = [&] (int i)
    {
        const auto& h = r.hits[(size_t) i];
        const float secs = (float) ((h.end - h.start) / sr);
        // A loud tail of the previous drum would be part of the sample, whatever band it is in.
        const float tail = *std::max_element (h.spec.begin(), h.spec.begin() + numBands) - h.level;
        return h.cleanliness - 0.8f * std::max (0.0f, tail + 40.0f) + 0.5f * (h.level - loudest) + 9.0f * std::log2 (std::min (secs, 0.6f) + 0.02f);
    };

    for (auto& c : cl)
    {
        Group g; Probs p {};
        for (int i : c) for (size_t k = 0; k < NumClasses; ++k) p[k] += r.hits[(size_t) i].probs[k] / (float) c.size();
        // Look-alikes exclude each other inside one hit.
        auto exclusive = [&p] (std::initializer_list<int> set) { int m = *set.begin(); for (int k : set) if (p[(size_t) k] > p[(size_t) m]) m = k; for (int k : set) if (k != m) p[(size_t) k] = 0; };
        exclusive ({ ClosedHat, OpenHat, Shaker, Ride, Crash });
        exclusive ({ Snare, Clap, Rim });
        exclusive ({ Tom, Perc });
        const int top = (int) (std::max_element (p.begin(), p.end()) - p.begin());
        for (int k = 0; k < NumClasses; ++k) if (k == top || p[(size_t) k] > 0.6f) g.classes.push_back (k);
        g.confidence = p[(size_t) top];
        g.hits = c;
        std::sort (g.hits.begin(), g.hits.end(), [&] (int a, int b) { const float qa = quality (a), qb = quality (b); return qa != qb ? qa > qb : a < b; });
        r.groups.push_back (std::move (g));
    }

    // Drums that only ever sound together with another one: take the known partner out.
    auto soloOf = [&] (int cls) -> const Group*
    {
        const Group* best = nullptr;
        for (auto& g : r.groups) if (g.classes.size() == 1 && g.classes[0] == cls && g.removed.empty() && (best == nullptr || g.hits.size() > best->hits.size())) best = &g;
        return best;
    };
    std::vector<Group> extra;
    for (int cls : { Kick, Snare, Clap, Rim, Tom, Perc })
    {
        if (soloOf (cls) != nullptr) continue;
        const Group* source = nullptr; const Group* partner = nullptr;
        for (auto& g : r.groups)
            if (g.classes.size() == 2 && std::count (g.classes.begin(), g.classes.end(), cls) && (source == nullptr || g.hits.size() > source->hits.size()))
                if (auto* p = soloOf (g.classes[0] == cls ? g.classes[1] : g.classes[0])) { source = &g; partner = p; }
        if (source == nullptr) continue;
        Group g; g.classes = { cls }; g.removed = partner->classes; g.hits = { source->hits[0] }; g.confidence = source->confidence;
        g.isolated = subtractDrum (audio, sr, r.hits[(size_t) source->hits[0]], r.hits[(size_t) partner->hits[0]]);
        extra.push_back (std::move (g));
    }
    for (auto& g : extra) r.groups.push_back (std::move (g));

    std::stable_sort (r.groups.begin(), r.groups.end(), [&] (const Group& a, const Group& b)
    {
        if ((a.classes.size() > 1) != (b.classes.size() > 1)) return a.classes.size() < b.classes.size();
        if (a.classes != b.classes) return a.classes < b.classes;
        return a.hits.size() > b.hits.size();
    });
    std::map<std::string, int> total, seen;
    for (auto& g : r.groups)
    {
        for (size_t i = 0; i < g.classes.size(); ++i) g.name += (i ? " + " : "") + std::string (className (g.classes[i]));
        ++total[g.name];
    }
    for (size_t gi = 0; gi < r.groups.size(); ++gi)
    {
        auto& g = r.groups[gi];
        if (total[g.name] > 1) g.name += " " + std::to_string (++seen[std::string (g.name)]);
        if (g.removed.empty()) for (int i : g.hits) r.hits[(size_t) i].group = (int) gi;
    }
    return r;
}
}
