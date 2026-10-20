// Singer Loop — time stretch sin cambio de tono (WSOLA, un grano nuevo cada medio grano).
// Reemplaza al modo "basic" de groove~ de la versión Max for Live. Sin dependencias de JUCE.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace sl {

class Stretcher
{
public:
    void prepare (double sampleRate)
    {
        int g = (int) std::lround (0.040 * sampleRate);
        g &= ~1;
        if (g < 64) g = 64;
        grain_ = g;
        hop_ = g / 2;
        search_ = std::min ((int) std::lround (0.005 * sampleRate), hop_ / 2);
        window_.assign ((size_t) g, 0.0f);
        for (int i = 0; i < g; ++i)
            window_[(size_t) i] = 0.5f * (1.0f - (float) std::cos (6.283185307179586 * (double) i / (double) g));
        tmplL_.assign ((size_t) (hop_ / 2 + 2), 0.0f);
        tmplR_.assign ((size_t) (hop_ / 2 + 2), 0.0f);
        reset();
    }

    void reset()
    {
        hopCounter_ = 0;
        grains_[0].active = grains_[1].active = false;
        prevStart_ = -1;
        first_ = true;
        nextGrain_ = 0;
    }

    int grainLength() const { return grain_; }

    // Una muestra de salida. nominalPos = posición de análisis (en fotogramas del loop, 0..N).
    // Requiere N >= 2 * grainLength() (si no, el motor no usa el stretch).
    void tick (const float* L, const float* R, int64_t N, double nominalPos, float& outL, float& outR)
    {
        if (hopCounter_ == 0)
        {
            startGrain (L, R, N, nominalPos);
            hopCounter_ = hop_;
        }
        --hopCounter_;

        float sl = 0.0f, sr = 0.0f;
        for (auto& g : grains_)
        {
            if (! g.active) continue;
            const float w = (g.first && g.idx < hop_) ? 1.0f : window_[(size_t) g.idx];
            int64_t p = g.start + g.idx;
            if (p >= N) p -= N;
            sl += w * L[p];
            sr += w * R[p];
            if (++g.idx >= grain_) g.active = false;
        }
        outL = sl;
        outR = sr;
    }

private:
    struct Grain
    {
        bool active = false;
        bool first = false;
        int64_t start = 0;
        int idx = 0;
    };

    static int64_t wrap (int64_t i, int64_t N)
    {
        i %= N;
        if (i < 0) i += N;
        return i;
    }

    void startGrain (const float* L, const float* R, int64_t N, double nominalPos)
    {
        const int64_t nom = wrap ((int64_t) std::floor (nominalPos + 0.5), N);
        int64_t best = nom;

        if (prevStart_ >= 0 && N >= 4 * (int64_t) grain_ && search_ > 0)
        {
            // plantilla: lo que seguiría de forma natural al grano anterior
            int64_t tb = wrap (prevStart_ + hop_, N);
            const int steps = hop_ / 2;
            for (int k = 0; k < steps; ++k)
            {
                int64_t p = tb + 2 * k;
                if (p >= N) p -= N;
                tmplL_[(size_t) k] = L[p];
                tmplR_[(size_t) k] = R[p];
            }

            double bestScore = -1e30;
            int bestD = 0;
            for (int d = -search_; d <= search_; ++d)
            {
                int64_t cb = wrap (nom + d, N);
                double dot = 0.0, en = 1e-9;
                for (int k = 0; k < steps; ++k)
                {
                    int64_t p = cb + 2 * k;
                    if (p >= N) p -= N;
                    const float bl = L[p], br = R[p];                // correlación estéreo: no se anula con canales en contrafase
                    dot += (double) tmplL_[(size_t) k] * (double) bl + (double) tmplR_[(size_t) k] * (double) br;
                    en += (double) bl * (double) bl + (double) br * (double) br;
                }
                const double score = dot / std::sqrt (en);
                if (score > bestScore) { bestScore = score; bestD = d; }
            }
            best = wrap (nom + bestD, N);
        }

        Grain& g = grains_[nextGrain_];
        nextGrain_ ^= 1;
        g.active = true;
        g.first = first_;
        g.start = best;
        g.idx = 0;
        first_ = false;
        prevStart_ = best;
    }

    int grain_ = 1920, hop_ = 960, search_ = 240;
    std::vector<float> window_;
    std::vector<float> tmplL_, tmplR_;
    Grain grains_[2];
    int nextGrain_ = 0;
    int hopCounter_ = 0;
    int64_t prevStart_ = -1;
    bool first_ = true;
};

} // namespace sl
