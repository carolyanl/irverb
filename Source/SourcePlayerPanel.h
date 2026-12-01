#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

/** Standalone-only panel: load a recorded file, play it through IRVerb, and
    export the processed result (including the reverb tail) to a WAV file. */
class SourcePlayerPanel final : public juce::Component,
                                public juce::FileDragAndDropTarget,
                                private juce::Timer
{
public:
    explicit SourcePlayerPanel (IRVerbAudioProcessor&);
    ~SourcePlayerPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override  { dragHighlight = true;  repaint(); }
    void fileDragExit (const juce::StringArray&) override              { dragHighlight = false; repaint(); }
    void filesDropped (const juce::StringArray& files, int, int) override;

private:
    struct ExportStatus
    {
        std::atomic<float> progress { 0.0f };
        std::atomic<bool>  cancel   { false };
    };

    void timerCallback() override;
    void loadSource (const juce::File&);
    void chooseSource();
    void chooseExportFile();
    void startExport (const juce::File& destination);
    void finishExport (const juce::String& error, float peak, const juce::File& destination);
    void setStatus (const juce::String& text, bool isError = false);
    static juce::String formatTime (double seconds);

    IRVerbAudioProcessor& irProcessor;

    juce::TextButton loadButton   { "Load Audio..." };
    juce::TextButton playButton   { "Play" };
    juce::ToggleButton loopButton { "Loop" };
    juce::TextButton exportButton { "Export..." };
    juce::Label titleLabel, fileLabel, timeLabel, statusLabel;

    std::unique_ptr<juce::FileChooser> chooser;
    juce::File lastDirectory;
    bool dragHighlight = false;

    std::shared_ptr<ExportStatus> exportStatus;   // non-null while exporting
    juce::ThreadPool exportPool { 1 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SourcePlayerPanel)
};
