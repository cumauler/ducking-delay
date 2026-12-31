// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include "PluginProcessor.h"

class DuckingDelayEditor final : public juce::AudioProcessorEditor,
                                 private juce::Timer
{
public:
    explicit DuckingDelayEditor (DuckingDelayProcessor&);
    ~DuckingDelayEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    void addKnob (Knob&, const juce::String& paramId, const juce::String& title, juce::Colour accent);
    void timerCallback() override;

    DuckingDelayProcessor& owner;
    juce::LookAndFeel_V4 look;

    Knob time, feedback, tone, mix, threshold, amount, release;
    juce::ComboBox syncBox;
    juce::Label syncLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> syncAttachment;

    juce::Rectangle<int> meterBounds, delaySection, duckSection;
    float shownReductionDb = 0.0f;
    float shownDelayMs = 0.0f;
    bool syncOn = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DuckingDelayEditor)
};
