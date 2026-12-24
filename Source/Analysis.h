// GainStage Mess-Kern (ohne JUCE, header-only, testbar).
// Messung pro Instanz: LUFS (BS.1770-4), RMS, Sample-/True-Peak, Korrelation, Breite, DC, Clips, Stille, 8 Oktavbaender.
// Keine Speicherallokation nach prepare(); process() ist fuer den Audio-Thread geeignet.
#pragma once
#include "GainStageDSP.h"
#include <array>
#include <cmath>
#include <algorithm>

namespace gs
{
constexpr double kPi = 3.14159265358979323846;
constexpr int kNumBands = 8;
constexpr float kBandHz[kNumBands] = { 63.f, 125.f, 250.f, 500.f, 1000.f, 2000.f, 4000.f, 8000.f };

struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    inline double process (double x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void clear() { z1 = z2 = 0; }
};

struct Snapshot
{
    bool valid = false;
    float seconds = 0.f;          // analysierte Dauer
    float lufsI = kFloorDb, lufsMaxS = kFloorDb, lufsMaxM = kFloorDb;
    float lufsShortNow = kFloorDb; // aktuelle Short-Term-Lautheit (3 s, fuer Fair A/B)
    float rmsMean = kFloorDb;     // Mittel ueber Bloecke > -60 dBFS
    float samplePeak = kFloorDb, truePeak = kFloorDb;
    float plr = 0.f, crest = 0.f; // PLR = TP - LUFS-I ; Crest = Peak - RMS
    float corr = 1.f, widthPct = 0.f, dcPct = 0.f;
    int clips = 0;
    float silencePct = 0.f;
    float band[kNumBands];
    Snapshot() { for (auto& b : band) b = kFloorDb; }
};

class Analyzer
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        blockLen = std::max (1, (int) std::lround (sr * 0.1));
        designK();
        designBands();
        buildTruePeakFilter();
        reset();
    }

    void reset()
    {
        for (auto& f : kShelf) f.clear();
        for (auto& f : kHp) f.clear();
        for (auto& ch : bandFilt) for (auto& f : ch) f.clear();
        for (auto& h : tpHist) h.fill (0.0);
        tpPos = 0;
        sbRing.fill (0.0); sbCount = 0; blockPos = 0;
        kAcc = rmsAcc = 0.0; bandAcc.fill (0.0);
        histCount.fill (0); histEnergy.fill (0.0);
        shortNow = -1.0e9;
        maxM = maxS = -1.0e9; // in dB, -1e9 = ungueltig
        rmsSum = 0.0; rmsBlocks = 0; silentBlocks = 0; totalBlocks = 0;
        bandSum.fill (0.0); bandBlocks = 0;
        samplePk = tpPk = 0.0;
        dcSum[0] = dcSum[1] = 0.0; totalSamples = 0;
        sLL = sRR = sLR = sM = sS = 0.0;
        clipCount = 0; inClip = false;
        stereoSeen = false;
    }

    // Gibt true zurueck, wenn mindestens ein 100-ms-Block abgeschlossen wurde (-> Snapshot aktualisieren)
    bool process (const float* const* in, int numCh, int n)
    {
        if (numCh <= 0 || n <= 0) return false;
        const int nch = std::min (numCh, 2);
        if (nch == 2) stereoSeen = true;
        bool updated = false;
        constexpr double clipLin = 0.98855309; // -0.1 dBFS

        for (int i = 0; i < n; ++i)
        {
            double x[2];
            x[0] = in[0][i];
            x[1] = nch > 1 ? (double) in[1][i] : x[0];

            // K-Gewichtung (bei Mono: Dual-Mono-Aequivalent)
            for (int c = 0; c < 2; ++c)
            {
                const double y = kHp[c].process (kShelf[c].process (x[c]));
                kAcc += y * y;
            }

            bool anyClip = false;
            double ms = 0.0;
            for (int c = 0; c < nch; ++c)
            {
                const double a = std::fabs (x[c]);
                samplePk = std::max (samplePk, a);
                tpPk = std::max (tpPk, a);
                if (a >= clipLin) anyClip = true;
                dcSum[c] += x[c];
                ms += x[c] * x[c];

                // True-Peak: 4x Oversampling, Phasen 1..3
                auto& h = tpHist[c];
                h[(size_t) tpPos] = x[c];
                for (int p = 0; p < 3; ++p)
                {
                    double acc = 0.0;
                    for (int j = 0; j < kTpTaps; ++j)
                        acc += h[(size_t) ((tpPos - j) & (kTpTaps - 1))] * tpCoef[(size_t) p][(size_t) j];
                    tpPk = std::max (tpPk, std::fabs (acc));
                }

                // Oktavbaender
                for (int b = 0; b < kNumBands; ++b)
                {
                    const double y = bandFilt[(size_t) c][(size_t) b].process (x[c]);
                    bandAcc[(size_t) b] += y * y / nch;
                }
            }
            tpPos = (tpPos + 1) & (kTpTaps - 1);
            if (anyClip) { if (! inClip) { ++clipCount; inClip = true; } } else inClip = false;
            rmsAcc += ms / nch;

            if (nch == 2)
            {
                sLL += x[0] * x[0]; sRR += x[1] * x[1]; sLR += x[0] * x[1];
                const double m = 0.5 * (x[0] + x[1]), s = 0.5 * (x[0] - x[1]);
                sM += m * m; sS += s * s;
            }
            ++totalSamples;

            if (++blockPos >= blockLen) { finishBlock(); updated = true; }
        }
        return updated;
    }

    Snapshot snapshot() const
    {
        Snapshot s;
        s.seconds = (float) (totalSamples / sr);
        s.valid = totalSamples > 0;
        s.samplePeak = toDb ((float) samplePk);
        s.truePeak = toDb ((float) std::max (tpPk, samplePk));
        s.crest = 0.f;

        // integrierte Lautheit mit Gating
        double eAll = 0.0; long nAll = 0;
        for (int i = 0; i < kBins; ++i) { eAll += histEnergy[(size_t) i]; nAll += histCount[(size_t) i]; }
        if (nAll > 0)
        {
            const double thr = zToLufs (eAll / (double) nAll) - 10.0;
            double e = 0.0; long cnt = 0;
            for (int i = 0; i < kBins; ++i)
            {
                const double center = -70.0 + 0.1 * (i + 0.5);
                if (center > thr) { e += histEnergy[(size_t) i]; cnt += histCount[(size_t) i]; }
            }
            if (cnt > 0) s.lufsI = (float) zToLufs (e / (double) cnt);
        }
        if (maxM > -1.0e8) s.lufsMaxM = (float) maxM;
        if (maxS > -1.0e8) s.lufsMaxS = (float) maxS;
        if (shortNow > -1.0e8) s.lufsShortNow = (float) shortNow;

        if (rmsBlocks > 0) s.rmsMean = powerToDb (rmsSum / rmsBlocks);
        if (totalBlocks > 0) s.silencePct = (float) (100.0 * silentBlocks / totalBlocks);
        if (s.lufsI > kFloorDb + 1.f) s.plr = s.truePeak - s.lufsI;
        if (s.rmsMean > kFloorDb + 1.f) s.crest = s.samplePeak - s.rmsMean;

        if (stereoSeen && sLL > 1e-12 && sRR > 1e-12)
            s.corr = (float) std::clamp (sLR / std::sqrt (sLL * sRR), -1.0, 1.0);
        else
            s.corr = 1.f;
        const double ms = sM + sS;
        s.widthPct = (stereoSeen && ms > 1e-12) ? (float) (100.0 * sS / ms) : 0.f;

        if (totalSamples > 0)
            s.dcPct = (float) (100.0 * std::max (std::fabs (dcSum[0]), std::fabs (dcSum[1])) / (double) totalSamples);
        s.clips = clipCount;

        if (bandBlocks > 0)
            for (int b = 0; b < kNumBands; ++b) s.band[b] = powerToDb (bandSum[(size_t) b] / bandBlocks);
        return s;
    }

