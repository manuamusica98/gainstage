// GainStage DSP-Kern (ohne JUCE, testbar). Konvention: dBFS RMS, Sinus mit Spitze 0 dBFS = -3.01 dBFS RMS.
#pragma once
#include <algorithm>
#include <cmath>

namespace gs
{
constexpr float kFloorDb = -120.0f;

inline float toDb (float lin) { return lin > 1.0e-6f ? 20.0f * std::log10 (lin) : kFloorDb; }
inline float powerToDb (double p) { return p > 1.0e-12 ? (float) (10.0 * std::log10 (p)) : kFloorDb; }
inline float fromDb (float db) { return std::pow (10.0f, db / 20.0f); }

// Pegelmesser: RMS (300 ms Zeitkonstante) und Spitze mit Abfall 20 dB/s
class LevelMeter
{
public:
    void prepare (double sr)
    {
        sampleRate = sr;
        rmsCoeff = std::exp (-1.0 / (0.3 * sr));
        peakDecay = std::pow (10.0, -1.0 / sr); // -20 dB pro Sekunde
        reset();
    }
    void reset() { power = 0.0; peak = 0.0; samplePeakHold = 0.0; }

    void process (const float* const* in, int numCh, int n)
    {
        if (numCh <= 0) return;
        for (int i = 0; i < n; ++i)
        {
            double ms = 0.0, pk = 0.0;
            for (int c = 0; c < numCh; ++c)
            {
                const double x = in[c][i];
                ms += x * x;
                pk = std::max (pk, std::fabs (x));
            }
            ms /= numCh;
            power = rmsCoeff * power + (1.0 - rmsCoeff) * ms;
            peak = std::max (pk, peak * peakDecay);
            samplePeakHold = std::max (samplePeakHold, pk);
        }
    }
    float rmsDb() const { return powerToDb (power); }
    float peakDb() const { return toDb ((float) peak); }
    float maxPeakDb() const { return toDb ((float) samplePeakHold); }
    void resetHold() { samplePeakHold = 0.0; }

private:
    double sampleRate = 44100.0, rmsCoeff = 0.0, peakDecay = 1.0;
    double power = 0.0, peak = 0.0, samplePeakHold = 0.0;
};

// Lernmodus: misst die mittlere Energie des Eingangs (Stille unter dem Gate wird ignoriert)
class Learner
{
public:
    void prepare (double sr)
    {
        blockLen = std::max (1, (int) (sr * 0.1)); // 100-ms-Bloecke
        sampleRate = sr;
        active = false; done = false;
    }
    void start (float gateDbIn = -60.0f, float maxSecondsIn = 20.0f)
    {
        gateDb = gateDbIn; maxSeconds = maxSecondsIn;
        sumPower = 0.0; gatedBlocks = 0; totalBlocks = 0; acc = 0.0; accCount = 0;
        done = false; active = true;
    }
    void stop() { if (active) { active = false; done = true; } }
    bool isActive() const { return active; }
    bool isDone() const { return done; }
    void clearDone() { done = false; }
    float elapsedSeconds() const { return (float) (totalBlocks * 0.1); }
    int gatedBlockCount() const { return gatedBlocks; }
    bool hasResult() const { return gatedBlocks >= 10; } // mindestens 1 s hörbares Material
    float measuredDb() const { return gatedBlocks > 0 ? powerToDb (sumPower / gatedBlocks) : kFloorDb; }

    void process (const float* const* in, int numCh, int n)
    {
        if (! active || numCh <= 0) return;
        for (int i = 0; i < n; ++i)
        {
            double ms = 0.0;
            for (int c = 0; c < numCh; ++c) { const double x = in[c][i]; ms += x * x; }
            acc += ms / numCh;
            if (++accCount >= blockLen)
            {
                const double p = acc / accCount;
                acc = 0.0; accCount = 0; ++totalBlocks;
                if (powerToDb (p) > gateDb) { sumPower += p; ++gatedBlocks; }
                if (elapsedSeconds() >= maxSeconds) { stop(); return; }
            }
        }
    }

private:
    double sampleRate = 44100.0, sumPower = 0.0, acc = 0.0;
    int blockLen = 4410, accCount = 0, gatedBlocks = 0, totalBlocks = 0;
    float gateDb = -60.0f, maxSeconds = 20.0f;
    bool active = false, done = false;
};

// Trim, der den gemessenen Pegel auf den Zielpegel bringt (begrenzt auf +-24 dB)
inline float computeTrimDb (float measuredDb, float targetDb)
{
    return std::clamp (targetDb - measuredDb, -24.0f, 24.0f);
}
} // namespace gs
