// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
// Note lengths in quarter-note beats, matching syncChoices() from index 1.
constexpr float kSyncBeats[] = { 2.0f, 1.5f, 1.0f, 0.75f, 2.0f / 3.0f, 0.5f, 1.0f / 3.0f, 0.25f };

juce::NormalisableRange<float> skewedRange (float lo, float hi, float centre)
{
    juce::NormalisableRange<float> r (lo, hi);
    r.setSkewForCentre (centre);
    return r;
}
}

juce::StringArray DuckingDelayProcessor::syncChoices()
{
    return { "Off", "1/2", "1/4 dotted", "1/4", "1/8 dotted", "1/4 triplet", "1/8", "1/8 triplet", "1/16" };
}

juce::AudioProcessorValueTreeState::ParameterLayout DuckingDelayProcessor::createLayout()
{
    using FloatParam = juce::AudioParameterFloat;
    using Attr = juce::AudioParameterFloatAttributes;

    auto fixed = [] (int decimals, const char* suffix)
    {
        return [decimals, suffix] (float v, int) { return juce::String (v, decimals) + suffix; };
    };

    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<FloatParam> (juce::ParameterID { "time", 1 }, "Time",
                                              skewedRange (20.0f, 2000.0f, 350.0f), 380.0f,
                                              Attr().withStringFromValueFunction (fixed (0, " ms"))));

    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "sync", 1 }, "Sync",
                                                               syncChoices(), 0));

    layout.add (std::make_unique<FloatParam> (juce::ParameterID { "feedback", 1 }, "Feedback",
                                              juce::NormalisableRange<float> (0.0f, 95.0f), 42.0f,
                                              Attr().withStringFromValueFunction (fixed (0, " %"))));

    layout.add (std::make_unique<FloatParam> (juce::ParameterID { "tone", 1 }, "Tone",
                                              skewedRange (400.0f, 18000.0f, 3000.0f), 5500.0f,
                                              Attr().withStringFromValueFunction (fixed (0, " Hz"))));

    layout.add (std::make_unique<FloatParam> (juce::ParameterID { "mix", 1 }, "Mix",
                                              juce::NormalisableRange<float> (0.0f, 100.0f), 35.0f,
                                              Attr().withStringFromValueFunction (fixed (0, " %"))));

    layout.add (std::make_unique<FloatParam> (juce::ParameterID { "threshold", 1 }, "Threshold",
                                              juce::NormalisableRange<float> (-60.0f, 0.0f), -32.0f,
                                              Attr().withStringFromValueFunction (fixed (1, " dB"))));

    layout.add (std::make_unique<FloatParam> (juce::ParameterID { "amount", 1 }, "Duck",
                                              juce::NormalisableRange<float> (0.0f, 36.0f), 18.0f,
                                              Attr().withStringFromValueFunction (fixed (1, " dB"))));

    layout.add (std::make_unique<FloatParam> (juce::ParameterID { "release", 1 }, "Release",
                                              skewedRange (40.0f, 2000.0f, 300.0f), 250.0f,
                                              Attr().withStringFromValueFunction (fixed (0, " ms"))));

    return layout;
}

DuckingDelayProcessor::DuckingDelayProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "DuckingDelay", createLayout())
{
    timeMs      = apvts.getRawParameterValue ("time");
    syncChoice  = apvts.getRawParameterValue ("sync");
    feedbackPct = apvts.getRawParameterValue ("feedback");
    toneHz      = apvts.getRawParameterValue ("tone");
    mixPct      = apvts.getRawParameterValue ("mix");
    thresholdDb = apvts.getRawParameterValue ("threshold");
    amountDb    = apvts.getRawParameterValue ("amount");
    releaseMs   = apvts.getRawParameterValue ("release");
}

bool DuckingDelayProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();
    return in == out && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

dd::Params DuckingDelayProcessor::readParams()
{
    dd::Params p;
    p.feedback    = feedbackPct->load (std::memory_order_relaxed) * 0.01f;
    p.toneHz      = toneHz->load (std::memory_order_relaxed);
    p.mix         = mixPct->load (std::memory_order_relaxed) * 0.01f;
    p.thresholdDb = thresholdDb->load (std::memory_order_relaxed);
    p.amountDb    = amountDb->load (std::memory_order_relaxed);
    p.releaseMs   = releaseMs->load (std::memory_order_relaxed);

    float ms = timeMs->load (std::memory_order_relaxed);
    const int sync = juce::roundToInt (syncChoice->load (std::memory_order_relaxed));
    if (sync > 0 && sync <= static_cast<int> (std::size (kSyncBeats)))
    {
        if (auto* head = getPlayHead())
            if (auto position = head->getPosition())
                if (auto bpm = position->getBpm())
                    if (*bpm > 20.0 && *bpm < 1000.0)
                        lastBpm = *bpm;

        ms = static_cast<float> (60000.0 / lastBpm) * kSyncBeats[sync - 1];
        // Longer than the 2 s buffer: halve until it fits, which keeps it in time.
        while (ms > 2000.0f)
            ms *= 0.5f;
    }

    p.delayMs = juce::jlimit (20.0f, 2000.0f, ms);
    effectiveDelayMs.store (p.delayMs, std::memory_order_relaxed);
    return p;
}

void DuckingDelayProcessor::prepareToPlay (double sampleRate, int)
{
    dsp.setParams (readParams());
    dsp.prepare (sampleRate);
}

void DuckingDelayProcessor::reset()
{
    dsp.reset();
}

double DuckingDelayProcessor::getTailLengthSeconds() const
{
    // Time for the repeats to fall by 60 dB.
    const double fb = juce::jlimit (0.0, 0.95, static_cast<double> (feedbackPct->load()) * 0.01);
    const double delay = static_cast<double> (getEffectiveDelayMs()) * 0.001;
    const double repeats = fb > 0.001 ? std::log (0.001) / std::log (fb) : 1.0;
    return juce::jlimit (delay, 60.0, delay * (repeats + 1.0));
}

void DuckingDelayProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numIn = getTotalNumInputChannels();
    const int numOut = getTotalNumOutputChannels();
    const int numSamples = buffer.getNumSamples();

    for (int ch = numIn; ch < numOut; ++ch)
        buffer.clear (ch, 0, numSamples);

    if (numSamples == 0 || buffer.getNumChannels() == 0)
        return;

    dsp.setParams (readParams());

    float* left = buffer.getWritePointer (0);
    float* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : left;
    dsp.process (left, right, numSamples);
}

juce::AudioProcessorEditor* DuckingDelayProcessor::createEditor()
{
    return new DuckingDelayEditor (*this);
}

void DuckingDelayProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void DuckingDelayProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new DuckingDelayProcessor();
}
