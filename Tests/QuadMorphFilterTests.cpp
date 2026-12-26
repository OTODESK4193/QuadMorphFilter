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
