// SPDX-License-Identifier: GPL-3.0-or-later
// ixi audio template (from Clinamen) — the limiter at the output, after Vol. Both channels alike: over 0 dBFS it lowers the volume, never bends
// the wave. What does not go over comes out sample for sample the same, only 3 ms later: the gain has to be down already when a peak comes.
// It recovers at two speeds, so that it does not pump (owner, by ear, StockSynth, Dec 2026; it was one speed, 400 ms): after a single peak, in ~150 ms;
// while it goes over again and again it stays near the volume that is needed and recovers slowly, ~4 s. No JUCE; only prepare() allocates.
//   - The delay is the same with the limiter off, so the switch makes no click and the host's compensation does not change:
//     setLatencySamples (ixi::Limiter::latency (sampleRate)) in prepareToPlay.
//   - An app that stops computing in silence goes on calling process() until empty().
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

namespace ixi
{

class Limiter
{
public:
    static constexpr double ceiling = 1.0;   // 0 dBFS

    std::atomic<bool> on { true };           // the switch in SETTINGS; from any thread

    /** For the interface: how much it has turned the output down since the last call, at the most, in dB: 0 or less, and 0 in silence. Any thread, but only one reader. */
    float takeReductionDb() noexcept { return 20.0f * std::log10 (std::max (1.0e-6f, lowest.exchange (1.0f, std::memory_order_relaxed))); }

    /** How many samples there are in the 3 ms. The sound comes out one less than this late: latency(). */
    static int window (double sampleRate) { return std::max (8, (int) std::floor (0.003 * sampleRate + 0.5)); }
    static int latency (double sampleRate) { return window (sampleRate) - 1; }

    void prepare (double sampleRate)
    {
        N = window (sampleRate);
        auto speed = [sampleRate] (double seconds) { return 1 - std::exp (-1 / (seconds * sampleRate)); };
        fast = speed (0.15); down = speed (0.02); slow = speed (4.0);
        const auto n = (size_t) N;
        l.assign (n, 0.0f);
        r.assign (n, 0.0f);
        g.assign (n, unit);
        v.assign (n, 0.0f);
        at.assign (n, 0);
        sum = N * unit;
        gain = usual = 1;
        t = 0;
        head = size = 0;
        quiet = untouched = N;
    }

    /** Nothing is left inside: with silence coming in, silence goes out. */
    bool empty() const noexcept { return quiet >= N; }

    /** Is it lowering the volume now? Audio thread. */
    bool acting() const noexcept { return untouched < N; }

    /** A mono output: the same pointer twice is wrong; pass nullptr as R. */
    void process (float* L, float* R, int n) noexcept
    {
        if (l.empty()) return;   // prepare() has not run yet
        const bool active = on.load (std::memory_order_relaxed);
        float low = 1.0f;
        for (int i = 0; i < n; ++i, ++t)
        {
            const auto k = (size_t) (t % N), o = (size_t) ((t + 1) % N);     // o: the oldest sample, N - 1 back
            const float inL = finite (L[i]), inR = R != nullptr ? finite (R[i]) : 0.0f;
            const double x = std::max (std::abs (inL), std::abs (inR)), need = active && x > ceiling ? ceiling / x : 1.0;
            quiet = x > 0 ? 0 : std::min (N, quiet + 1);
            // the lowest gain needed in the last N samples: a queue in which each one is higher than the one before
            if (size > 0 && at[(size_t) head] <= t - N) { head = (head + 1) % N; --size; }
            while (size > 0 && v[(size_t) ((head + size - 1) % N)] >= need) --size;
            const auto e = (size_t) ((head + size++) % N);
            v[e] = (float) need;
            at[e] = t;
            const double m = v[(size_t) head];
            // `usual`: the gain needed of late. A short peak hardly lowers it, many do; it comes back slowly. `gain` comes back fast, but only up to it
            usual += m < usual ? (m - usual) * down : (1.0 - usual) * (active ? slow : fast);   // switched off: nothing to hold back, so not slowly
            const double to = std::min (m, usual);
            gain = m < gain ? m : to > gain ? gain + (to - gain) * fast : gain;
            if (m >= 1.0 && usual > 0.999 && gain > 0.999) gain = usual = 1.0;                      // all the way back (the last step is 0.01 dB), or it would never be the same sound again
            untouched = gain >= 1.0 ? std::min (N, untouched + 1) : 0;
            sum -= g[k];                                                     // the mean of the last N gains is the ramp
            g[k] = (long long) (gain * (double) unit);                       // rounded down: never more than asked for
            sum += g[k];
            const double a = (double) sum / (double) (N * unit);
            if (quiet < N) low = std::min (low, (float) a);                  // in silence it still recovers, for 15 s or so, but it turns nothing down
            l[k] = inL;
            r[k] = inR;
            L[i] = (float) (l[o] * a);
            if (R != nullptr) R[i] = (float) (r[o] * a);
        }
        for (float was = lowest.load (std::memory_order_relaxed); low < was && ! lowest.compare_exchange_weak (was, low, std::memory_order_relaxed);) {}
    }

private:
    /** The gains are summed as whole numbers, so nothing is left of the ones that went out: with a double, a rounding rest of 1e-16 let a sample of 1e30
        out at 170082 (GrainBox, Dec 2026). */
    static constexpr long long unit = 1LL << 40;
    static float finite (float x) noexcept { return std::isfinite (x) ? x : 0.0f; }   // a NaN or an infinity must not reach the output

    int N = 8, head = 0, size = 0, quiet = 8, untouched = 8;
    long long t = 0, sum = 8 * unit;
    double gain = 1, usual = 1, fast = 0, down = 0, slow = 0;
    std::atomic<float> lowest { 1.0f };
    std::vector<float> l, r, v;         // the 3 ms; the queue of the lowest gain needed, with when (at)
    std::vector<long long> at, g;       // g: the last gains
};

} // namespace ixi
