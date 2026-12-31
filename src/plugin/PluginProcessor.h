// Plug-in wrapper around the dependency-free DSP core (src/dsp/DuckingDelay.h).
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "dsp/DuckingDelay.h"

class DuckingDelayProcessor final : public juce::AudioProcessor
{
public:
    DuckingDelayProcessor();
    ~DuckingDelayProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                         { return true; }

    const juce::String getName() const override             { return "Ducking Delay"; }
    bool acceptsMidi() const override                       { return false; }
    bool producesMidi() const override                      { return false; }
    bool isMidiEffect() const override                      { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override                           { return 1; }
    int getCurrentProgram() override                        { return 0; }
    void setCurrentProgram (int) override                   {}
    const juce::String getProgramName (int) override        { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    // For the editor's meter: gain reduction on the echoes in dB (0 = none).
    float getGainReductionDb() const                        { return dsp.getGainReductionDb(); }

    // Delay time currently in use (differs from the Time knob when Sync is on).
    float getEffectiveDelayMs() const                       { return effectiveDelayMs.load (std::memory_order_relaxed); }

    static juce::StringArray syncChoices();

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    dd::Params readParams();

    dd::DuckingDelay dsp;

    std::atomic<float>* timeMs      = nullptr;
    std::atomic<float>* syncChoice  = nullptr;
    std::atomic<float>* feedbackPct = nullptr;
    std::atomic<float>* toneHz      = nullptr;
    std::atomic<float>* mixPct      = nullptr;
    std::atomic<float>* thresholdDb = nullptr;
    std::atomic<float>* amountDb    = nullptr;
    std::atomic<float>* releaseMs   = nullptr;

    std::atomic<float> effectiveDelayMs { 380.0f };
    double lastBpm = 120.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DuckingDelayProcessor)
};
