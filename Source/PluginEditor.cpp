#include "PluginEditor.h"

#include "Theme.h"
#include "SourcePlayerPanel.h"

//==============================================================================
void IRWaveformView::setIR (const juce::AudioBuffer<float>& ir)
{
    data.makeCopyOf (ir);
    rebuildPath();
    repaint();
}

void IRWaveformView::rebuildPath()
{
    path.clear();

    const int w = getWidth();
    const int n = data.getNumSamples();
    if (w <= 0 || n == 0)
        return;

    // Peak per pixel column (all channels), scaled to the loudest peak.
    std::vector<float> peaks ((size_t) w, 0.0f);
    float overall = 0.0f;

    for (int x = 0; x < w; ++x)
    {
        const int start = (int) ((juce::int64) x * n / w);
        const int end   = juce::jmax (start + 1, (int) ((juce::int64) (x + 1) * n / w));

        float p = 0.0f;
        for (int ch = 0; ch < data.getNumChannels(); ++ch)
            p = juce::jmax (p, data.getMagnitude (ch, start, juce::jmin (end, n) - start));

        peaks[(size_t) x] = p;
        overall = juce::jmax (overall, p);
    }

    if (overall <= 0.0f)
        return;

    const float mid = (float) getHeight() * 0.5f;
    const float scale = mid * 0.92f / overall;

    path.startNewSubPath (0.0f, mid);
    for (int x = 0; x < w; ++x)
        path.lineTo ((float) x, mid - peaks[(size_t) x] * scale);
    for (int x = w - 1; x >= 0; --x)
        path.lineTo ((float) x, mid + peaks[(size_t) x] * scale);
    path.closeSubPath();
}

void IRWaveformView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();

    g.setColour (Theme::panel);
    g.fillRoundedRectangle (r, 6.0f);

    if (path.isEmpty())
    {
        g.setColour (Theme::dimText);
        g.setFont (14.0f);
        g.drawText ("Drop an impulse response (.wav) here, or click Load IR",
                    getLocalBounds(), juce::Justification::centred);
    }
    else
    {
        g.setColour (Theme::accent.withAlpha (0.85f));
        g.fillPath (path);
    }

    if (dragHighlight)
    {
        g.setColour (Theme::accent);
        g.drawRoundedRectangle (r.reduced (1.0f), 6.0f, 2.0f);
    }
}

//==============================================================================
IRVerbAudioProcessorEditor::IRVerbAudioProcessorEditor (IRVerbAudioProcessor& p)
    : AudioProcessorEditor (&p), irProcessor (p)
{
    lastDirectory = juce::File::getSpecialLocation (juce::File::userMusicDirectory);

    loadButton.onClick = [this] { openFileChooser(); };
    addAndMakeVisible (loadButton);

    irNameLabel.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    irNameLabel.setColour (juce::Label::textColourId, Theme::text);
    addAndMakeVisible (irNameLabel);

    irDetailsLabel.setFont (juce::FontOptions (13.0f));
    irDetailsLabel.setColour (juce::Label::textColourId, Theme::dimText);
    addAndMakeVisible (irDetailsLabel);

    messageLabel.setFont (juce::FontOptions (13.0f));
    messageLabel.setColour (juce::Label::textColourId, Theme::error);
    addAndMakeVisible (messageLabel);

    addAndMakeVisible (waveform);

    setupKnob (amountKnob,   ParamIDs::amount,   "Amount");
    setupKnob (preDelayKnob, ParamIDs::preDelay, "Pre-delay");
    setupKnob (outputKnob,   ParamIDs::output,   "Output");
    amountKnob.slider.setTooltip ("How much the IR affects the sound: 0% = original, 100% = fully convolved");

    reverseButton.setColour (juce::ToggleButton::textColourId, Theme::text);
    reverseButton.setColour (juce::ToggleButton::tickColourId, Theme::accent);
    reverseAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        irProcessor.apvts, ParamIDs::reverse, reverseButton);
    addAndMakeVisible (reverseButton);

    irProcessor.addChangeListener (this);
    refreshIRDisplay();

    if (irProcessor.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
    {
        sourcePanel = std::make_unique<SourcePlayerPanel> (irProcessor);
        addAndMakeVisible (*sourcePanel);
        setSize (560, 470);
    }
    else
    {
        setSize (560, 360);
    }
}

IRVerbAudioProcessorEditor::~IRVerbAudioProcessorEditor()
{
    irProcessor.removeChangeListener (this);
}

