#include "SourcePlayerPanel.h"
#include "OfflineRenderer.h"
#include "Theme.h"

SourcePlayerPanel::SourcePlayerPanel (IRVerbAudioProcessor& p)
    : irProcessor (p)
{
    lastDirectory = juce::File::getSpecialLocation (juce::File::userMusicDirectory);

    titleLabel.setText ("Audio file", juce::dontSendNotification);
    titleLabel.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    titleLabel.setColour (juce::Label::textColourId, Theme::text);

    fileLabel.setColour (juce::Label::textColourId, Theme::dimText);
    timeLabel.setColour (juce::Label::textColourId, Theme::dimText);
    timeLabel.setJustificationType (juce::Justification::centredRight);
    statusLabel.setFont (juce::FontOptions (13.0f));
    statusLabel.setColour (juce::Label::textColourId, Theme::dimText);

    loopButton.setColour (juce::ToggleButton::textColourId, Theme::text);
    loopButton.setColour (juce::ToggleButton::tickColourId, Theme::accent);

    for (auto* c : std::initializer_list<juce::Component*> { &titleLabel, &fileLabel, &timeLabel, &statusLabel,
                                                             &loadButton, &playButton, &loopButton, &exportButton })
        addAndMakeVisible (c);

    loadButton.onClick   = [this] { chooseSource(); };
    playButton.onClick   = [this] { irProcessor.setSourcePlaying (! irProcessor.isSourcePlaying()); };
    loopButton.onClick   = [this] { irProcessor.setSourceLooping (loopButton.getToggleState()); };
    exportButton.onClick = [this]
    {
        if (exportStatus != nullptr)
            exportStatus->cancel = true;
        else
            chooseExportFile();
    };

    if (irProcessor.hasSourceFile())
        lastDirectory = irProcessor.getSourceFile().getParentDirectory();

    setStatus ("Load or drop a recorded file here. While it plays, it replaces the live input.");
    timerCallback();
    startTimerHz (15);
}

SourcePlayerPanel::~SourcePlayerPanel()
{
    stopTimer();
    if (exportStatus != nullptr)
        exportStatus->cancel = true;
    exportPool.removeAllJobs (true, 10000);
}

//==============================================================================
void SourcePlayerPanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (Theme::panel);
    g.fillRoundedRectangle (r, 6.0f);

    if (dragHighlight)
    {
        g.setColour (Theme::accent);
        g.drawRoundedRectangle (r.reduced (1.0f), 6.0f, 2.0f);
    }

    // Playback progress bar along the bottom edge.
    const double len = irProcessor.getSourceLength();
    if (len > 0.0)
    {
        auto bar = r.reduced (10.0f, 0.0f).removeFromBottom (4.0f).translated (0.0f, -6.0f);
        g.setColour (Theme::background);
        g.fillRoundedRectangle (bar, 2.0f);
        g.setColour (Theme::accent);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * (float) (irProcessor.getSourcePosition() / len)), 2.0f);
    }
}

void SourcePlayerPanel::resized()
{
    auto area = getLocalBounds().reduced (10, 8);
    area.removeFromBottom (8);   // progress bar

    auto row1 = area.removeFromTop (24);
    titleLabel.setBounds (row1.removeFromLeft (90));
    timeLabel.setBounds (row1.removeFromRight (110));
    fileLabel.setBounds (row1);

    area.removeFromTop (6);
    auto row2 = area.removeFromTop (28);
    loadButton.setBounds (row2.removeFromLeft (110));
    row2.removeFromLeft (8);
    playButton.setBounds (row2.removeFromLeft (70));
    row2.removeFromLeft (8);
    loopButton.setBounds (row2.removeFromLeft (70));
    exportButton.setBounds (row2.removeFromRight (110));

    area.removeFromTop (4);
    statusLabel.setBounds (area.removeFromTop (20));
}

//==============================================================================
void SourcePlayerPanel::timerCallback()
{
    const bool hasFile   = irProcessor.hasSourceFile();
    const bool exporting = exportStatus != nullptr;

    playButton.setEnabled (hasFile);
    loopButton.setEnabled (hasFile);
    exportButton.setEnabled (hasFile || exporting);
    loadButton.setEnabled (! exporting);
    playButton.setButtonText (irProcessor.isSourcePlaying() ? "Stop" : "Play");
    exportButton.setButtonText (exporting ? "Cancel" : "Export...");

    fileLabel.setText (hasFile ? irProcessor.getSourceFile().getFileName() : "No file loaded",
                       juce::dontSendNotification);
    timeLabel.setText (hasFile ? formatTime (irProcessor.getSourcePosition()) + " / " + formatTime (irProcessor.getSourceLength())
                               : juce::String(),
                       juce::dontSendNotification);

    if (exporting)
        setStatus ("Exporting... " + juce::String (juce::roundToInt (exportStatus->progress.load() * 100.0f)) + "%");

    repaint();
}

