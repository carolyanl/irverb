#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

class SourcePlayerPanel;

/** Draws the IR waveform (as currently used: normalised / reversed). */
class IRWaveformView final : public juce::Component
{
public:
    void setIR (const juce::AudioBuffer<float>& ir);
    void paint (juce::Graphics&) override;
    void resized() override { rebuildPath(); }

    bool dragHighlight = false;

private:
    void rebuildPath();

    juce::AudioBuffer<float> data;
    juce::Path path;
};

//==============================================================================
class IRVerbAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                         public juce::FileDragAndDropTarget,
                                         private juce::ChangeListener
{
public:
    explicit IRVerbAudioProcessorEditor (IRVerbAudioProcessor&);
    ~IRVerbAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray& files, int, int) override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void refreshIRDisplay();
    void loadFile (const juce::File& file);
    void openFileChooser();

    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label  label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    void setupKnob (Knob&, const juce::String& paramID, const juce::String& name);

    IRVerbAudioProcessor& irProcessor;

    juce::TextButton loadButton { "Load IR..." };
    juce::Label irNameLabel, irDetailsLabel, messageLabel;
    IRWaveformView waveform;

    Knob amountKnob, preDelayKnob, outputKnob;
    juce::ToggleButton reverseButton { "Reverse" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> reverseAttachment;

    std::unique_ptr<juce::FileChooser> chooser;
    juce::File lastDirectory;

    std::unique_ptr<SourcePlayerPanel> sourcePanel;   // standalone app only

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (IRVerbAudioProcessorEditor)
};