void IRVerbAudioProcessorEditor::setupKnob (Knob& k, const juce::String& paramID, const juce::String& name)
{
    k.slider.setColour (juce::Slider::rotarySliderFillColourId, Theme::accent);
    k.slider.setColour (juce::Slider::thumbColourId, Theme::text);
    k.slider.setColour (juce::Slider::textBoxTextColourId, Theme::text);
    k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 20);
    addAndMakeVisible (k.slider);

    k.label.setText (name, juce::dontSendNotification);
    k.label.setJustificationType (juce::Justification::centred);
    k.label.setColour (juce::Label::textColourId, Theme::dimText);
    addAndMakeVisible (k.label);

    k.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (irProcessor.apvts, paramID, k.slider);
}

void IRVerbAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (Theme::background);

    g.setColour (Theme::text);
    g.setFont (juce::FontOptions (20.0f, juce::Font::bold));
    g.drawText ("IRVerb", 16, 12, 120, 28, juce::Justification::centredLeft);
}

void IRVerbAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (16);

    if (sourcePanel != nullptr)
    {
        sourcePanel->setBounds (area.removeFromBottom (100));
        area.removeFromBottom (10);
    }

    auto top = area.removeFromTop (28);
    top.removeFromLeft (110);
    loadButton.setBounds (top.removeFromRight (110));
    area.removeFromTop (8);

    irNameLabel.setBounds (area.removeFromTop (22));
    auto info = area.removeFromTop (18);
    irDetailsLabel.setBounds (info.removeFromLeft (info.getWidth() / 2));
    messageLabel.setBounds (info);
    area.removeFromTop (6);

    waveform.setBounds (area.removeFromTop (110));
    area.removeFromTop (12);

    auto knobs = area;
    const int colW = knobs.getWidth() / 4;

    for (auto* k : { &amountKnob, &preDelayKnob, &outputKnob })
    {
        auto col = knobs.removeFromLeft (colW);
        k->label.setBounds (col.removeFromTop (18));
        k->slider.setBounds (col);
    }

    reverseButton.setBounds (knobs.withSizeKeepingCentre (100, 28));
}

//==============================================================================
void IRVerbAudioProcessorEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refreshIRDisplay();
}

void IRVerbAudioProcessorEditor::refreshIRDisplay()
{
    if (! irProcessor.hasImpulseResponse())
    {
        irNameLabel.setText ("No IR loaded", juce::dontSendNotification);
        irDetailsLabel.setText ("Without an IR the sound passes through unchanged", juce::dontSendNotification);
        waveform.setIR ({});
        return;
    }

    const auto info = irProcessor.getIRInfo();
    const double seconds = info.sampleRate > 0.0 ? info.numSamples / info.sampleRate : 0.0;

    irNameLabel.setText (info.name, juce::dontSendNotification);
    irDetailsLabel.setText (juce::String (seconds, 2) + " s  |  "
                              + (info.numChannels > 1 ? "stereo" : "mono") + "  |  "
                              + juce::String (info.sampleRate / 1000.0, 1) + " kHz"
                              + (info.truncated ? "  |  cut to 30 s" : ""),
                            juce::dontSendNotification);

    waveform.setIR (irProcessor.getProcessedIR());
}

void IRVerbAudioProcessorEditor::loadFile (const juce::File& file)
{
    lastDirectory = file.getParentDirectory();
    const auto error = irProcessor.loadImpulseResponse (file);
    messageLabel.setText (error, juce::dontSendNotification);
    refreshIRDisplay();
}

void IRVerbAudioProcessorEditor::openFileChooser()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose an impulse response", lastDirectory,
                                                   "*.wav;*.aif;*.aiff;*.flac");

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safeThis = juce::Component::SafePointer<IRVerbAudioProcessorEditor> (this)] (const juce::FileChooser& fc)
                          {
                              if (safeThis == nullptr)
                                  return;

                              const auto file = fc.getResult();
                              if (file.existsAsFile())
                                  safeThis->loadFile (file);
                          });
}

//==============================================================================
static bool isAudioFile (const juce::String& path)
{
    return juce::File (path).hasFileExtension ("wav;aif;aiff;flac");
}

bool IRVerbAudioProcessorEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    return files.size() == 1 && isAudioFile (files[0]);
}

void IRVerbAudioProcessorEditor::fileDragEnter (const juce::StringArray&, int, int)
{
    waveform.dragHighlight = true;
    waveform.repaint();
}

void IRVerbAudioProcessorEditor::fileDragExit (const juce::StringArray&)
{
    waveform.dragHighlight = false;
    waveform.repaint();
}

void IRVerbAudioProcessorEditor::filesDropped (const juce::StringArray& files, int, int)
{
    waveform.dragHighlight = false;
    waveform.repaint();

    if (files.size() == 1)
        loadFile (juce::File (files[0]));
}
