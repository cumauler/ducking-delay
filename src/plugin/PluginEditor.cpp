// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginEditor.h"

namespace
{
const juce::Colour kBackground { 0xff16181d };
const juce::Colour kPanel      { 0xff20232b };
const juce::Colour kOutline    { 0xff32363f };
const juce::Colour kText       { 0xffe6e8ec };
const juce::Colour kDimText    { 0xff969ba6 };
const juce::Colour kDelay      { 0xff5ab0f2 };   // delay controls
const juce::Colour kDuck       { 0xfff2a65a };   // ducking controls

constexpr int kWidth = 660;
constexpr int kHeight = 330;
}

DuckingDelayEditor::DuckingDelayEditor (DuckingDelayProcessor& p)
    : AudioProcessorEditor (&p), owner (p)
{
    look.setColour (juce::ComboBox::backgroundColourId, kPanel);
    look.setColour (juce::ComboBox::outlineColourId, kOutline);
    look.setColour (juce::ComboBox::textColourId, kText);
    look.setColour (juce::ComboBox::arrowColourId, kDimText);
    look.setColour (juce::PopupMenu::backgroundColourId, kPanel);
    look.setColour (juce::PopupMenu::textColourId, kText);
    look.setColour (juce::PopupMenu::highlightedBackgroundColourId, kDelay.withAlpha (0.35f));
    look.setColour (juce::PopupMenu::highlightedTextColourId, kText);
    setLookAndFeel (&look);

    addKnob (time,      "time",      "TIME",      kDelay);
    addKnob (feedback,  "feedback",  "FEEDBACK",  kDelay);
    addKnob (tone,      "tone",      "TONE",      kDelay);
    addKnob (mix,       "mix",       "MIX",       kDelay);
    addKnob (threshold, "threshold", "THRESHOLD", kDuck);
    addKnob (amount,    "amount",    "DUCK",      kDuck);
    addKnob (release,   "release",   "RELEASE",   kDuck);

    syncBox.addItemList (DuckingDelayProcessor::syncChoices(), 1);
    addAndMakeVisible (syncBox);
    syncAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (owner.apvts, "sync", syncBox);

    syncLabel.setText ("SYNC", juce::dontSendNotification);
    syncLabel.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    syncLabel.setColour (juce::Label::textColourId, kDimText);
    syncLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (syncLabel);

    setSize (kWidth, kHeight);
    startTimerHz (30);
}

DuckingDelayEditor::~DuckingDelayEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void DuckingDelayEditor::addKnob (Knob& k, const juce::String& paramId, const juce::String& title, juce::Colour accent)
{
    k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 78, 18);
    k.slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
    k.slider.setColour (juce::Slider::rotarySliderOutlineColourId, kOutline);
    k.slider.setColour (juce::Slider::thumbColourId, kText);
    k.slider.setColour (juce::Slider::textBoxTextColourId, kText);
    k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    k.slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    addAndMakeVisible (k.slider);

    k.label.setText (title, juce::dontSendNotification);
    k.label.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    k.label.setColour (juce::Label::textColourId, kDimText);
    k.label.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (k.label);

    k.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (owner.apvts, paramId, k.slider);
}

void DuckingDelayEditor::resized()
{
    auto area = getLocalBounds().reduced (16);
    area.removeFromTop (38);                       // title row

    auto meterRow = area.removeFromBottom (34);
    meterBounds = meterRow.reduced (0, 9);
    area.removeFromBottom (6);

    const int gap = 12;
    const int unit = (area.getWidth() - gap) / 7;
    delaySection = area.removeFromLeft (unit * 4);
    area.removeFromLeft (gap);
    duckSection = area;

    auto layoutRow = [] (juce::Rectangle<int> section, std::initializer_list<Knob*> knobs)
    {
        section = section.reduced (8, 8);
        section.removeFromTop (22);                // section heading
        const int w = section.getWidth() / static_cast<int> (knobs.size());
        for (auto* k : knobs)
        {
            auto cell = section.removeFromLeft (w);
            k->label.setBounds (cell.removeFromTop (16));
            k->slider.setBounds (cell.reduced (4, 2));
        }
    };

    layoutRow (delaySection, { &time, &feedback, &tone, &mix });
    layoutRow (duckSection, { &threshold, &amount, &release });

    // Sync selector sits in the delay section's heading row.
    auto heading = delaySection.reduced (10, 6).removeFromTop (22);
    syncBox.setBounds (heading.removeFromRight (116));
    syncLabel.setBounds (heading.removeFromRight (44).translated (-4, 0));
}

