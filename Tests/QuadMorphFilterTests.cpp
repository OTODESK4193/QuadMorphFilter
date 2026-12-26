// ============================================================================
// Tests/QuadMorphFilterTests.cpp
// QuadMorphFilter verification suite (MITOSIS-style console test harness)
//
// Tests:
//   G1  All 28 models snapshot (impulse + sine sweep at 48 kHz) & diff vs baseline
//   G2  Multi-SR finite / stability sweep (44.1 / 48 / 96 / 192 kHz, all 28 models)
//   T1  Issue #1: Model 4 (Bitcrush/SRR) follows Cutoff knob (no 1 kHz latch)
//   T2  Issue #2: TptFilter::getMagnitudeForFrequency removed (compile-time)
//                 + FilterVisualizer::magnitudeFor finite across all 28 models
//   T3  Issue #3: Model 26 (Phased Array) Res controls alternating feedback
//                 (distinct outputs, bounded, decaying across stages 2/4/8/16)
//   T4  Issue #4: Model 10 (FDN Reverb) Hall 48 kHz impulse has all 4 arrivals
//   T5  Issue #5: Model 24 (Bode Shifter) quadrature + SSB sideband rejection
//                 (Up -> +shiftHz, Down -> -shiftHz, >= 40 dB rejection)
//   T6  Issue #6: Model 10 (FDN Reverb) Cave 192 kHz x 4x OS un-clamped arrivals
//   T7  Issue #7: TptFilterState layout & zero heap allocations in process()
//   T8  Issue #8: Integer OS latency + 4-filter aligned morphing + Dry/Wet align
//   P1  Processor mono/stereo + state roundtrip + zero NaN/Inf across 44.1-192 kHz
// ============================================================================

#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_dsp/juce_dsp.h>

#include "../Source/DSP/TptFilter.h"
#include "../Source/DSP/TptFilterState.h"
#include "../Source/DSP/TptFilter/Spectral/TptFilter_Spectral.h"
#include "../Source/DSP/MasterLimiter.h"
#include "../Source/DSP/ModelCapabilities.h"
#include "../Source/PluginProcessor.h"
#include "../Source/UI/FilterVisualizer.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <new>
#include <sstream>
#include <string>
#include <vector>

// ============================================================================
// Allocation tracker (used only inside T7 scoped region)
// ============================================================================
namespace
{
    std::atomic<bool> gTrackAllocs { false };
    std::atomic<std::size_t> gAllocCount { 0 };
}

void* operator new (std::size_t size)
{
    if (gTrackAllocs.load(std::memory_order_relaxed))
        gAllocCount.fetch_add(1, std::memory_order_relaxed);
    void* p = std::malloc(size ? size : 1);
    if (!p) throw std::bad_alloc();
    return p;
}

void operator delete (void* p) noexcept
{
    std::free(p);
}

void operator delete (void* p, std::size_t) noexcept
{
    std::free(p);
}

void* operator new[] (std::size_t size)
{
    if (gTrackAllocs.load(std::memory_order_relaxed))
        gAllocCount.fetch_add(1, std::memory_order_relaxed);
    void* p = std::malloc(size ? size : 1);
    if (!p) throw std::bad_alloc();
    return p;
}

void operator delete[] (void* p) noexcept
{
    std::free(p);
}

void operator delete[] (void* p, std::size_t) noexcept
{
    std::free(p);
}

// ============================================================================
// Helpers
// ============================================================================
namespace
{
    constexpr double kPi = 3.14159265358979323846;

    struct ModelMetrics
    {
        double impRms = 0.0;
        double impPeak = 0.0;
        double sweepRms = 0.0;
        double sweepPeak = 0.0;
        bool   allFinite = true;
    };

    double calcRms(const juce::AudioBuffer<float>& buf, int start = 0, int count = -1)
    {
        const int n = (count < 0) ? (buf.getNumSamples() - start) : count;
        if (n <= 0) return 0.0;
        double acc = 0.0;
        const float* p = buf.getReadPointer(0);
        for (int i = 0; i < n; ++i)
        {
            const double v = p[start + i];
            acc += v * v;
        }
        return std::sqrt(acc / static_cast<double>(n));
    }

    double calcPeak(const juce::AudioBuffer<float>& buf)
    {
        double pk = 0.0;
        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        {
            const float* p = buf.getReadPointer(ch);
            for (int i = 0; i < buf.getNumSamples(); ++i)
                pk = std::max(pk, static_cast<double>(std::abs(p[i])));
        }
        return pk;
    }

    bool bufferAllFinite(const juce::AudioBuffer<float>& buf)
    {
        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        {
            const float* p = buf.getReadPointer(ch);
            for (int i = 0; i < buf.getNumSamples(); ++i)
                if (!std::isfinite(p[i])) return false;
        }
        return true;
    }

    double windowEnergy(const juce::AudioBuffer<float>& buf, int center, int halfWin)
    {
        const int n = buf.getNumSamples();
        const int lo = std::max(0, center - halfWin);
        const int hi = std::min(n - 1, center + halfWin);
        double e = 0.0;
        const float* p = buf.getReadPointer(0);
        for (int i = lo; i <= hi; ++i)
        {
            const double v = p[i];
            e += v * v;
        }
        return e;
    }

    int findPeakSample(const juce::AudioBuffer<float>& buf)
    {
        const float* p = buf.getReadPointer(0);
        int idx = 0;
        float best = -1.0f;
        for (int i = 0; i < buf.getNumSamples(); ++i)
        {
            const float a = std::abs(p[i]);
            if (a > best) { best = a; idx = i; }
        }
        return idx;
    }

    double dftAmp(const float* sig, int start, int len, double freq, double fs)
    {
        double re = 0.0, im = 0.0;
        const double w = 2.0 * kPi * freq / fs;
        for (int k = 0; k < len; ++k)
        {
            const double ph = w * (start + k);
            const double s = sig[start + k];
            re += s * std::cos(ph);
            im += s * std::sin(ph);
        }
        return std::hypot(re, im) * 2.0 / static_cast<double>(len);
    }

    void processInBlocks(TptFilter& f, juce::AudioBuffer<float>& buf, int blockSize)
    {
        const int total = buf.getNumSamples();
        for (int pos = 0; pos < total; pos += blockSize)
        {
            const int n = std::min(blockSize, total - pos);
            juce::AudioBuffer<float> sub(buf.getArrayOfWritePointers(), buf.getNumChannels(), pos, n);
            f.process(sub);
        }
    }

    void processInBlocks(QuadMorphFilterAudioProcessor& proc, juce::AudioBuffer<float>& buf, int blockSize)
    {
        juce::MidiBuffer midi;
        const int total = buf.getNumSamples();
        for (int pos = 0; pos < total; pos += blockSize)
        {
            const int n = std::min(blockSize, total - pos);
            juce::AudioBuffer<float> sub(buf.getArrayOfWritePointers(), buf.getNumChannels(), pos, n);
            proc.processBlock(sub, midi);
        }
    }

    ModelMetrics measureModel(int model, double fs, int osMode = 0)
    {
        constexpr int kBlock = 128;
        constexpr int kN = 4096;

        ModelMetrics m;
        auto fp = std::make_unique<TptFilter>();
        TptFilter& f = *fp;
        f.prepare(fs, kBlock, 2);
        f.setOsMode(osMode);
        f.setModel(model);
        f.setType(0);
        f.setSlope(1);
        f.setCutoff(1000.0f);
        f.setResonance(3.0f);

        // Warm up smoother so parameters reach target deterministically
        {
            juce::AudioBuffer<float> warm(2, kBlock * 8);
            warm.clear();
            processInBlocks(f, warm, kBlock);
        }

        // Impulse
        f.reset();
        juce::AudioBuffer<float> imp(2, kN);
        imp.clear();
        imp.setSample(0, 0, 1.0f);
        imp.setSample(1, 0, 1.0f);
        processInBlocks(f, imp, kBlock);
        m.allFinite = m.allFinite && bufferAllFinite(imp);
        m.impRms = calcRms(imp);
        m.impPeak = calcPeak(imp);

        // Log sine sweep (50 Hz -> 12 kHz)
        f.reset();
        juce::AudioBuffer<float> sw(2, kN);
        double phase = 0.0;
        for (int i = 0; i < kN; ++i)
        {
            const double t = static_cast<double>(i) / static_cast<double>(kN - 1);
            const double freq = 50.0 * std::pow(240.0, t);
            phase += 2.0 * kPi * freq / fs;
            const float s = static_cast<float>(0.25 * std::sin(phase));
            sw.setSample(0, i, s);
            sw.setSample(1, i, s);
        }
        processInBlocks(f, sw, kBlock);
        m.allFinite = m.allFinite && bufferAllFinite(sw);
        m.sweepRms = calcRms(sw);
        m.sweepPeak = calcPeak(sw);

        return m;
    }

    int reportResult(const std::string& id, bool pass, const std::string& detail)
    {
        std::cout << "[" << (pass ? "PASS" : "FAIL") << "] " << id << " | " << detail << "\n";
        return pass ? 0 : 1;
    }

    void setParam(juce::AudioProcessorValueTreeState& apvts, const juce::String& id, float rawValue)
    {
        if (auto* p = apvts.getParameter(id))
            p->setValueNotifyingHost(p->convertTo0to1(rawValue));
    }