juce::String SourcePlayerPanel::formatTime (double seconds)
{
    const int s = (int) seconds;
    return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
}

void SourcePlayerPanel::setStatus (const juce::String& text, bool isError)
{
    statusLabel.setColour (juce::Label::textColourId, isError ? Theme::error : Theme::dimText);
    statusLabel.setText (text, juce::dontSendNotification);
}

//==============================================================================
void SourcePlayerPanel::loadSource (const juce::File& file)
{
    lastDirectory = file.getParentDirectory();
    const auto error = irProcessor.loadSourceFile (file);
    irProcessor.setSourceLooping (loopButton.getToggleState());

    if (error.isNotEmpty())
        setStatus (error, true);
    else
        setStatus ("Press Play to hear it through IRVerb, or Export to render a processed WAV.");

    timerCallback();
}

void SourcePlayerPanel::chooseSource()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose a recorded audio file", lastDirectory,
                                                   "*.wav;*.aif;*.aiff;*.flac;*.mp3");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe = juce::Component::SafePointer<SourcePlayerPanel> (this)] (const juce::FileChooser& fc)
                          {
                              if (safe != nullptr && fc.getResult().existsAsFile())
                                  safe->loadSource (fc.getResult());
                          });
}

bool SourcePlayerPanel::isInterestedInFileDrag (const juce::StringArray& files)
{
    return files.size() == 1 && juce::File (files[0]).hasFileExtension ("wav;aif;aiff;flac;mp3")
             && exportStatus == nullptr;
}

void SourcePlayerPanel::filesDropped (const juce::StringArray& files, int, int)
{
    dragHighlight = false;
    if (files.size() == 1)
        loadSource (juce::File (files[0]));
}

//==============================================================================
void SourcePlayerPanel::chooseExportFile()
{
    const auto source = irProcessor.getSourceFile();
    const auto suggested = lastDirectory.getChildFile (source.getFileNameWithoutExtension() + "_IRVerb.wav");

    chooser = std::make_unique<juce::FileChooser> ("Export processed audio", suggested, "*.wav");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                            | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe = juce::Component::SafePointer<SourcePlayerPanel> (this)] (const juce::FileChooser& fc)
                          {
                              auto file = fc.getResult();
                              if (safe == nullptr || file == juce::File())
                                  return;

                              safe->startExport (file.withFileExtension ("wav"));
                          });
}

void SourcePlayerPanel::startExport (const juce::File& destination)
{
    const auto source = irProcessor.getSourceFile();

    if (destination == source)
    {
        setStatus ("Choose a different file name. Exporting would overwrite the original.", true);
        return;
    }

    juce::MemoryBlock state;
    irProcessor.getStateInformation (state);   // current IR + knob settings

    exportStatus = std::make_shared<ExportStatus>();
    auto status = exportStatus;
    juce::Component::SafePointer<SourcePlayerPanel> safe (this);

    exportPool.addJob ([state, source, destination, status, safe]
    {
        const auto result = renderFileOffline (state, source, destination, [status] (float progress)
        {
            status->progress = progress;
            return ! status->cancel.load();
        });

        juce::MessageManager::callAsync ([safe, result, destination]
        {
            if (safe != nullptr)
                safe->finishExport (result.error, result.peakGain, destination);
        });
    });

    timerCallback();
}

void SourcePlayerPanel::finishExport (const juce::String& error, float peak, const juce::File& destination)
{
    exportStatus.reset();
    timerCallback();

    if (error.isNotEmpty())
    {
        setStatus ("Export failed: " + error, error != "Cancelled.");
        return;
    }

    const auto peakDb = juce::Decibels::gainToDecibels (peak, -100.0f);
    juce::String text = "Exported " + destination.getFileName() + "  (peak " + juce::String (peakDb, 1) + " dBFS)";

    if (peak > 1.0f)
        setStatus (text + ". Clipped: lower Dry/Wet and export again.", true);
    else
        setStatus (text);

    lastDirectory = destination.getParentDirectory();
}