void DuckingDelayEditor::paint (juce::Graphics& g)
{
    g.fillAll (kBackground);

    // title
    auto titleRow = getLocalBounds().reduced (16).removeFromTop (30);
    g.setColour (kText);
    g.setFont (juce::FontOptions (20.0f, juce::Font::bold));
    g.drawText ("DUCKING DELAY", titleRow, juce::Justification::centredLeft);
    g.setColour (kDimText);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText ("echoes step back while you play", titleRow, juce::Justification::centredRight);

    // sections
    auto drawSection = [&g] (juce::Rectangle<int> r, const juce::String& name, juce::Colour accent)
    {
        g.setColour (kPanel);
        g.fillRoundedRectangle (r.toFloat(), 8.0f);
        g.setColour (kOutline);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 8.0f, 1.0f);
        g.setColour (accent);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (name, r.reduced (14, 8).removeFromTop (20), juce::Justification::centredLeft);
    };
    drawSection (delaySection, "DELAY", kDelay);
    drawSection (duckSection, "DUCKING", kDuck);

    // gain-reduction meter: how far the echoes are being pushed down right now
    auto m = meterBounds;
    auto caption = m.removeFromLeft (150);
    auto readout = m.removeFromRight (150);
    g.setColour (kDimText);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("ECHO LEVEL REDUCTION", caption, juce::Justification::centredLeft);

    const auto bar = m.toFloat().reduced (4.0f, 2.0f);
    g.setColour (kPanel);
    g.fillRoundedRectangle (bar, 4.0f);
    const float frac = juce::jlimit (0.0f, 1.0f, -shownReductionDb / 36.0f);
    if (frac > 0.002f)
    {
        g.setColour (kDuck);
        g.fillRoundedRectangle (bar.withWidth (juce::jmax (8.0f, bar.getWidth() * frac)), 4.0f);
    }
    g.setColour (kOutline);
    g.drawRoundedRectangle (bar, 4.0f, 1.0f);

    g.setColour (kText);
    g.setFont (juce::FontOptions (12.0f));
    juce::String text = juce::String (shownReductionDb, 1) + " dB";
    if (syncOn)
        text += "   |   " + juce::String (juce::roundToInt (shownDelayMs)) + " ms";
    g.drawText (text, readout, juce::Justification::centredRight);
}

void DuckingDelayEditor::timerCallback()
{
    const float target = owner.getGainReductionDb();
    // fast to show ducking, slower to let go, so the bar is readable
    const float coeff = target < shownReductionDb ? 0.6f : 0.25f;
    const float next = shownReductionDb + coeff * (target - shownReductionDb);

    const bool nowSync = syncBox.getSelectedItemIndex() > 0;
    const float delayMs = owner.getEffectiveDelayMs();

    if (nowSync != syncOn)
    {
        syncOn = nowSync;
        time.slider.setEnabled (! syncOn);
        time.slider.setAlpha (syncOn ? 0.35f : 1.0f);
    }

    if (std::abs (next - shownReductionDb) > 0.02f || std::abs (delayMs - shownDelayMs) > 0.5f)
    {
        shownReductionDb = std::abs (next) < 0.02f ? 0.0f : next;
        shownDelayMs = delayMs;
        repaint (meterBounds);
    }
}