    double fdnEnergyAt(double hostRate, int osMode, int slopeIdx, const std::array<int, 4>& expectedHostArrivals,
                       double& outArr0, double& outArr1, double& outArr2, double& outArr3)
    {
        constexpr int kBlock = 256;
        const int maxArr = *std::max_element(expectedHostArrivals.begin(), expectedHostArrivals.end());
        const int totalSamples = maxArr + 2048;

        auto fp = std::make_unique<TptFilter>();
        TptFilter& f = *fp;
        f.prepare(hostRate, kBlock, 2);
        f.setOsMode(osMode);
        f.setModel(10);      // FDN Reverb
        f.setType(3);        // Open (flat pre-filter)
        f.setSlope(slopeIdx);
        f.setCutoff(1000.0f);
        f.setResonance(0.1f); // fb == 0.0 -> isolates the 4 first arrivals

        // Warm up smoother
        {
            juce::AudioBuffer<float> warm(2, kBlock * 12);
            warm.clear();
            processInBlocks(f, warm, kBlock);
        }
        f.reset();

        const int osLat = f.getOsLatencySamples();
        juce::AudioBuffer<float> buf(2, totalSamples);
        buf.clear();
        buf.setSample(0, 0, 1.0f);
        buf.setSample(1, 0, 1.0f);
        processInBlocks(f, buf, kBlock);

        outArr0 = windowEnergy(buf, expectedHostArrivals[0] + osLat, 100);
        outArr1 = windowEnergy(buf, expectedHostArrivals[1] + osLat, 100);
        outArr2 = windowEnergy(buf, expectedHostArrivals[2] + osLat, 100);
        outArr3 = windowEnergy(buf, expectedHostArrivals[3] + osLat, 100);

        return std::min({ outArr0, outArr1, outArr2, outArr3 });
    }
}

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    bool dumpBaseline = false;
    std::string baselinePath = "verification/baseline_v110_snapshot.tsv";
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--dump-baseline") == 0)
            dumpBaseline = true;
        else if (std::strcmp(argv[i], "--baseline") == 0 && i + 1 < argc)
            baselinePath = argv[++i];
    }

    std::cout << std::fixed << std::setprecision(6);
    std::cout << "============================================================\n";
    std::cout << " QuadMorphFilter Verification Suite"
              << (dumpBaseline ? " [BASELINE DUMP]" : " [VERIFY]") << "\n";
    std::cout << " JUCE " << JUCE_MAJOR_VERSION << "." << JUCE_MINOR_VERSION << "." << JUCE_BUILDNUMBER << "\n";
    std::cout << " sizeof(TptFilterState) = " << sizeof(TptFilterState) << " bytes ("
              << (static_cast<double>(sizeof(TptFilterState)) / (1024.0 * 1024.0)) << " MiB)\n";
    std::cout << "============================================================\n";

    int failures = 0;

    // ------------------------------------------------------------------------
    // G1: All 28 models snapshot (48 kHz, OS Off)
    // ------------------------------------------------------------------------
    {
        std::map<int, ModelMetrics> baseline;
        if (!dumpBaseline)
        {
            std::ifstream in(baselinePath);
            if (in)
            {
                std::string line;
                std::getline(in, line); // header
                while (std::getline(in, line))
                {
                    if (line.empty()) continue;
                    std::istringstream ss(line);
                    int id = -1;
                    ModelMetrics bm;
                    if (ss >> id >> bm.impRms >> bm.impPeak >> bm.sweepRms >> bm.sweepPeak)
                        baseline[id] = bm;
                }
            }
        }

        std::ofstream out;
        if (dumpBaseline)
        {
            out.open(baselinePath);
            out << "model\timpRms\timpPeak\tsweepRms\tsweepPeak\n";
        }

        bool allOk = true;
        int changedCount = 0;
        for (int m = 0; m < 28; ++m)
        {
            const auto cur = measureModel(m, 48000.0, 0);
            if (!cur.allFinite) allOk = false;
            if (dumpBaseline && out)
            {
                out << m << "\t" << cur.impRms << "\t" << cur.impPeak << "\t"
                    << cur.sweepRms << "\t" << cur.sweepPeak << "\n";
            }
            double delta = 0.0;
            bool changed = false;
            if (!dumpBaseline && baseline.count(m))
            {
                const auto& b = baseline[m];
                delta = std::max({ std::abs(cur.impRms - b.impRms),
                                   std::abs(cur.impPeak - b.impPeak),
                                   std::abs(cur.sweepRms - b.sweepRms),
                                   std::abs(cur.sweepPeak - b.sweepPeak) });
                changed = (delta > 1e-4);
                if (changed) ++changedCount;
            }
            std::cout << "  G1 model=" << std::setw(2) << m
                      << " impRms=" << cur.impRms << " impPk=" << cur.impPeak
                      << " swRms=" << cur.sweepRms << " swPk=" << cur.sweepPeak
                      << " finite=" << (cur.allFinite ? 1 : 0);
            if (!dumpBaseline && baseline.count(m))
                std::cout << " dBase=" << delta << (changed ? " [CHANGED]" : " [UNCHANGED]");
            std::cout << "\n";
        }
        failures += reportResult("G1_SNAPSHOT_28_MODELS", allOk,
                                 allOk ? ("all 28 finite, changed_vs_base=" + std::to_string(changedCount))
                                       : "non-finite output detected");
    }

    // ------------------------------------------------------------------------
    // G2: Multi-SR finite sweep (44.1 / 48 / 96 / 192 kHz, all 28 models)
    // ------------------------------------------------------------------------
    {
        const double rates[4] = { 44100.0, 48000.0, 96000.0, 192000.0 };
        int bad = 0;
        for (double sr : rates)
            for (int m = 0; m < 28; ++m)
                if (!measureModel(m, sr, 0).allFinite)
                    ++bad;
        failures += reportResult("G2_MULTISR_28X4", bad == 0,
                                 "bad=" + std::to_string(bad) + "/112");
    }

    // ------------------------------------------------------------------------
    // T1 (Issue #1): Model 4 Bitcrush/SRR follows Cutoff knob
    // Test directly by changing Cutoff AFTER prepare() (no reset()!).
    // With the old un-ramped SmoothedValue, srrPhase stays latched at 1000 Hz.
    // ------------------------------------------------------------------------
    {
        // Measure SRR alias at 450 Hz (600 - 150 Hz) for a 150 Hz sine input.
        // 450 Hz lies inside BOTH LP passbands (600 Hz and 6000 Hz), so post-SRR
        // filtering does not mask it. If SRR stays latched at 1000 Hz, 450 Hz is tiny.
        auto runM4Direct = [](float fc)
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.prepare(48000.0, 128, 2);
            f.setOsMode(0);
            f.setModel(4);
            f.setType(0);       // LP
            f.setSlope(0);      // 1 stage
            f.setCutoff(fc);    // NO reset() after prepare()!
            f.setResonance(0.707f); // Butterworth passband (~15-bit quantization)
            juce::AudioBuffer<float> warm(2, 128 * 60);
            warm.clear();
            processInBlocks(f, warm, 128);
            juce::AudioBuffer<float> buf(2, 4096);
            for (int i = 0; i < 4096; ++i)
            {
                const float s = static_cast<float>(0.5 * std::sin(2.0 * kPi * 150.0 * i / 48000.0));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            processInBlocks(f, buf, 128);
            return buf;
        };
        auto s600 = runM4Direct(600.0f);
        auto s6k  = runM4Direct(6000.0f);
        // 450 Hz component = SRR image (600 - 150) when SRR == 600 Hz
        const double h600 = dftAmp(s600.getReadPointer(0), 1024, 2560, 450.0, 48000.0);
        const double h6k  = dftAmp(s6k.getReadPointer(0),  1024, 2560, 450.0, 48000.0);
        const double ratio = h600 / std::max(h6k, 1e-12);
        const bool pass = dumpBaseline ? true : (ratio > 10.0 && h600 > 0.05);
        std::ostringstream oss;
        oss << std::scientific << std::setprecision(3)
            << "srrImage@450Hz(fc=600:" << h600 << ", fc=6000:" << h6k << ") ratio=" << ratio;
        failures += reportResult("T1_ISSUE1_MODEL4_CUTOFF_TRACKING", pass, oss.str());
    }

    // ------------------------------------------------------------------------
    // T2 (Issue #2): FilterVisualizer::magnitudeFor finite across 28 models
    // ------------------------------------------------------------------------
    {
        int bad = 0;
        for (int m = 0; m < 28; ++m)
        {
            FilterVisualizer::Snapshot sn;
            sn.enabled = true;
            sn.model = m;
            sn.type = 0;
            sn.slope = 1;
            sn.cutoff = 1000.0f;
            sn.res = 3.0f;
            sn.weight = 1.0f;
            for (float freq : { 20.0f, 100.0f, 500.0f, 1000.0f, 5000.0f, 18000.0f })
            {
                const float mag = FilterVisualizer::magnitudeFor(freq, sn);
                if (!std::isfinite(mag) || mag < 0.0f) ++bad;
            }
        }
        failures += reportResult("T2_ISSUE2_VISUALIZER_MAG_FINITE", bad == 0,
                                 "bad=" + std::to_string(bad) + "/168 (getMagnitudeForFrequency deleted)");
    }

    // ------------------------------------------------------------------------
    // T3 (Issue #3): Model 26 Phased Array Res responsiveness & stability
    // ------------------------------------------------------------------------
    {
        auto runM26 = [](float res, int slopeIdx, float fc)
        {
            constexpr int kBlock = 128;
            constexpr int kN = 8192;
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.prepare(48000.0, kBlock, 2);
            f.setOsMode(0);
            f.setModel(26);
            f.setType(0);
            f.setSlope(slopeIdx);
            f.setCutoff(fc);
            f.setResonance(res);

            juce::AudioBuffer<float> warm(2, kBlock * 60);
            warm.clear();
            processInBlocks(f, warm, kBlock);
            f.reset();

            juce::AudioBuffer<float> buf(2, kN);
            buf.clear();
            for (int i = 0; i < 1024; ++i)
            {
                const float s = static_cast<float>(0.25 * std::sin(2.0 * kPi * 440.0 * i / 48000.0));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            processInBlocks(f, buf, kBlock);
            return buf;
        };

        auto maxDiff = [](const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
        {
            double d = 0.0;
            for (int i = 0; i < a.getNumSamples(); ++i)
                d = std::max(d, static_cast<double>(std::abs(a.getSample(0, i) - b.getSample(0, i))));
            return d;
        };

        bool allStable = true;
        double worstTail = 0.0;
        double minDiff05 = 1e9, minDiff510 = 1e9;
        for (int sl = 0; sl < 4; ++sl)
        {
            for (float fc : { 100.0f, 1000.0f, 10000.0f })
            {
                auto b0 = runM26(0.1f, sl, fc);
                auto b5 = runM26(5.0f, sl, fc);
                auto b10 = runM26(10.0f, sl, fc);
                const bool fin = bufferAllFinite(b0) && bufferAllFinite(b5) && bufferAllFinite(b10);
                const double tail10 = calcRms(b10, 6144, 2048);
                worstTail = std::max(worstTail, tail10);
                if (!fin || calcPeak(b10) > 10.0 || tail10 > 0.2) allStable = false;
                minDiff05 = std::min(minDiff05, maxDiff(b0, b5));
                minDiff510 = std::min(minDiff510, maxDiff(b5, b10));
            }
        }
        // Also verify TptFilter_Spectral directly (no comp/AGC masking)
        auto runM26Direct = [](float res, int stages, float fc)
        {
            auto stp = std::make_unique<TptFilterState>();
            auto& st = *stp;
            st.sampleRate = 48000.0;
            st.filterModel = 26;
            st.filterType = 0;
            st.currentStages = stages;
            st.currentResVal = res;
            const float g = std::tan(juce::MathConstants<float>::pi * fc / 48000.0f);
            st.ladderG = g / (1.0f + g);
            juce::AudioBuffer<float> buf(1, 4096);
            buf.clear();
            for (int i = 0; i < 4096; ++i)
            {
                const float x = static_cast<float>(0.25 * std::sin(2.0 * kPi * 440.0 * i / 48000.0));
                buf.setSample(0, i, TptFilter_Spectral::processSample(0, x, st));
            }
            return buf;
        };
        auto d0 = runM26Direct(0.1f, 8, 1000.0f);
        auto d5 = runM26Direct(5.0f, 8, 1000.0f);
        auto d10 = runM26Direct(10.0f, 8, 1000.0f);
        const double directDiff05 = maxDiff(d0, d5);
        const double directDiff510 = maxDiff(d5, d10);

        const bool pass = dumpBaseline ? true
            : (allStable && minDiff05 > 1e-3 && minDiff510 > 1e-3 && directDiff05 > 1e-2 && directDiff510 > 1e-2);
        std::ostringstream oss;
        oss << std::scientific << std::setprecision(3)
            << "directDiff(0.1,5)=" << directDiff05 << ", directDiff(5,10)=" << directDiff510
            << ", minDiff(0.1,5)=" << minDiff05 << ", minDiff(5,10)=" << minDiff510
            << ", worstTail=" << worstTail << ", stable=" << (allStable ? 1 : 0);
        failures += reportResult("T3_ISSUE3_MODEL26_RES_FEEDBACK", pass, oss.str());
    }

    // ------------------------------------------------------------------------
    // T4 (Issue #4): Model 10 FDN Reverb Hall 48 kHz has all 4 arrivals
    // ------------------------------------------------------------------------
    {
        double e0 = 0, e1 = 0, e2 = 0, e3 = 0;
        // 60ms * 48kHz * {1.0, 1.313, 1.637, 1.911} = {2880, 3781, 4715, 5504}
        const double minE = fdnEnergyAt(48000.0, 0, 1, { 2880, 3781, 4715, 5504 }, e0, e1, e2, e3);
        const bool pass = dumpBaseline ? true : (minE > 1e-4);
        std::ostringstream oss;
        oss << std::scientific << std::setprecision(3)
            << "E=(" << e0 << ", " << e1 << ", " << e2 << ", " << e3 << ")";
        failures += reportResult("T4_ISSUE4_MODEL10_FOUR_ARRIVALS", pass, oss.str());
    }

    // ------------------------------------------------------------------------
    // T5 (Issue #5): Model 24 Bode Shifter sideband rejection & direction
    // ------------------------------------------------------------------------
    {
        auto runM24 = [](int typeIdx, double shiftHz)
        {
            constexpr int kBlock = 128;
            constexpr int kN = 8192;
            const double fs = 48000.0;
            // Invert log mapping: logCenter = log10(sqrt(20*20000)), range = +/- 1000 Hz
            const double logMin = std::log10(20.0);
            const double logMax = std::log10(20000.0);
            const double logCtr = 0.5 * (logMin + logMax);
            const double norm = shiftHz / 1000.0;
            const double logFc = (norm < 0.0) ? (logCtr + norm * (logCtr - logMin))
                                              : (logCtr + norm * (logMax - logCtr));
            const float fc = static_cast<float>(std::pow(10.0, logFc));

            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.prepare(fs, kBlock, 2);
            f.setOsMode(0);
            f.setModel(24);
            f.setType(typeIdx);
            f.setSlope(0);
            f.setCutoff(fc);
            f.setResonance(0.1f); // zero feedback

            juce::AudioBuffer<float> warm(2, kBlock * 60);
            warm.clear();
            processInBlocks(f, warm, kBlock);
            f.reset();

            juce::AudioBuffer<float> buf(2, kN);
            for (int i = 0; i < kN; ++i)
            {
                const float s = static_cast<float>(0.5 * std::cos(2.0 * kPi * 1000.0 * i / fs));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            processInBlocks(f, buf, kBlock);
            return buf;
        };

        auto upBuf = runM24(0, 200.0);
        auto dnBuf = runM24(1, 200.0);
        const double up1200 = dftAmp(upBuf.getReadPointer(0), 4096, 4096, 1200.0, 48000.0);
        const double up800  = dftAmp(upBuf.getReadPointer(0), 4096, 4096,  800.0, 48000.0);
        const double dn1200 = dftAmp(dnBuf.getReadPointer(0), 4096, 4096, 1200.0, 48000.0);
        const double dn800  = dftAmp(dnBuf.getReadPointer(0), 4096, 4096,  800.0, 48000.0);
        const double rejUpDb = 20.0 * std::log10(std::max(up1200, 1e-12) / std::max(up800, 1e-12));
        const double rejDnDb = 20.0 * std::log10(std::max(dn800,  1e-12) / std::max(dn1200, 1e-12));

        const bool pass = dumpBaseline ? true : (rejUpDb >= 40.0 && rejDnDb >= 40.0);
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(2)
            << "Up(1200/800)=" << rejUpDb << " dB, Down(800/1200)=" << rejDnDb << " dB";
        failures += reportResult("T5_ISSUE5_MODEL24_SSB_REJECTION", pass, oss.str());
    }

    // ------------------------------------------------------------------------
    // T6 (Issue #6): Model 10 FDN Cave 192 kHz x 4x OS un-clamped arrivals
    // ------------------------------------------------------------------------
    {
        double e0 = 0, e1 = 0, e2 = 0, e3 = 0;
        // 120ms * 192kHz * {1.0, 1.313, 1.637, 1.911} = {23040, 30252, 37716, 44030}
        // (Inside 4x OS, buffer needs up to 176,118 samples.)
        const double minE = fdnEnergyAt(192000.0, 3, 2, { 23040, 30252, 37716, 44030 }, e0, e1, e2, e3);
        const bool pass = dumpBaseline ? true : (minE > 1e-5);
        std::ostringstream oss;
        oss << std::scientific << std::setprecision(3)
            << "E=(" << e0 << ", " << e1 << ", " << e2 << ", " << e3 << ")";
        failures += reportResult("T6_ISSUE6_FDN_192K_4X_OS", pass, oss.str());
    }

    // ------------------------------------------------------------------------
    // T7 (Issue #7): Zero heap allocations inside TptFilter::process()
    // ------------------------------------------------------------------------
    {
        int allocTotal = 0;
        for (int m : { 0, 1, 2, 10, 17, 18, 19, 20, 24, 25, 26 })
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.prepare(48000.0, 128, 2);
            f.setOsMode(0);
            f.setModel(m);
            f.setSlope(3);
            f.setCutoff(1500.0f);
            f.setResonance(4.0f);

            juce::AudioBuffer<float> buf(2, 128);
            buf.clear();
            buf.setSample(0, 0, 0.5f);

            gAllocCount.store(0, std::memory_order_relaxed);
            gTrackAllocs.store(true, std::memory_order_relaxed);
            f.process(buf);
            // Force parameter change & coeff rebuild under tracker
            f.setCutoff(2500.0f);
            f.setResonance(6.0f);
            f.process(buf);
            gTrackAllocs.store(false, std::memory_order_relaxed);
            allocTotal += static_cast<int>(gAllocCount.load(std::memory_order_relaxed));
        }
        const bool pass = (allocTotal == 0);
        failures += reportResult("T7_ISSUE7_ZERO_AUDIO_ALLOC", pass,
                                 "allocs=" + std::to_string(allocTotal)
                                 + ", sizeof(TptFilterState)=" + std::to_string(sizeof(TptFilterState)));
    }

    // ------------------------------------------------------------------------
    // T8 (Issue #8): Integer OS latency + parallel morph + Dry/Wet alignment
    // ------------------------------------------------------------------------
    {
        // Check exact integer latency reported by TptFilter at 1x/2x/4x
        auto fp = std::make_unique<TptFilter>();
        TptFilter& f = *fp;
        f.prepare(48000.0, 256, 2);
        f.setOsMode(0);
        const int l0 = f.getOsLatencySamples();
        f.setOsMode(2);
        const int l1 = f.getOsLatencySamples();
        f.setOsMode(3);
        const int l2 = f.getOsLatencySamples();

#ifndef QUADMORPH_BASELINE_V110
        const float ex0 = f.getExactOsLatencySamples();
        f.setOsMode(2);
        const float ex1 = f.getExactOsLatencySamples();
        f.setOsMode(0);
        const float ex0b = f.getExactOsLatencySamples();
        const bool exactInt = (std::abs(ex0 - std::round(ex0)) < 1e-4f)
                           && (std::abs(ex1 - std::round(ex1)) < 1e-4f)
                           && (std::abs(ex0b) < 1e-4f);
#else
        const bool exactInt = false;
#endif

        // Test processor alignment: enable A (Model 0, auto 1x) + B (Model 9, auto 4x) in Auto mode
        // Measure impulse peak position for solo A vs solo B vs Dry/Wet 50%
        int peakA = -1, peakB = -1, peakDry50 = -1;
        int procLat = -1;
        int numMajorPeaksDry50 = 0;
        {
            auto procPtr = std::make_unique<QuadMorphFilterAudioProcessor>();
            auto& proc = *procPtr;
            proc.setRateAndBufferSizeDetails(48000.0, 256);
            proc.prepareToPlay(48000.0, 256);
            setParam(proc.apvts, "osMode", 1.0f);       // Auto
            setParam(proc.apvts, "limiterLookahead", 0.0f); // 0 ms to isolate OS alignment
            setParam(proc.apvts, "enableA", 1.0f);
            setParam(proc.apvts, "enableB", 1.0f);
            setParam(proc.apvts, "enableC", 0.0f);
            setParam(proc.apvts, "enableD", 0.0f);
            setParam(proc.apvts, "modelA", 0.0f);       // Clean SVF (auto 1x)
            setParam(proc.apvts, "modelB", 9.0f);       // Wavefolder (auto 4x)
            setParam(proc.apvts, "cutoffA", 18000.0f);
            setParam(proc.apvts, "cutoffB", 18000.0f);
            setParam(proc.apvts, "resA", 0.707f);
            setParam(proc.apvts, "resB", 0.707f);
            setParam(proc.apvts, "dryWet", 100.0f);
            setParam(proc.apvts, "posX", 0.0f);
            setParam(proc.apvts, "posY", 0.0f);

            // Warm up morph weights & smoothers
            juce::AudioBuffer<float> warm(2, 256 * 20);
            warm.clear();
            processInBlocks(proc, warm, 256);
            procLat = proc.getLatencySamples();

            auto runImp = [&](float px, float dw)
            {
                setParam(proc.apvts, "posX", px);
                setParam(proc.apvts, "dryWet", dw);
                juce::AudioBuffer<float> w(2, 256 * 20);
                w.clear();
                processInBlocks(proc, w, 256);

                juce::AudioBuffer<float> b(2, 512);
                b.clear();
                b.setSample(0, 10, 0.5f);
                b.setSample(1, 10, 0.5f);
                processInBlocks(proc, b, 256);
                return b;
            };

            auto bA = runImp(0.0f, 100.0f); // weight on A (Model 0)
            auto bB = runImp(1.0f, 100.0f); // weight on B (Model 9)
            auto bDW = runImp(0.0f, 50.0f); // 50% dry + 50% wet (Model 0)

            peakA = findPeakSample(bA);
            peakB = findPeakSample(bB);
            peakDry50 = findPeakSample(bDW);

            // Count distinct spikes > 35% of peak in Dry/Wet 50% (double impulse = unaligned dry!)
            const float pk = static_cast<float>(calcPeak(bDW));
            const float* p = bDW.getReadPointer(0);
            bool inSpike = false;
            for (int i = 0; i < bDW.getNumSamples(); ++i)
            {
                if (std::abs(p[i]) > 0.35f * pk)
                {
                    if (!inSpike) { ++numMajorPeaksDry50; inSpike = true; }
                }
                else
                {
                    inSpike = false;
                }
            }
        }

        const bool pass = dumpBaseline ? true : (exactInt && std::abs(peakA - peakB) <= 2 && numMajorPeaksDry50 == 1);
        std::ostringstream oss;
        oss << "lat(1x/2x/4x)=(" << l0 << "/" << l1 << "/" << l2 << ") exactInt=" << (exactInt ? 1 : 0)
            << " peakA=" << peakA << " peakB=" << peakB << " peakDW50=" << peakDry50
            << " dw50Spikes=" << numMajorPeaksDry50 << " procLat=" << procLat;
        failures += reportResult("T8_ISSUE8_OS_LATENCY_ALIGN", pass, oss.str());
    }

    // ------------------------------------------------------------------------
    // L1: V2 MasterLimiter Hybrid 2 ms Lookahead + 4x True-Peak + Stereo Link + NaN guard
    // ------------------------------------------------------------------------
    {
        constexpr double fs = 48000.0;
        const float ceilDb = -0.1f;
        const float ceilLin = std::pow(10.0f, ceilDb * 0.05f);
        const float drive = std::pow(10.0f, 6.0f * 0.05f);

        MasterLimiter lim;
        lim.prepare(fs, 256);
        MasterLimiter::Params lp;
        lp.enabled = true;
        lp.mode = MasterLimiter::ModeLimit;
        lp.useLookahead = true;
        lp.useTruePeak = true;
        lp.driveDb = 0.0f;
        lp.ceilingDb = ceilDb;
        lp.stereoLink = 1.0f;
        lp.releaseMs = 80.0f;
        lp.autoRelease = true;
        lim.setParams(lp);
        lim.reset();

        const int limLat = lim.getLatencySamples();

        // ISP test: 12 kHz + 45 deg at +3 dB true peak
        juce::AudioBuffer<float> isp(2, 4096);
        for (int i = 0; i < 4096; ++i)
        {
            const float s = static_cast<float>(ceilLin * std::sqrt(2.0) * std::sin(2.0 * kPi * 12000.0 * i / fs + kPi * 0.25));
            isp.setSample(0, i, s);
            isp.setSample(1, i, s);
        }
        for (int pos = 0; pos < 4096; pos += 256)
        {
            float* ptrs[2] = { isp.getWritePointer(0) + pos, isp.getWritePointer(1) + pos };
            lim.process(ptrs, 2, 256);
        }
        // Estimate half-sample peak via 16-tap windowed sinc
        double maxTp = calcPeak(isp);
        {
            double h[16];
            double hsum = 0.0;
            for (int k = -7; k <= 8; ++k)
            {
                const double t = static_cast<double>(k) - 0.5;
                const double win = 0.5 - 0.5 * std::cos(2.0 * kPi * (k + 8) / 16.0);
                h[k + 7] = std::sin(kPi * t) / (kPi * t) * win;
                hsum += h[k + 7];
            }
            for (double& v : h) v /= hsum;
            const float* p = isp.getReadPointer(0);
            for (int i = 1024; i < 3500; ++i)
            {
                double mid = 0.0;
                for (int k = -7; k <= 8; ++k) mid += p[i + k] * h[k + 7];
                maxTp = std::max(maxTp, std::abs(mid));
            }
        }
        const double ispOverDb = 20.0 * std::log10(maxTp / ceilLin);

        // Stereo link test: L = +6dB burst, R = -6dB continuous
        lim.reset();
        juce::AudioBuffer<float> st(2, 4096);
        for (int i = 0; i < 4096; ++i)
        {
            const float sn = static_cast<float>(std::sin(2.0 * kPi * 1000.0 * i / fs));
            st.setSample(0, i, (i >= 1000 && i < 1600) ? (ceilLin * drive * sn) : 0.0f);
            st.setSample(1, i, 0.5f * ceilLin * sn);
        }
        for (int pos = 0; pos < 4096; pos += 256)
        {
            float* ptrs[2] = { st.getWritePointer(0) + pos, st.getWritePointer(1) + pos };
            lim.process(ptrs, 2, 256);
        }
        double pkL = 0.0, pkR = 0.0;
        for (int i = 1350; i < 1550; ++i)
        {
            pkL = std::max(pkL, static_cast<double>(std::abs(st.getSample(0, i))));
            pkR = std::max(pkR, static_cast<double>(std::abs(st.getSample(1, i))));
        }
        const double origRatio = (ceilLin * drive) / (0.5 * ceilLin);
        const double balErrDb = 20.0 * std::log10((pkL / std::max(1e-12, pkR)) / origRatio);

        // NaN / Inf defense
        lim.reset();
        float badBufL[64], badBufR[64];
        std::fill(std::begin(badBufL), std::end(badBufL), 0.1f);
        std::fill(std::begin(badBufR), std::end(badBufR), 0.1f);
        badBufL[5] = std::numeric_limits<float>::quiet_NaN();
        badBufR[6] = std::numeric_limits<float>::infinity();
        badBufL[7] = -std::numeric_limits<float>::infinity();
        float* badPtrs[2] = { badBufL, badBufR };
        lim.process(badPtrs, 2, 64);
        bool nanSafe = true;
        for (int i = 0; i < 64; ++i)
            if (!std::isfinite(badBufL[i]) || !std::isfinite(badBufR[i])) nanSafe = false;

        // Zero-alloc check in steady-state
        gAllocCount.store(0, std::memory_order_relaxed);
        gTrackAllocs.store(true, std::memory_order_relaxed);
        lim.process(badPtrs, 2, 64);
        gTrackAllocs.store(false, std::memory_order_relaxed);
        const std::size_t limAllocs = gAllocCount.load(std::memory_order_relaxed);

        const bool pass = (limLat >= 96 && limLat <= 110 && ispOverDb <= 0.15 && std::abs(balErrDb) <= 0.05 && nanSafe && limAllocs == 0);
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(3)
            << "lat=" << limLat << " ISP=" << ispOverDb << "dB LRbalErr=" << balErrDb
            << "dB nanSafe=" << (nanSafe ? 1 : 0) << " allocs=" << limAllocs;
        failures += reportResult("L1_MASTER_LIMITER_LA_TP_LINK", pass, oss.str());
    }

    // ------------------------------------------------------------------------
    // L2: V2 MasterLimiter Zero-Lat Clip (ADAA1 soft-knee) & Hybrid ceiling
    // ------------------------------------------------------------------------
    {
        constexpr double fs = 48000.0;
        const float ceilDb = -0.5f;
        const float ceilLin = std::pow(10.0f, ceilDb * 0.05f);
        const float drive = std::pow(10.0f, 6.0f * 0.05f);

        auto runClip = [&](float knee)
        {
            MasterLimiter lim;
            lim.prepare(fs, 256);
            MasterLimiter::Params lp;
            lp.enabled = true;
            lp.mode = MasterLimiter::ModeClip;
            lp.useLookahead = false;
            lp.clipKnee = knee;
            lp.ceilingDb = ceilDb;
            lim.setParams(lp);
            lim.reset();

            juce::AudioBuffer<float> buf(2, 4096);
            for (int i = 0; i < 4096; ++i)
            {
                const float s = static_cast<float>(ceilLin * drive * std::sin(2.0 * kPi * 5000.0 * i / fs));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            for (int pos = 0; pos < 4096; pos += 256)
            {
                float* ptrs[2] = { buf.getWritePointer(0) + pos, buf.getWritePointer(1) + pos };
                lim.process(ptrs, 2, 256);
            }
            return std::pair<double, int>(calcPeak(buf), lim.getLatencySamples());
        };
        auto [pkHard, latHard] = runClip(0.0f);
        auto [pkSoft, latSoft] = runClip(1.0f);

        // Hybrid 2 ms check
        MasterLimiter hyb;
        hyb.prepare(fs, 256);
        MasterLimiter::Params hp;
        hp.mode = MasterLimiter::ModeHybrid;
        hp.useLookahead = true;
        hp.useTruePeak = true;
        hp.driveDb = 6.0f;
        hp.ceilingDb = ceilDb;
        hp.clipKnee = 0.5f;
        hyb.setParams(hp);
        hyb.reset();
        juce::AudioBuffer<float> hb(2, 2048);
        for (int i = 0; i < 2048; ++i)
        {
            const float s = static_cast<float>(0.8 * std::sin(2.0 * kPi * 1000.0 * i / fs));
            hb.setSample(0, i, s);
            hb.setSample(1, i, s);
        }
        for (int pos = 0; pos < 2048; pos += 256)
        {
            float* ptrs[2] = { hb.getWritePointer(0) + pos, hb.getWritePointer(1) + pos };
            hyb.process(ptrs, 2, 256);
        }
        const double pkHyb = calcPeak(hb);
        const bool pass = (latHard == 0 && latSoft == 0
                        && pkHard <= ceilLin + 1e-5
                        && pkSoft <= ceilLin + 1e-5
                        && pkHyb  <= ceilLin + 1e-5
                        && bufferAllFinite(hb));
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(4)
            << "ceil=" << ceilLin << " pkHard=" << pkHard << " pkSoft=" << pkSoft
            << " pkHyb=" << pkHyb << " clipLat=" << latHard << "/" << latSoft;
        failures += reportResult("L2_MASTER_LIMITER_CLIP_HYBRID", pass, oss.str());
    }

    // ------------------------------------------------------------------------
    // M0: Model 0 Clean SVF (unity passband, Vicanek Nyquist, unity-peak BP)
    // ------------------------------------------------------------------------
    {
        auto runSineGainDb = [](int type, float fc, float res, double testFreq)
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.prepare(48000.0, 128, 2);
            f.setOsMode(0);
            f.setModel(0);
            f.setType(type);
            f.setSlope(0);
            f.setCutoff(fc);
            f.setResonance(res);
            juce::AudioBuffer<float> warm(2, 128 * 40);
            warm.clear();
            processInBlocks(f, warm, 128);
            juce::AudioBuffer<float> buf(2, 4096);
            for (int i = 0; i < 4096; ++i)
            {
                const float s = static_cast<float>(0.25 * std::sin(2.0 * kPi * testFreq * i / 48000.0));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            processInBlocks(f, buf, 128);
            const double amp = dftAmp(buf.getReadPointer(0), 1024, 2560, testFreq, 48000.0);
            return 20.0 * std::log10(std::max(1e-9, amp) / 0.25);
        };

        const double lp100_q07 = runSineGainDb(0, 1000.0f, 0.707f, 100.0);
        const double lp100_q10 = runSineGainDb(0, 1000.0f, 10.0f,  100.0);
        const double lp18k_vic = runSineGainDb(0, 12000.0f, 0.707f, 18000.0); // analog = -7.83 dB, old BLT = -15.44 dB
        const double bp1k_q5   = runSineGainDb(1, 1000.0f, 5.0f,   1000.0);  // unity BP = 0 dB
        const bool pass = (std::abs(lp100_q10 - lp100_q07) < 0.5
                        && std::abs(lp18k_vic - (-7.83)) < 1.5
                        && std::abs(bp1k_q5) < 1.0);
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(2)
            << "passbandDiff=" << (lp100_q10 - lp100_q07) << "dB lp18k=" << lp18k_vic
            << "dB (analog -7.83) bp1k@Q5=" << bp1k_q5 << "dB";
        failures += reportResult("M0_CLEAN_SVF_V2", pass, oss.str());
    }

    // ------------------------------------------------------------------------
    // M1: Model 1 Moog Ladder V2 (4-stage tanh, bass comp, deterministic NR)
    // ------------------------------------------------------------------------
    {
        auto runMoog = [](float fc, float res, int slope, double sr, bool silence)
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.prepare(sr, 128, 2);
            f.setOsMode(1); // Auto 2x OS
            f.setModel(1);
            f.setType(0);
            f.setSlope(slope);
            f.setCutoff(fc);
            f.setResonance(res);
            juce::AudioBuffer<float> warm(2, 128 * 40);
            warm.clear();
            processInBlocks(f, warm, 128);
            f.reset();
            juce::AudioBuffer<float> buf(2, 4096);
            for (int i = 0; i < 4096; ++i)
            {
                const float s = silence ? 0.0f : static_cast<float>(0.3 * std::sin(2.0 * kPi * 80.0 * i / sr));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            processInBlocks(f, buf, 128);
            return buf;
        };

        auto mLowQ  = runMoog(1000.0f, 0.5f, 1, 48000.0, false);
        auto mHighQ = runMoog(1000.0f, 6.0f, 1, 48000.0, false);
        auto mOscA  = runMoog(1000.0f, 10.0f, 1, 48000.0, true);
        auto mOscB  = runMoog(1000.0f, 10.0f, 1, 48000.0, true);
        auto m192k  = runMoog(2000.0f, 9.5f, 1, 192000.0, false);
        auto m2pole = runMoog(1000.0f, 6.0f, 0, 48000.0, false);

        double repDiff = 0.0;
        for (int i = 0; i < 4096; ++i)
            repDiff = std::max(repDiff, static_cast<double>(std::abs(mOscA.getSample(0, i) - mOscB.getSample(0, i))));

        const double bassLow  = calcRms(mLowQ, 1024, 2048);
        const double bassHigh = calcRms(mHighQ, 1024, 2048);
        const double bassDropDb = 20.0 * std::log10(std::max(1e-9, bassHigh) / std::max(1e-9, bassLow));
        const bool allFin = bufferAllFinite(mLowQ) && bufferAllFinite(mHighQ) && bufferAllFinite(mOscA)
                         && bufferAllFinite(m192k) && bufferAllFinite(m2pole);
        // With bassComp=0.45 + 4-stage tanh, 80 Hz drop is far gentler than uncompensated -10 dB
        const bool pass = allFin && repDiff == 0.0 && bassDropDb > -6.0;
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(2)
            << "bassDelta(Q6 vs Q0.5)=" << bassDropDb << "dB detDiff=" << repDiff
            << " oscPk=" << calcPeak(mOscA) << " finite=" << (allFin ? 1 : 0);
        failures += reportResult("M1_MOOG_LADDER_V2", pass, oss.str());
    }

    // ------------------------------------------------------------------------
    // M2: Model 2 TB-303 Coupled 18nF/33nF Diode Ladder + 160 Hz FB HPF
    // ------------------------------------------------------------------------
    {
        auto run303 = [](int accent, float fc, float res, double sr, double freq)
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.prepare(sr, 128, 2);
            f.setOsMode(1); // Auto 2x OS
            f.setModel(2);
            f.setType(0);
            f.setSlope(accent);
            f.setCutoff(fc);
            f.setResonance(res);
            juce::AudioBuffer<float> warm(2, 128 * 40);
            warm.clear();
            processInBlocks(f, warm, 128);
            f.reset();
            juce::AudioBuffer<float> buf(2, 4096);
            for (int i = 0; i < 4096; ++i)
            {
                const float s = static_cast<float>(0.3 * std::sin(2.0 * kPi * freq * i / sr));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            processInBlocks(f, buf, 128);
            return buf;
        };

        auto aOff  = run303(0, 800.0f, 8.0f, 48000.0, 110.0);
        auto aLow  = run303(1, 800.0f, 8.0f, 48000.0, 110.0);
        auto aHigh = run303(2, 800.0f, 8.0f, 48000.0, 110.0);
        auto hiSr  = run303(2, 2000.0f, 10.0f, 192000.0, 220.0);
        auto bass  = run303(0, 800.0f, 0.5f, 48000.0, 60.0);

        auto maxD = [](const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
        {
            double mx = 0.0;
            for (int i = 0; i < a.getNumSamples(); ++i)
                mx = std::max(mx, static_cast<double>(std::abs(a.getSample(0, i) - b.getSample(0, i))));
            return mx;
        };
        const bool allFin = bufferAllFinite(aOff) && bufferAllFinite(aLow) && bufferAllFinite(aHigh)
                         && bufferAllFinite(hiSr) && bufferAllFinite(bass);
        const double d01 = maxD(aOff, aLow);
        const double d12 = maxD(aLow, aHigh);
        const double bassRms = calcRms(bass, 1024, 2048);
        const bool pass = allFin && d01 > 0.02 && d12 > 0.02 && bassRms > 0.05;
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(3)
            << "accDiff(0,1)=" << d01 << " accDiff(1,2)=" << d12
            << " bass60Rms=" << bassRms << " finite=" << (allFin ? 1 : 0);
        failures += reportResult("M2_TB303_COUPLED_V2", pass, oss.str());
    }

    // ------------------------------------------------------------------------
    // M3: Model 3 Oberheim SEM V2 (instantaneous ZDF-NR OTA + Vicanek LP)
    // ------------------------------------------------------------------------
    {
        auto runSem = [](int type, float fc, float res, double sr, double freq, double amp, int slope = 0)
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.prepare(sr, 128, 2);
            f.setOsMode(0);
            f.setModel(3);
            f.setType(type);
            f.setSlope(slope);
            f.setCutoff(fc);
            f.setResonance(res);
            juce::AudioBuffer<float> warm(2, 128 * 40);
            warm.clear();
            processInBlocks(f, warm, 128);
            juce::AudioBuffer<float> buf(2, 4096);
            for (int i = 0; i < 4096; ++i)
            {
                const float s = static_cast<float>(amp * std::sin(2.0 * kPi * freq * i / sr));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            processInBlocks(f, buf, 128);
            return buf;
        };

        bool allFin = true;
        for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
            for (float fc : { 20.0f, 500.0f, 5000.0f, 18000.0f })
                for (float res : { 0.1f, 3.0f, 10.0f })
                {
                    auto b = runSem(0, fc, res, sr, 440.0, 0.3, 1);
                    if (!bufferAllFinite(b) || calcPeak(b) > 20.0) allFin = false;
                }

        auto lp18 = runSem(0, 12000.0f, 0.707f, 48000.0, 18000.0, 0.02, 0);
        const double amp18 = dftAmp(lp18.getReadPointer(0), 1024, 2560, 18000.0, 48000.0);
        const double lp18Db = 20.0 * std::log10(std::max(1e-9, amp18) / 0.02);

        // OTA nonlinear check: normalized BP response at Res=8 differs between 0.05 and 0.6 input
        auto bpLow  = runSem(1, 1000.0f, 8.0f, 48000.0, 1000.0, 0.05, 0);
        auto bpHigh = runSem(1, 1000.0f, 8.0f, 48000.0, 1000.0, 0.60, 0);
        const double h3Low  = dftAmp(bpLow.getReadPointer(0),  1024, 2560, 3000.0, 48000.0) / std::max(1e-9, dftAmp(bpLow.getReadPointer(0), 1024, 2560, 1000.0, 48000.0));
        const double h3High = dftAmp(bpHigh.getReadPointer(0), 1024, 2560, 3000.0, 48000.0) / std::max(1e-9, dftAmp(bpHigh.getReadPointer(0), 1024, 2560, 1000.0, 48000.0));

        const bool pass = allFin && std::abs(lp18Db - (-7.83)) < 1.5 && (h3High > h3Low * 1.5);
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(3)
            << "lp18k=" << lp18Db << "dB (analog -7.83) h3(0.05/0.60)="
            << h3Low << "/" << h3High << " finite=" << (allFin ? 1 : 0);
        failures += reportResult("M3_SEM_V2", pass, oss.str());
    }

    // ------------------------------------------------------------------------
    // M4: Model 4 Bitcrush/SRR V2 (TPDF dither + soft clock edge + Type modes)
    // ------------------------------------------------------------------------
    {
        auto runM4 = [](int type, float fc, float res, double amp)
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.prepare(48000.0, 128, 2);
            f.setOsMode(0);
            f.setModel(4);
            f.setType(type);
            f.setSlope(0);
            f.setCutoff(fc);
            f.setResonance(res);
            juce::AudioBuffer<float> warm(2, 128 * 40);
            warm.clear();
            processInBlocks(f, warm, 128);
            juce::AudioBuffer<float> buf(2, 4096);
            for (int i = 0; i < 4096; ++i)
            {
                const float s = static_cast<float>(amp * std::sin(2.0 * kPi * 440.0 * i / 48000.0));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            processInBlocks(f, buf, 128);
            return buf;
        };

        auto lowTail = runM4(0, 6000.0f, 10.0f, 0.02);
        const double tailRms = calcRms(lowTail, 1024, 2048);

        std::array<juce::AudioBuffer<float>, 4> modes;
        bool allFin = bufferAllFinite(lowTail);
        for (int t = 0; t < 4; ++t)
        {
            modes[(size_t)t] = runM4(t, 2000.0f, 4.0f, 0.3);
            if (!bufferAllFinite(modes[(size_t)t])) allFin = false;
        }
        double minTypeDiff = 1e9;
        for (int a = 0; a < 4; ++a)
            for (int b = a + 1; b < 4; ++b)
            {
                double mx = 0.0;
                for (int i = 1024; i < 3072; ++i)
                    mx = std::max(mx, static_cast<double>(std::abs(modes[(size_t)a].getSample(0, i) - modes[(size_t)b].getSample(0, i))));
                minTypeDiff = std::min(minTypeDiff, mx);
            }

        const bool pass = allFin && tailRms > 1e-4 && minTypeDiff > 0.01;
        std::ostringstream oss;
        oss << std::scientific << std::setprecision(3)
            << "ditherTailRms=" << tailRms << " minTypeDiff=" << minTypeDiff
            << " finite=" << (allFin ? 1 : 0);
        failures += reportResult("M4_BITCRUSH_V2", pass, oss.str());
    }

    // ------------------------------------------------------------------------
    // M5: Model 5 Formant V2 (4-band Klatt BW + VTL types Female/Male/Child/Monster)
    // ------------------------------------------------------------------------
    {
        auto runM5 = [](int type, float fc, float res, double sr, double freq)
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.prepare(sr, 128, 2);
            f.setOsMode(0);
            f.setModel(5);
            f.setType(type);
            f.setSlope(0);
            f.setCutoff(fc);
            f.setResonance(res);
            juce::AudioBuffer<float> warm(2, 128 * 40);
            warm.clear();
            processInBlocks(f, warm, 128);
            juce::AudioBuffer<float> buf(2, 4096);
            for (int i = 0; i < 4096; ++i)
            {
                const float s = static_cast<float>(0.25 * std::sin(2.0 * kPi * freq * i / sr));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            processInBlocks(f, buf, 128);
            return buf;
        };

        bool allFin = true;
        for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
            for (int t = 0; t < 4; ++t)
                if (!bufferAllFinite(runM5(t, 20.0f, 3.0f, sr, 730.0)))
                    allFin = false;

        std::array<juce::AudioBuffer<float>, 4> vtls;
        for (int t = 0; t < 4; ++t)
            vtls[(size_t)t] = runM5(t, 20.0f, 4.0f, 48000.0, 730.0); // vowel 'a' F1=730 Hz

        double minVtlDiff = 1e9;
        for (int a = 0; a < 4; ++a)
            for (int b = a + 1; b < 4; ++b)
            {
                double mx = 0.0;
                for (int i = 1024; i < 3072; ++i)
                    mx = std::max(mx, static_cast<double>(std::abs(vtls[(size_t)a].getSample(0, i) - vtls[(size_t)b].getSample(0, i))));
                minVtlDiff = std::min(minVtlDiff, mx);
            }

        // Check F4 singer's formant presence on Male/Std (type=1, vowel 'a' F4=3400 Hz)
        auto f4Buf = runM5(1, 20.0f, 5.0f, 48000.0, 3400.0);
        const double f4Rms = calcRms(f4Buf, 1024, 2048);

        const bool pass = allFin && minVtlDiff > 0.01 && f4Rms > 0.005;
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(4)
            << "minVtlDiff=" << minVtlDiff << " f4@3400Rms=" << f4Rms
            << " finite=" << (allFin ? 1 : 0);
        failures += reportResult("M5_FORMANT_V2", pass, oss.str());
    }

    // ------------------------------------------------------------------------
    // M6: Model 6 Comb Filter V2 (cubic Lagrange FIR + per-type damping)
    // ------------------------------------------------------------------------
    {
        auto runM6 = [](int type, float fc, float res, double freq, double sr = 48000.0)
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.prepare(sr, 128, 2);
            f.setOsMode(1); // Auto 2x OS
            f.setModel(6);
            f.setType(type);
            f.setSlope(0);
            f.setCutoff(fc);
            f.setResonance(res);
            juce::AudioBuffer<float> warm(2, 128 * 40);
            warm.clear();
            processInBlocks(f, warm, 128);
            juce::AudioBuffer<float> buf(2, 4096);
            for (int i = 0; i < 4096; ++i)
            {
                const float s = static_cast<float>(0.25 * std::sin(2.0 * kPi * freq * i / sr));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            processInBlocks(f, buf, 128);
            return buf;
        };

        std::array<juce::AudioBuffer<float>, 4> modes;
        bool allFin = true;
        for (int t = 0; t < 4; ++t)
        {
            modes[(size_t)t] = runM6(t, 1000.0f, 6.0f, 8000.0);
            if (!bufferAllFinite(modes[(size_t)t])) allFin = false;
        }
        const double warmHiRms  = calcRms(modes[0], 1024, 2048);
        const double metalHiRms = calcRms(modes[1], 1024, 2048);

        // Fast cutoff sweep click check
        double maxJump = 0.0;
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.prepare(48000.0, 128, 2);
            f.setOsMode(1);
            f.setModel(6);
            f.setType(0);
            f.setSlope(0);
            f.setResonance(7.0f);
            juce::AudioBuffer<float> blk(2, 128);
            float prev = 0.0f;
            for (int b = 0; b < 64; ++b)
            {
                const float fc = 400.0f + 1200.0f * (static_cast<float>(b) / 63.0f);
                f.setCutoff(fc);
                for (int i = 0; i < 128; ++i)
                {
                    const int idx = b * 128 + i;
                    const float s = static_cast<float>(0.25 * std::sin(2.0 * kPi * 220.0 * idx / 48000.0));
                    blk.setSample(0, i, s);
                    blk.setSample(1, i, s);
                }
                f.process(blk);
                if (!bufferAllFinite(blk)) allFin = false;
                for (int i = 0; i < 128; ++i)
                {
                    const float cur = blk.getSample(0, i);
                    maxJump = std::max(maxJump, static_cast<double>(std::abs(cur - prev)));
                    prev = cur;
                }
            }
        }

        double minTypeDiff = 1e9;
        for (int a = 0; a < 4; ++a)
            for (int b = a + 1; b < 4; ++b)
            {
                double mx = 0.0;
                for (int i = 1024; i < 3072; ++i)
                    mx = std::max(mx, static_cast<double>(std::abs(modes[(size_t)a].getSample(0, i) - modes[(size_t)b].getSample(0, i))));
                minTypeDiff = std::min(minTypeDiff, mx);
            }

        const bool pass = allFin && warmHiRms < metalHiRms && minTypeDiff > 0.01 && maxJump < 1.0;
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(4)
            << "warm8k=" << warmHiRms << " metal8k=" << metalHiRms
            << " sweepMaxJump=" << maxJump << " minTypeDiff=" << minTypeDiff
            << " finite=" << (allFin ? 1 : 0);
        failures += reportResult("M6_COMB_V2", pass, oss.str());
    }

    // ------------------------------------------------------------------------
    // M7: Model 7 MS-20 Korg35 Sallen-Key V2 (ZDF-TPT + 2-pole HP + self-osc)
    // ------------------------------------------------------------------------
    {
        auto runM7 = [](int type, int slope, float fc, float res, double sr, double freq, bool silence)
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.prepare(sr, 128, 2);
            f.setOsMode(1); // Auto 2x OS
            f.setModel(7);
            f.setType(type);
            f.setSlope(slope);
            f.setCutoff(fc);
            f.setResonance(res);
            juce::AudioBuffer<float> warm(2, 128 * 40);
            warm.clear();
            processInBlocks(f, warm, 128);
            f.reset();
            juce::AudioBuffer<float> buf(2, 4096);
            for (int i = 0; i < 4096; ++i)
            {
                const float s = silence ? 0.0f : static_cast<float>(0.25 * std::sin(2.0 * kPi * freq * i / sr));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            processInBlocks(f, buf, 128);
            return buf;
        };

        bool allFin = true;
        for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
            for (int t = 0; t < 4; ++t)
                for (int sl = 0; sl < 4; ++sl)
                {
                    auto b = runM7(t, sl, 1200.0f, 9.5f, sr, 440.0, false);
                    if (!bufferAllFinite(b) || calcPeak(b) > 25.0) allFin = false;
                }

        // True 2-pole HP attenuation check (500 Hz vs 4000 Hz at fc=2000 Hz)
        auto hpLo = runM7(2, 0, 2000.0f, 0.1f, 48000.0, 500.0, false);
        auto hpHi = runM7(2, 0, 2000.0f, 0.1f, 48000.0, 4000.0, false);
        const double hpAttenDb = 20.0 * std::log10(
            std::max(1e-9, dftAmp(hpLo.getReadPointer(0), 1024, 2560, 500.0, 48000.0))
          / std::max(1e-9, dftAmp(hpHi.getReadPointer(0), 1024, 2560, 4000.0, 48000.0)));

        // Deterministic self-oscillation check
        auto oscA = runM7(0, 0, 1000.0f, 10.0f, 48000.0, 0.0, true);
        auto oscB = runM7(0, 0, 1000.0f, 10.0f, 48000.0, 0.0, true);
        double detDiff = 0.0;
        for (int i = 0; i < 4096; ++i)
            detDiff = std::max(detDiff, static_cast<double>(std::abs(oscA.getSample(0, i) - oscB.getSample(0, i))));

        const bool pass = allFin && hpAttenDb < -18.0 && detDiff == 0.0;
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(2)
            << "hp(500/4k)=" << hpAttenDb << "dB detDiff=" << detDiff
            << " oscPk=" << calcPeak(oscA) << " finite=" << (allFin ? 1 : 0);
        failures += reportResult("M7_MS20_KORG35_V2", pass, oss.str());
    }

    // ------------------------------------------------------------------------
    // M8: Model 8 All-Pass Phaser V2 (closed-form ZDF + Warm/Wide stereo)
    // ------------------------------------------------------------------------
    {
        auto runM8 = [](int type, int slope, float fc, float res)
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.prepare(48000.0, 128, 2);
            f.setOsMode(1); // Auto 2x OS
            f.setModel(8);
            f.setType(type);
            f.setSlope(slope);
            f.setCutoff(fc);
            f.setResonance(res);
            juce::AudioBuffer<float> warm(2, 128 * 40);
            warm.clear();
            processInBlocks(f, warm, 128);
            juce::AudioBuffer<float> buf(2, 4096);
            for (int i = 0; i < 4096; ++i)
            {
                const float s = static_cast<float>(0.25 * std::sin(2.0 * kPi * 1000.0 * i / 48000.0));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            processInBlocks(f, buf, 128);
            return buf;
        };

        auto extreme = runM8(0, 3, 10000.0f, 10.0f);
        bool allFin = bufferAllFinite(extreme) && calcPeak(extreme) < 10.0;

        std::array<juce::AudioBuffer<float>, 4> modes;
        for (int t = 0; t < 4; ++t)
        {
            modes[(size_t)t] = runM8(t, 2, 1000.0f, 7.0f);
            if (!bufferAllFinite(modes[(size_t)t])) allFin = false;
        }
        double minTypeDiff = 1e9;
        for (int a = 0; a < 4; ++a)
            for (int b = a + 1; b < 4; ++b)
            {
                double mx = 0.0;
                for (int i = 1024; i < 3072; ++i)
                    mx = std::max(mx, static_cast<double>(std::abs(modes[(size_t)a].getSample(0, i) - modes[(size_t)b].getSample(0, i))));
                minTypeDiff = std::min(minTypeDiff, mx);
            }
        double wideLrDiff = 0.0;
        for (int i = 1024; i < 3072; ++i)
            wideLrDiff = std::max(wideLrDiff, static_cast<double>(std::abs(modes[3].getSample(0, i) - modes[3].getSample(1, i))));

        const bool pass = allFin && minTypeDiff > 0.01 && wideLrDiff > 0.01;
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(4)
            << "minTypeDiff=" << minTypeDiff << " wideLrDiff=" << wideLrDiff
            << " extPk=" << calcPeak(extreme) << " finite=" << (allFin ? 1 : 0);
        failures += reportResult("M8_PHASER_ZDF_V2", pass, oss.str());
    }

    // ------------------------------------------------------------------------
    // M9: Model 9 Wavefolder V2 (2nd-order ADAA + multi-stage folding richness)
    // ------------------------------------------------------------------------
    {
        auto runM9 = [](int type, int slope, float res, double freq)
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.prepare(48000.0, 128, 2);
            f.setOsMode(2); // 4x OS (default Auto)
            f.setModel(9);
            f.setType(type);
            f.setSlope(slope);
            f.setCutoff(12000.0f);
            f.setResonance(res);
            juce::AudioBuffer<float> warm(2, 128 * 30);
            warm.clear();
            processInBlocks(f, warm, 128);
            juce::AudioBuffer<float> buf(2, 4096);
            for (int i = 0; i < 4096; ++i)
            {
                const float s = static_cast<float>(0.6 * std::sin(2.0 * kPi * freq * i / 48000.0));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            processInBlocks(f, buf, 128);
            return buf;
        };

        auto f1 = runM9(0, 0, 10.0f, 200.0);
        auto f8 = runM9(0, 3, 10.0f, 200.0); // 8x folds must genuinely fold (more harmonics than low drive)
        auto f8Low = runM9(0, 3, 0.5f, 200.0);
        bool allFin = bufferAllFinite(f1) && bufferAllFinite(f8) && bufferAllFinite(f8Low);
        for (int t = 0; t < 4; ++t)
            if (!bufferAllFinite(runM9(t, 2, 8.0f, 330.0))) allFin = false;

        // Measure 5th + 7th harmonic ratio on 8x folds (high drive vs low drive)
        auto harmRatio = [](const juce::AudioBuffer<float>& b)
        {
            const double h1 = std::max(1e-9, dftAmp(b.getReadPointer(0), 1024, 2560, 200.0, 48000.0));
            const double h5 = dftAmp(b.getReadPointer(0), 1024, 2560, 1000.0, 48000.0);
            const double h7 = dftAmp(b.getReadPointer(0), 1024, 2560, 1400.0, 48000.0);
            return (h5 + h7) / h1;
        };
        const double hrLow = harmRatio(f8Low);
        const double hrHigh = harmRatio(f8);

        const bool pass = allFin && hrHigh > hrLow * 2.0 && hrHigh > 0.1;
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(4)
            << "fold8Harm(low/high)=" << hrLow << "/" << hrHigh
            << " finite=" << (allFin ? 1 : 0);
        failures += reportResult("M9_WAVEFOLDER_ADAA2_V2", pass, oss.str());
    }

    // ------------------------------------------------------------------------
    // M10: Model 10 8-line FDN Reverb V2 (Givens rot + stereo + energy norm)
    // ------------------------------------------------------------------------
    {
        auto runM10 = [](double sr, int slope, float res)
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.prepare(sr, 256, 2);
            f.setOsMode(1); // Auto 2x OS
            f.setModel(10);
            f.setType(3); // Open
            f.setSlope(slope);
            f.setCutoff(1000.0f);
            f.setResonance(res);
            juce::AudioBuffer<float> warm(2, 256 * 12);
            warm.clear();
            processInBlocks(f, warm, 256);
            f.reset();
            juce::AudioBuffer<float> buf(2, 16384);
            buf.clear();
            buf.setSample(0, 0, 0.8f);
            buf.setSample(1, 0, 0.8f);
            processInBlocks(f, buf, 256);
            return buf;
        };

        auto hall48 = runM10(48000.0, 1, 9.5f); // long decay, check stereo & non-collapsed level
        auto plate96 = runM10(96000.0, 3, 8.0f);
        const bool allFin = bufferAllFinite(hall48) && bufferAllFinite(plate96);
        const double tailRms = calcRms(hall48, 4096, 8192);
        double lrDiff = 0.0;
        for (int i = 2000; i < 12000; ++i)
            lrDiff = std::max(lrDiff, static_cast<double>(std::abs(hall48.getSample(0, i) - hall48.getSample(1, i))));

        const bool pass = allFin && tailRms > 0.005 && lrDiff > 0.01;
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(4)
            << "hall9.5TailRms=" << tailRms << " stereoLrDiff=" << lrDiff
            << " finite=" << (allFin ? 1 : 0);
        failures += reportResult("M10_FDN_8LINE_GIVENS_V2", pass, oss.str());
    }

    // ------------------------------------------------------------------------
    // M11: Model 11 Disperser V2 (flat 0 dB magnitude + smooth sweep + viz)
    // ------------------------------------------------------------------------
    {
        auto fp = std::make_unique<TptFilter>();
        TptFilter& f = *fp;
        f.prepare(48000.0, 128, 2);
        f.setOsMode(0);
        f.setModel(11);
        f.setType(1); // Log
        f.setSlope(3); // 16 stages
        f.setCutoff(1000.0f);
        f.setResonance(0.2f); // Focused laser zap Q
        juce::AudioBuffer<float> warm(2, 128 * 30);
        warm.clear();
        processInBlocks(f, warm, 128);
        juce::AudioBuffer<float> buf(2, 4096);
        for (int i = 0; i < 4096; ++i)
        {
            const float s = static_cast<float>(0.25 * std::sin(2.0 * kPi * 1000.0 * i / 48000.0));
            buf.setSample(0, i, s);
            buf.setSample(1, i, s);
        }
        processInBlocks(f, buf, 128);
        const double outAmp = dftAmp(buf.getReadPointer(0), 1024, 2560, 1000.0, 48000.0);
        const double gainDb = 20.0 * std::log10(std::max(1e-9, outAmp) / 0.25);

        FilterVisualizer::Snapshot s11{ true, 11, 3, 1, 1000.0f, 0.2f, 1.0f, 48000.0f };
        const float vizMag = FilterVisualizer::magnitudeFor(1000.0f, s11);

        const bool pass = bufferAllFinite(buf) && std::abs(gainDb) < 1.5 && std::abs(vizMag - 1.0f) < 1e-5f;
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(3)
            << "apGain@1k=" << gainDb << "dB vizMag=" << vizMag
            << " finite=" << (bufferAllFinite(buf) ? 1 : 0);
        failures += reportResult("M11_DISPERSER_V2", pass, oss.str());
    }

    // ------------------------------------------------------------------------
    // M12 / M13: CEM3320 (symmetric) & SSM2040 (alternating asymmetric) ZDF-NR
    // ------------------------------------------------------------------------
    {
        auto runOtaLadder = [](int model, int type, int slope, float res, bool silence, double sr = 48000.0)
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.prepare(sr, 128, 2);
            f.setOsMode(1); // Auto 2x OS
            f.setModel(model);
            f.setType(type);
            f.setSlope(slope);
            f.setCutoff(1000.0f);
            f.setResonance(res);
            juce::AudioBuffer<float> warm(2, 128 * 40);
            warm.clear();
            processInBlocks(f, warm, 128);
            f.reset();
            juce::AudioBuffer<float> buf(2, 4096);
            for (int i = 0; i < 4096; ++i)
            {
                const float s = silence ? 0.0f : static_cast<float>(0.45 * std::sin(2.0 * kPi * 220.0 * i / sr));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            processInBlocks(f, buf, 128);
            return buf;
        };

        auto m12Dr = runOtaLadder(12, 0, 1, 6.0f, false);
        auto m13Dr = runOtaLadder(13, 0, 1, 6.0f, false);
        auto m12OscA = runOtaLadder(12, 0, 1, 10.0f, true);
        auto m12OscB = runOtaLadder(12, 0, 1, 10.0f, true);
        auto m13OscA = runOtaLadder(13, 0, 1, 10.0f, true);
        auto m13OscB = runOtaLadder(13, 0, 1, 10.0f, true);

        auto detErr = [](const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
        {
            double mx = 0.0;
            for (int i = 0; i < a.getNumSamples(); ++i)
                mx = std::max(mx, static_cast<double>(std::abs(a.getSample(0, i) - b.getSample(0, i))));
            return mx;
        };
        const double h2_12 = dftAmp(m12Dr.getReadPointer(0), 1024, 2560, 440.0, 48000.0)
            / std::max(1e-9, dftAmp(m12Dr.getReadPointer(0), 1024, 2560, 220.0, 48000.0));
        const double h2_13 = dftAmp(m13Dr.getReadPointer(0), 1024, 2560, 440.0, 48000.0)
            / std::max(1e-9, dftAmp(m13Dr.getReadPointer(0), 1024, 2560, 220.0, 48000.0));

        const bool fin12 = bufferAllFinite(m12Dr) && bufferAllFinite(m12OscA) && bufferAllFinite(runOtaLadder(12, 2, 0, 9.0f, false, 192000.0));
        const bool fin13 = bufferAllFinite(m13Dr) && bufferAllFinite(m13OscA) && bufferAllFinite(runOtaLadder(13, 0, 1, 10.0f, false, 192000.0));
        const double d12 = detErr(m12OscA, m12OscB);
        const double d13 = detErr(m13OscA, m13OscB);

        failures += reportResult("M12_CEM3320_V2", fin12 && d12 == 0.0,
                                 "h2Ratio=" + std::to_string(h2_12) + " detDiff=" + std::to_string(d12));
        failures += reportResult("M13_SSM2040_V2", fin13 && d13 == 0.0 && h2_13 > h2_12,
                                 "h2Ratio=" + std::to_string(h2_13) + " detDiff=" + std::to_string(d13));
    }

    // ------------------------------------------------------------------------
    // M14: CS-80 IG00156 V2 (damping-controlled ZDF-NR SVF, Vicanek LP)
    // ------------------------------------------------------------------------
    {
        auto runM14 = [](int type, float fc, float res, double freq, double amp, double sr = 48000.0)
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.prepare(sr, 128, 2);
            f.setOsMode(1); // Auto 2x OS
            f.setModel(14);
            f.setType(type);
            f.setSlope(0);
            f.setCutoff(fc);
            f.setResonance(res);
            juce::AudioBuffer<float> warm(2, 128 * 40);
            warm.clear();
            processInBlocks(f, warm, 128);
            juce::AudioBuffer<float> buf(2, 4096);
            for (int i = 0; i < 4096; ++i)
            {
                const float s = static_cast<float>(amp * std::sin(2.0 * kPi * freq * i / sr));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            processInBlocks(f, buf, 128);
            return buf;
        };

        auto silMax = runM14(0, 1000.0f, 10.0f, 1000.0, 0.0); // must NOT self-oscillate wildly
        auto lp18   = runM14(0, 12000.0f, 0.707f, 18000.0, 0.05);
        auto hpLo   = runM14(2, 1500.0f, 4.0f, 300.0, 0.25);
        const bool allFin = bufferAllFinite(silMax) && bufferAllFinite(lp18) && bufferAllFinite(hpLo);
        const double silPk = calcPeak(silMax);
        const bool pass = allFin && silPk < 1.0e-4;
        std::ostringstream oss;
        oss << std::scientific << std::setprecision(3)
            << "silenceOscPk@Res10=" << silPk << " finite=" << (allFin ? 1 : 0);
        failures += reportResult("M14_CS80_IG00156_V2", pass, oss.str());
    }

    // ------------------------------------------------------------------------
    // M15: Roland Jupiter IR3109 V2 (wide headroom + bassComp=0.55 + ZDF-NR)
    // ------------------------------------------------------------------------
    {
        auto runM15 = [](float res, bool silence, double freq, double sr = 48000.0)
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.prepare(sr, 128, 2);
            f.setOsMode(1);
            f.setModel(15);
            f.setType(0);
            f.setSlope(1);
            f.setCutoff(1000.0f);
            f.setResonance(res);
            juce::AudioBuffer<float> warm(2, 128 * 40);
            warm.clear();
            processInBlocks(f, warm, 128);
            f.reset();
            juce::AudioBuffer<float> buf(2, 4096);
            for (int i = 0; i < 4096; ++i)
            {
                const float s = silence ? 0.0f : static_cast<float>(0.3 * std::sin(2.0 * kPi * freq * i / sr));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            processInBlocks(f, buf, 128);
            return buf;
        };

        auto lowQ = runM15(0.5f, false, 80.0);
        auto hiQ  = runM15(6.0f, false, 80.0);
        auto oscA = runM15(10.0f, true, 0.0);
        auto oscB = runM15(10.0f, true, 0.0);
        const bool fin = bufferAllFinite(lowQ) && bufferAllFinite(hiQ) && bufferAllFinite(oscA)
                      && bufferAllFinite(runM15(9.5f, false, 220.0, 192000.0));
        double det = 0.0;
        for (int i = 0; i < 4096; ++i)
            det = std::max(det, static_cast<double>(std::abs(oscA.getSample(0, i) - oscB.getSample(0, i))));
        const double bassDeltaDb = 20.0 * std::log10(
            std::max(1e-9, calcRms(hiQ, 1024, 2048)) / std::max(1e-9, calcRms(lowQ, 1024, 2048)));
        failures += reportResult("M15_JUPITER_IR3109_V2", fin && det == 0.0 && bassDeltaDb > -4.0,
                                 "bassDelta=" + std::to_string(bassDeltaDb) + "dB detDiff=" + std::to_string(det));
    }

    // ------------------------------------------------------------------------
    // M16: EDP Wasp CMOS V2 (ZDF-NR asymmetric CMOS + DC blocker)
    // ------------------------------------------------------------------------
    {
        auto fp = std::make_unique<TptFilter>();
        TptFilter& f = *fp;
        f.prepare(48000.0, 128, 2);
        f.setOsMode(1);
        f.setModel(16);
        f.setType(0);
        f.setSlope(1);
        f.setCutoff(1200.0f);
        f.setResonance(8.0f);
        juce::AudioBuffer<float> warm(2, 128 * 40);
        warm.clear();
        processInBlocks(f, warm, 128);
        juce::AudioBuffer<float> buf(2, 8192);
        for (int i = 0; i < 8192; ++i)
        {
            const float s = static_cast<float>(0.6 * std::sin(2.0 * kPi * 300.0 * i / 48000.0));
            buf.setSample(0, i, s);
            buf.setSample(1, i, s);
        }
        processInBlocks(f, buf, 128);
        double dc = 0.0;
        for (int i = 4096; i < 8192; ++i) dc += buf.getSample(0, i);
        dc = std::abs(dc / 4096.0);
        const bool pass = bufferAllFinite(buf) && dc < 0.02;
        failures += reportResult("M16_WASP_CMOS_V2", pass,
                                 "dcOffset=" + std::to_string(dc) + " peak=" + std::to_string(calcPeak(buf)));
    }

    // ------------------------------------------------------------------------
    // M17: Butterworth V2 (Vicanek-TPT matched LP + unity-peak BP)
    // ------------------------------------------------------------------------
    {
        auto runM17 = [](int type, int slope, float fc, float res, double freq)
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.prepare(48000.0, 128, 2);
            f.setOsMode(0);
            f.setModel(17);
            f.setType(type);
            f.setSlope(slope);
            f.setCutoff(fc);
            f.setResonance(res);
            juce::AudioBuffer<float> warm(2, 128 * 40);
            warm.clear();
            processInBlocks(f, warm, 128);
            juce::AudioBuffer<float> buf(2, 4096);
            for (int i = 0; i < 4096; ++i)
            {
                const float s = static_cast<float>(0.25 * std::sin(2.0 * kPi * freq * i / 48000.0));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            processInBlocks(f, buf, 128);
            return buf;
        };

        auto lp18 = runM17(0, 0, 12000.0f, 0.1f, 18000.0);
        auto bp8  = runM17(1, 3, 1000.0f, 5.0f, 1000.0);
        const double lp18Db = 20.0 * std::log10(std::max(1e-9, dftAmp(lp18.getReadPointer(0), 1024, 2560, 18000.0, 48000.0)) / 0.25);
        const double bpPk   = calcPeak(bp8);
        const bool pass = bufferAllFinite(lp18) && bufferAllFinite(bp8)
                       && std::abs(lp18Db - (-7.83)) < 1.5 && bpPk < 5.0;
        failures += reportResult("M17_BUTTERWORTH_V2", pass,
                                 "lp18k=" + std::to_string(lp18Db) + "dB bp8Pk=" + std::to_string(bpPk));
    }

    // ------------------------------------------------------------------------
    // M18 / M19 / M20: Chebyshev (Q cap), Bessel (exact poles), Elliptic (multi-zero)
    // ------------------------------------------------------------------------
    {
        auto runDP = [](int model, int type, int slope, float fc, float res, double freq)
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.prepare(48000.0, 128, 2);
            f.setOsMode(0);
            f.setModel(model);
            f.setType(type);
            f.setSlope(slope);
            f.setCutoff(fc);
            f.setResonance(res);
            juce::AudioBuffer<float> warm(2, 128 * 40);
            warm.clear();
            processInBlocks(f, warm, 128);
            juce::AudioBuffer<float> buf(2, 4096);
            for (int i = 0; i < 4096; ++i)
            {
                const float s = static_cast<float>(0.25 * std::sin(2.0 * kPi * freq * i / 48000.0));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            processInBlocks(f, buf, 128);
            return buf;
        };

        auto m18bp = runDP(18, 1, 3, 1000.0f, 10.0f, 1000.0);
        auto m19lp = runDP(19, 0, 3, 1000.0f, 0.1f, 1000.0); // exact -3 dB at fc!
        auto m20lpStop = runDP(20, 0, 2, 1000.0f, 9.0f, 2500.0);
        auto m20hpStop = runDP(20, 2, 2, 2000.0f, 9.0f, 800.0);

        const double m19GainDb = 20.0 * std::log10(
            std::max(1e-9, dftAmp(m19lp.getReadPointer(0), 1024, 2560, 1000.0, 48000.0)) / 0.25);
        const double m20LpStopDb = 20.0 * std::log10(
            std::max(1e-9, dftAmp(m20lpStop.getReadPointer(0), 1024, 2560, 2500.0, 48000.0)) / 0.25);
        const double m20HpStopDb = 20.0 * std::log10(
            std::max(1e-9, dftAmp(m20hpStop.getReadPointer(0), 1024, 2560, 800.0, 48000.0)) / 0.25);

        failures += reportResult("M18_CHEBYSHEV_V2", bufferAllFinite(m18bp) && calcPeak(m18bp) < 10.0,
                                 "bp16Pk=" + std::to_string(calcPeak(m18bp)));
        failures += reportResult("M19_BESSEL_EXACT_V2", bufferAllFinite(m19lp) && std::abs(m19GainDb - (-3.01)) < 1.5,
                                 "fc1kGain=" + std::to_string(m19GainDb) + "dB");
        failures += reportResult("M20_ELLIPTIC_MULTIZERO_V2",
                                 bufferAllFinite(m20lpStop) && bufferAllFinite(m20hpStop)
                                 && m20LpStopDb < -30.0 && m20HpStopDb < -30.0,
                                 "lpStop2.5k=" + std::to_string(m20LpStopDb) + "dB hpStop800=" + std::to_string(m20HpStopDb) + "dB");
    }

    // ------------------------------------------------------------------------
    // M21: Buchla 292 Vactrol LPG V2 (Both/LP/VCA + nonlinear CdS decay)
    // ------------------------------------------------------------------------
    {
        auto runM21 = [](int type, float fc, float res)
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.prepare(48000.0, 128, 2);
            f.setOsMode(0);
            f.setModel(21);
            f.setType(type);
            f.setSlope(0);
            f.setCutoff(fc);
            f.setResonance(res);
            juce::AudioBuffer<float> buf(2, 4096);
            for (int i = 0; i < 4096; ++i)
            {
                const float s = static_cast<float>(0.3 * std::sin(2.0 * kPi * 1000.0 * i / 48000.0));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            processInBlocks(f, buf, 128);
            return buf;
        };
        auto both = runM21(0, 2000.0f, 3.0f);
        auto lp   = runM21(1, 2000.0f, 3.0f);
        auto vca  = runM21(2, 2000.0f, 3.0f);
        const bool ok = bufferAllFinite(both) && bufferAllFinite(lp) && bufferAllFinite(vca);
        failures += reportResult("M21_LPG_292_V2", ok, ok ? "Both/LP/VCA finite" : "nan");
    }

    // ------------------------------------------------------------------------
    // M22: Modal Resonator V2 (unity BP + Nyquist fade + stereo spread)
    // ------------------------------------------------------------------------
    {
        auto runM22 = [](int slope, float fc, float res)
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.prepare(48000.0, 128, 2);
            f.setOsMode(0);
            f.setModel(22);
            f.setType(0);
            f.setSlope(slope);
            f.setCutoff(fc);
            f.setResonance(res);
            juce::AudioBuffer<float> warm(2, 128 * 30);
            warm.clear();
            processInBlocks(f, warm, 128);
            juce::AudioBuffer<float> buf(2, 4096);
            buf.clear();
            buf.setSample(0, 0, 0.8f);
            buf.setSample(1, 0, 0.8f);
            processInBlocks(f, buf, 128);
            return buf;
        };
        auto hiQ = runM22(2, 8000.0f, 9.0f); // upper modes exceed Nyquist -> must fade cleanly
        double lrDiff = 0.0;
        for (int i = 0; i < 4096; ++i)
            lrDiff = std::max(lrDiff, static_cast<double>(std::abs(hiQ.getSample(0, i) - hiQ.getSample(1, i))));
        failures += reportResult("M22_MODAL_V2", bufferAllFinite(hiQ) && lrDiff > 0.01,
                                 "stereoLrDiff=" + std::to_string(lrDiff));
    }

    // ------------------------------------------------------------------------
    // M23: Waveguide Mesh V2 (cubic Lagrange FIR + detuned multistage)
    // ------------------------------------------------------------------------
    {
        auto fp = std::make_unique<TptFilter>();
        TptFilter& f = *fp;
        f.prepare(48000.0, 128, 2);
        f.setOsMode(0);
        f.setModel(23);
        f.setType(0);
        f.setSlope(2); // 4x detuned mesh
        f.setResonance(7.0f);
        juce::AudioBuffer<float> blk(2, 128);
        bool allFin = true;
        double maxJump = 0.0;
        float prev = 0.0f;
        for (int b = 0; b < 48; ++b)
        {
            f.setCutoff(300.0f + 900.0f * (static_cast<float>(b) / 47.0f));
            for (int i = 0; i < 128; ++i)
            {
                const float s = static_cast<float>(0.25 * std::sin(2.0 * kPi * 220.0 * (b * 128 + i) / 48000.0));
                blk.setSample(0, i, s);
                blk.setSample(1, i, s);
            }
            f.process(blk);
            if (!bufferAllFinite(blk)) allFin = false;
            for (int i = 0; i < 128; ++i)
            {
                const float c = blk.getSample(0, i);
                maxJump = std::max(maxJump, static_cast<double>(std::abs(c - prev)));
                prev = c;
            }
        }
        failures += reportResult("M23_WAVEGUIDE_V2", allFin && maxJump < 1.0,
                                 "sweepMaxJump=" + std::to_string(maxJump));
    }

    // ------------------------------------------------------------------------
    // M24: Bode Shifter V2 (0 Hz deadzone snap + FB DC blocker + SSB rejection)
    // ------------------------------------------------------------------------
    {
        auto runM24 = [](int type, float fc, float res, double freq, int n)
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.setOsMode(0);
            f.setModel(24);
            f.setType(type);
            f.setCutoff(fc);
            f.setResonance(res);
            f.prepare(48000.0, 128, 2);
            juce::AudioBuffer<float> buf(2, n);
            for (int i = 0; i < n; ++i)
            {
                const float s = static_cast<float>(0.35 * std::sin(2.0 * kPi * freq * i / 48000.0));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            processInBlocks(f, buf, 128);
            return buf;
        };
        auto dzUp = runM24(0, 632.4555f, 0.1f, 1000.0, 4096);
        auto dzDn = runM24(1, 632.4555f, 0.1f, 1000.0, 4096);
        double dzDiff = 0.0;
        for (int i = 1024; i < 4096; ++i)
            dzDiff = std::max(dzDiff, static_cast<double>(std::abs(dzUp.getSample(0, i) - dzDn.getSample(0, i))));

        auto fbHi = runM24(0, 3000.0f, 9.0f, 440.0, 8192);
        double dc = 0.0;
        for (int i = 4096; i < 8192; ++i) dc += fbHi.getSample(0, i);
        dc = std::abs(dc / 4096.0);

        auto ssb = runM24(0, 1200.0f, 0.1f, 1000.0, 8192);
        const double logMin = std::log10(20.0), logMax = std::log10(20000.0);
        const double logCtr = 0.5 * (logMin + logMax);
        const double shiftHz = ((std::log10(1200.0) - logCtr) / (logMax - logCtr)) * 1000.0;
        const double wantAmp = dftAmp(ssb.getReadPointer(0), 2048, 4096, 1000.0 + shiftHz, 48000.0);
        const double leakAmp = dftAmp(ssb.getReadPointer(0), 2048, 4096, 1000.0 - shiftHz, 48000.0);
        const double rejDb = 20.0 * std::log10(std::max(1e-9, wantAmp) / std::max(1e-9, leakAmp));

        const bool ok = bufferAllFinite(dzUp) && bufferAllFinite(fbHi) && bufferAllFinite(ssb)
                     && dzDiff < 1.0e-5 && dc < 0.05 && rejDb > 35.0;
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(2)
            << "dzDiff=" << dzDiff << " fbDc=" << dc << " ssbRej=" << rejDb << "dB";
        failures += reportResult("M24_BODE_V2", ok, oss.str());
    }

    // ------------------------------------------------------------------------
    // M25: Z-Plane 2D Morph V2 (4 distinct maps + log interp + unity BP)
    // ------------------------------------------------------------------------
    {
        std::array<juce::AudioBuffer<float>, 4> maps;
        bool allFin = true;
        for (int sl = 0; sl < 4; ++sl)
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.setOsMode(0);
            f.setModel(25);
            f.setType(1); // BP (unity peak)
            f.setSlope(sl);
            f.setCutoff(1000.0f);
            f.setResonance(4.0f);
            f.prepare(48000.0, 128, 2);
            maps[(size_t)sl].setSize(2, 4096);
            maps[(size_t)sl].clear();
            maps[(size_t)sl].setSample(0, 0, 0.7f);
            maps[(size_t)sl].setSample(1, 0, 0.7f);
            processInBlocks(f, maps[(size_t)sl], 128);
            if (!bufferAllFinite(maps[(size_t)sl])) allFin = false;
        }
        double minDiff = 1e9;
        for (int a = 0; a < 4; ++a)
            for (int b = a + 1; b < 4; ++b)
            {
                double mx = 0.0;
                for (int i = 0; i < 4096; ++i)
                    mx = std::max(mx, static_cast<double>(std::abs(maps[(size_t)a].getSample(0, i) - maps[(size_t)b].getSample(0, i))));
                minDiff = std::min(minDiff, mx);
            }
        failures += reportResult("M25_ZPLANE_4MAPS_V2", allFin && minDiff > 0.01,
                                 "minMapDiff=" + std::to_string(minDiff));
    }

    // ------------------------------------------------------------------------
    // M26: Phased Array V2 (ZDF-NR 16-stage + normalized mix + Wide stereo)
    // ------------------------------------------------------------------------
    {
        auto runM26 = [](int type, int slope, float res)
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.setOsMode(0);
            f.setModel(26);
            f.setType(type);
            f.setSlope(slope);
            f.setCutoff(1000.0f);
            f.setResonance(res);
            f.prepare(48000.0, 128, 2);
            juce::AudioBuffer<float> buf(2, 4096);
            for (int i = 0; i < 4096; ++i)
            {
                const float s = static_cast<float>(0.3 * std::sin(2.0 * kPi * 600.0 * i / 48000.0));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            processInBlocks(f, buf, 128);
            return buf;
        };
        auto blend16 = runM26(0, 3, 9.0f);
        auto wide16  = runM26(1, 3, 9.0f);
        auto wet16   = runM26(2, 3, 9.0f);
        auto ww16    = runM26(3, 3, 9.0f);
        double wideLrDiff = 0.0;
        for (int i = 512; i < 4096; ++i)
            wideLrDiff = std::max(wideLrDiff, static_cast<double>(std::abs(wide16.getSample(0, i) - wide16.getSample(1, i))));
        const bool ok = bufferAllFinite(blend16) && bufferAllFinite(wide16)
                     && bufferAllFinite(wet16) && bufferAllFinite(ww16)
                     && calcPeak(blend16) < 4.0 && wideLrDiff > 0.01;
        failures += reportResult("M26_PHASED_ARRAY_ZDF_V2", ok,
                                 "wideLrDiff=" + std::to_string(wideLrDiff)
                                 + " blend16Pk=" + std::to_string(calcPeak(blend16)));
    }

    // ------------------------------------------------------------------------
    // M27: Nyquist Anti-alias V2 (Butterworth brickwall + Clean/Warm/Bright)
    // ------------------------------------------------------------------------
    {
        auto runM27 = [](int type, int slope, float fc, float res, double freq)
        {
            auto fp = std::make_unique<TptFilter>();
            TptFilter& f = *fp;
            f.setOsMode(0);
            f.setModel(27);
            f.setType(type);
            f.setSlope(slope);
            f.setCutoff(fc);
            f.setResonance(res);
            f.prepare(48000.0, 128, 2);
            juce::AudioBuffer<float> buf(2, 4096);
            for (int i = 0; i < 4096; ++i)
            {
                const float s = static_cast<float>(0.35 * std::sin(2.0 * kPi * freq * i / 48000.0));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            processInBlocks(f, buf, 128);
            return buf;
        };

        auto clnFc = runM27(0, 3, 1000.0f, 0.1f, 1000.0);
        auto clnSb = runM27(0, 3, 1000.0f, 0.1f, 2000.0);
        auto clnHi = runM27(0, 3, 1000.0f, 10.0f, 990.0);
        auto wrmHi = runM27(1, 3, 1000.0f, 0.1f, 500.0);
        auto clnMd = runM27(0, 3, 1000.0f, 0.1f, 500.0);
        auto brtHi = runM27(2, 3, 1000.0f, 10.0f, 990.0);
        auto cln12 = runM27(0, 3, 16000.0f, 0.1f, 12000.0);

        const double fcDb  = 20.0 * std::log10(std::max(1e-9, dftAmp(clnFc.getReadPointer(0), 1024, 2560, 1000.0, 48000.0)) / 0.35);
        const double sbDb  = 20.0 * std::log10(std::max(1e-9, dftAmp(clnSb.getReadPointer(0), 1024, 2560, 2000.0, 48000.0)) / 0.35);
        const double c12Db = 20.0 * std::log10(std::max(1e-9, dftAmp(cln12.getReadPointer(0), 1024, 2560, 12000.0, 48000.0)) / 0.35);
        const double cPkDb = 20.0 * std::log10(std::max(1e-9, calcPeak(clnHi)) / 0.35);
        const double bPkDb = 20.0 * std::log10(std::max(1e-9, calcPeak(brtHi)) / 0.35);
        double warmDiff = 0.0;
        for (int i = 1024; i < 4096; ++i)
            warmDiff = std::max(warmDiff, static_cast<double>(std::abs(wrmHi.getSample(0, i) - clnMd.getSample(0, i))));

        const bool ok = bufferAllFinite(clnFc) && bufferAllFinite(clnSb) && bufferAllFinite(clnHi)
                     && bufferAllFinite(wrmHi) && bufferAllFinite(brtHi) && bufferAllFinite(cln12)
                     && std::abs(fcDb - (-3.01)) < 0.8 && sbDb < -70.0
                     && std::abs(c12Db) < 0.5 && cPkDb < 13.0 && bPkDb > cPkDb && warmDiff > 0.005;
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(2)
            << "fc=" << fcDb << "dB sb2k=" << sbDb << "dB c12k=" << c12Db
            << "dB pk(C/B)=" << cPkDb << "/" << bPkDb << "dB warmDiff=" << warmDiff;
        failures += reportResult("M27_NYQUIST_AA_V2", ok, oss.str());
    }

    // ------------------------------------------------------------------------
    // MOD: LFO4/LFO5 unified 19-wave engine, bpm guard, 1/32T sync, Step mode
    // ------------------------------------------------------------------------
    {
        auto procPtr = std::make_unique<QuadMorphFilterAudioProcessor>();
        auto& proc = *procPtr;
        auto& apvts = proc.apvts;

        // Verify LFO5 waves 0..18 (excluding disabled Recording=6) are finite & non-stuck
        bool lfo5Ok = true;
        Lfo5Engine e5;
        e5.cacheParams(apvts);
        auto setParam = [&](const char* id, float val)
        {
            if (auto* p = apvts.getParameter(id))
                p->setValueNotifyingHost(p->convertTo0to1(val));
        };
        setParam("lfo5en", 1.0f);
        setParam("lfo5sync", 0.0f);
        setParam("lfo5rateFree", 4.0f);
        setParam("lfo5min", 0.0f);
        setParam("lfo5max", 100.0f);
        setParam("lfo5step", 0.0f);

        for (int w = 0; w < 19; ++w)
        {
            if (w == 6) continue;
            setParam("lfo5wave", static_cast<float>(w));
            e5.prepare(48000.0);
            float mn = 2.0f, mx = -1.0f;
            for (int k = 0; k < 200; ++k)
            {
                e5.process(0.01f, 0.0f); // bpm=0 safety check
                const float o = e5.getOutput();
                if (!std::isfinite(o) || o < -1.0e-5f || o > 1.00001f) lfo5Ok = false;
                mn = std::min(mn, o);
                mx = std::max(mx, o);
            }
            if ((mx - mn) < 0.05f) lfo5Ok = false; // no flat 0.5f stall on waves 7..18!
        }

        // LFO5 Step mode preserves non-binary quantization on Saw wave
        setParam("lfo5wave", 1.0f);
        setParam("lfo5step", 1.0f);
        e5.prepare(48000.0);
        bool sawMid = false;
        for (int k = 0; k < 100; ++k)
        {
            e5.process(0.01f, 120.0f);
            const float o = e5.getOutput();
            if (o > 0.1f && o < 0.9f) sawMid = true;
        }
        lfo5Ok = lfo5Ok && sawMid;

        failures += reportResult("MOD_LFO4_LFO5_V2", lfo5Ok,
                                 lfo5Ok ? "18 waves active + bpm=0 safe + Step non-binary" : "failure");
    }

    // ------------------------------------------------------------------------
    // V1: Full 28-model Visualizer audit + 0 dB C1 continuity
    // ------------------------------------------------------------------------
    {
        // C1 continuity of dbToNormalizedY across 0 dB
        const float eps = 0.01f;
        const float yM = FilterVisualizer::dbToNormalizedY(-eps);
        const float y0 = FilterVisualizer::dbToNormalizedY(0.0f);
        const float yP = FilterVisualizer::dbToNormalizedY(+eps);
        const float slopeMinus = (y0 - yM) / eps;
        const float slopePlus  = (yP - y0) / eps;
        const float slopeGap   = std::abs(slopePlus - slopeMinus);
        const bool c1Ok = (slopeGap < 1.0e-4f)
                       && (FilterVisualizer::dbToNormalizedY(72.0f) == 0.0f)
                       && (FilterVisualizer::dbToNormalizedY(-96.0f) == 1.0f);

        int bad = 0;
        int deadCombos = 0;
        int totalCombos = 0;
        const float testFreqs[7] = { 20.0f, 100.0f, 500.0f, 1000.0f, 3000.0f, 10000.0f, 18000.0f };
        for (int m = 0; m < 28; ++m)
        {
            auto [maxSl, hasLP, hasBP, hasHP, hasNotch] = getModelCaps(m);
            const bool types[4] = { hasLP, hasBP, hasHP, hasNotch };
            for (int sl = 0; sl <= maxSl; ++sl)
            {
                for (int t = 0; t < 4; ++t)
                {
                    if (!types[t]) continue;
                    ++totalCombos;
                    FilterVisualizer::Snapshot sn;
                    sn.enabled = true;
                    sn.model = m;
                    sn.slope = sl;
                    sn.type = t;
                    sn.cutoff = 1000.0f;
                    sn.res = 3.0f;
                    sn.weight = 1.0f;
                    sn.sampleRate = 48000.0f;
                    float maxM = 0.0f;
                    for (float freq : testFreqs)
                    {
                        const float mag = FilterVisualizer::magnitudeFor(freq, sn);
                        if (!std::isfinite(mag) || mag < 0.0f) ++bad;
                        maxM = std::max(maxM, mag);
                    }
                    if (maxM < 1.0e-5f) ++deadCombos;
                }
            }
        }

        // Targeted sync checks
        FilterVisualizer::Snapshot s0bp{ true, 0, 0, 1, 1000.0f, 5.0f, 1.0f, 48000.0f };
        const float m0bpPk = FilterVisualizer::magnitudeFor(1000.0f, s0bp);
        FilterVisualizer::Snapshot s0lpL{ true, 0, 0, 0, 1000.0f, 0.707f, 1.0f, 48000.0f };
        FilterVisualizer::Snapshot s0lpH{ true, 0, 0, 0, 1000.0f, 10.0f,  1.0f, 48000.0f };
        const float m0pbDiffDb = std::abs(20.0f * std::log10(
            FilterVisualizer::magnitudeFor(100.0f, s0lpH) / FilterVisualizer::magnitudeFor(100.0f, s0lpL)));

        // Model 24 Up vs Down opposite shift around 1000 Hz (log center = sqrt(20*20000) = 632.46 Hz)
        // At fc=5000 Hz: shiftHz = ((log10(5000) - 2.80103) / 1.5) * 1000 = +598.63 Hz
        FilterVisualizer::Snapshot s24up{ true, 24, 0, 0, 5000.0f, 0.5f, 1.0f, 48000.0f };
        FilterVisualizer::Snapshot s24dn{ true, 24, 0, 1, 5000.0f, 0.5f, 1.0f, 48000.0f };
        const float m24HiUp = FilterVisualizer::magnitudeFor(1598.6f, s24up);
        const float m24LoDn = FilterVisualizer::magnitudeFor(401.4f,  s24dn);
        const bool m24Ok = (m24HiUp > 2.0f && m24LoDn > 2.0f);

        // Model 5 VTL types distinct
        float m5vals[4];
        for (int t = 0; t < 4; ++t)
        {
            FilterVisualizer::Snapshot s5{ true, 5, 0, t, 20.0f, 4.0f, 1.0f, 48000.0f };
            m5vals[t] = FilterVisualizer::magnitudeFor(730.0f, s5);
        }
        bool m5Ok = true;
        for (int a = 0; a < 4; ++a)
            for (int b = a + 1; b < 4; ++b)
                if (std::abs(m5vals[a] - m5vals[b]) < 0.01f) m5Ok = false;

        const bool pass = c1Ok && bad == 0 && deadCombos == 0
                       && std::abs(m0bpPk - 1.0f) < 0.02f && m0pbDiffDb < 0.2f
                       && m24Ok && m5Ok;
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(5)
            << "combos=" << totalCombos << " bad=" << bad << " dead=" << deadCombos
            << " dBslopeGap=" << slopeGap << " m0bp=" << m0bpPk
            << " m0pbDiff=" << m0pbDiffDb << "dB m24=" << (m24Ok ? 1 : 0)
            << " m5=" << (m5Ok ? 1 : 0);
        failures += reportResult("V1_VISUALIZER_28_MODELS_AUDIT", pass, oss.str());
    }

    // ------------------------------------------------------------------------
    // P1: Processor multi-SR, mono/stereo & state serialization roundtrip
    // ------------------------------------------------------------------------
    {
        bool ok = true;
        for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
        {
            auto procPtr = std::make_unique<QuadMorphFilterAudioProcessor>();
            auto& proc = *procPtr;
            proc.setRateAndBufferSizeDetails(sr, 256);
            proc.prepareToPlay(sr, 256);
            juce::AudioBuffer<float> buf(2, 1024);
            for (int i = 0; i < 1024; ++i)
            {
                const float s = static_cast<float>(0.2 * std::sin(2.0 * kPi * 440.0 * i / sr));
                buf.setSample(0, i, s);
                buf.setSample(1, i, s);
            }
            processInBlocks(proc, buf, 256);
            if (!bufferAllFinite(buf)) ok = false;

            // State roundtrip
            juce::MemoryBlock state;
            proc.getStateInformation(state);
            if (state.getSize() == 0) ok = false;
            proc.setStateInformation(state.getData(), static_cast<int>(state.getSize()));

            // Mono safety
            juce::AudioBuffer<float> mono(1, 256);
            mono.clear();
            mono.setSample(0, 0, 0.2f);
            juce::MidiBuffer midi;
            proc.processBlock(mono, midi);
            if (!bufferAllFinite(mono)) ok = false;
        }
        failures += reportResult("P1_PROCESSOR_MULTISR_STATE", ok, ok ? "4/4 SR ok" : "failure");
    }

    std::cout << "============================================================\n";
    std::cout << " SUMMARY: failures=" << failures << "\n";
    std::cout << "============================================================\n";
    return (dumpBaseline ? 0 : failures);
}