private:
    static constexpr int kBins = 800;     // -70 .. +10 LU in 0.1er Schritten
    static constexpr int kTpTaps = 16;
    static constexpr double kSilenceDb = -60.0;

    static double zToLufs (double z) { return z > 1.0e-14 ? -0.691 + 10.0 * std::log10 (z) : -1000.0; }

    void finishBlock()
    {
        const double zBlock = kAcc / blockLen;
        const double p = rmsAcc / blockLen;
        sbRing[(size_t) (sbCount % 30)] = zBlock;
        ++sbCount;
        kAcc = rmsAcc = 0.0; blockPos = 0;

        if (sbCount >= 4)
        {
            double z = 0.0;
            for (int k = 1; k <= 4; ++k) z += sbRing[(size_t) ((sbCount - k) % 30)];
            z /= 4.0;
            const double L = zToLufs (z);
            maxM = std::max (maxM, L);
            if (L > -70.0)
            {
                int idx = (int) std::floor ((L + 70.0) / 0.1);
                idx = std::clamp (idx, 0, kBins - 1);
                ++histCount[(size_t) idx];
                histEnergy[(size_t) idx] += z;
            }
        }
        if (sbCount >= 30)
        {
            double z = 0.0;
            for (double v : sbRing) z += v;
            maxS = std::max (maxS, zToLufs (z / 30.0));
            shortNow = zToLufs (z / 30.0);
        }

        ++totalBlocks;
        const bool silent = powerToDb (p) <= (float) kSilenceDb;
        if (silent) ++silentBlocks;
        else
        {
            rmsSum += p; ++rmsBlocks;
            for (int b = 0; b < kNumBands; ++b) bandSum[(size_t) b] += bandAcc[(size_t) b] / blockLen;
            ++bandBlocks;
        }
        bandAcc.fill (0.0);
    }

    void designK()
    {
        // Stufe 1: Hochfrequenz-Shelf, Stufe 2: Hochpass (RLB) - Koeffizienten fuer beliebige Samplerate
        {
            const double G = 3.999843853973347, Q = 0.7071752369554196, fc = 1681.9744509555319;
            const double K = std::tan (kPi * fc / sr);
            const double Vh = std::pow (10.0, G / 20.0);
            const double Vb = std::pow (Vh, 0.4996667741545416);
            const double a0 = 1.0 + K / Q + K * K;
            Biquad f;
            f.b0 = (Vh + Vb * K / Q + K * K) / a0;
            f.b1 = 2.0 * (K * K - Vh) / a0;
            f.b2 = (Vh - Vb * K / Q + K * K) / a0;
            f.a1 = 2.0 * (K * K - 1.0) / a0;
            f.a2 = (1.0 - K / Q + K * K) / a0;
            kShelf[0] = kShelf[1] = f;
        }
        {
            const double Q = 0.5003270373253953, fc = 38.13547087613982;
            const double K = std::tan (kPi * fc / sr);
            const double a0 = 1.0 + K / Q + K * K;
            Biquad f;
            f.b0 = 1.0; f.b1 = -2.0; f.b2 = 1.0;
            f.a1 = 2.0 * (K * K - 1.0) / a0;
            f.a2 = (1.0 - K / Q + K * K) / a0;
            kHp[0] = kHp[1] = f;
        }
    }

    void designBands()
    {
        const double Q = std::sqrt (2.0); // ca. eine Oktave Bandbreite
        for (int b = 0; b < kNumBands; ++b)
        {
            Biquad f;
            const double w0 = 2.0 * kPi * kBandHz[b] / sr;
            if (kBandHz[b] < 0.45 * sr)
            {
                const double alpha = std::sin (w0) / (2.0 * Q);
                const double a0 = 1.0 + alpha;
                f.b0 = alpha / a0; f.b1 = 0.0; f.b2 = -alpha / a0;
                f.a1 = -2.0 * std::cos (w0) / a0; f.a2 = (1.0 - alpha) / a0;
            }
            else { f.b0 = 0.0; } // Band oberhalb Nyquist-Bereich: stumm
            bandFilt[0][(size_t) b] = bandFilt[1][(size_t) b] = f;
        }
    }

    void buildTruePeakFilter()
    {
        // Hann-gefensterte Sinc-Interpolation, Phasen 1/4, 2/4, 3/4 (16 Taps)
        for (int p = 0; p < 3; ++p)
        {
            const double frac = (p + 1) / 4.0;
            for (int m = 0; m < kTpTaps; ++m)
            {
                const double tau = (kTpTaps / 2) - m - frac; // Abstand in Samples
                const double w = 0.5 * (1.0 + std::cos (kPi * tau / (kTpTaps / 2)));
                const double sinc = std::fabs (tau) < 1e-9 ? 1.0 : std::sin (kPi * tau) / (kPi * tau);
                tpCoef[(size_t) p][(size_t) m] = (std::fabs (tau) < kTpTaps / 2) ? w * sinc : 0.0;
            }
        }
    }

    double sr = 48000.0;
    int blockLen = 4800, blockPos = 0;
    std::array<Biquad, 2> kShelf, kHp;
    std::array<std::array<Biquad, kNumBands>, 2> bandFilt;
    std::array<std::array<double, kTpTaps>, 2> tpHist {};
    std::array<std::array<double, kTpTaps>, 3> tpCoef {};
    int tpPos = 0;
    std::array<double, 30> sbRing {};
    long sbCount = 0;
    double kAcc = 0.0, rmsAcc = 0.0;
    std::array<double, kNumBands> bandAcc {}, bandSum {};
    std::array<long, kBins> histCount {};
    std::array<double, kBins> histEnergy {};
    double maxM = -1.0e9, maxS = -1.0e9, shortNow = -1.0e9;
    double rmsSum = 0.0; long rmsBlocks = 0, silentBlocks = 0, totalBlocks = 0, bandBlocks = 0;
    double samplePk = 0.0, tpPk = 0.0;
    double dcSum[2] = { 0, 0 };
    long totalSamples = 0;
    double sLL = 0, sRR = 0, sLR = 0, sM = 0, sS = 0;
    int clipCount = 0; bool inClip = false, stereoSeen = false;
};
} // namespace gs
