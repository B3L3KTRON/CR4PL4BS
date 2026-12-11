#pragma once
#include "Views.h"
#include "Help.h"
#include "core/Demo.h"

namespace ui
{
class MainComponent : public Component, public AudioIODeviceCallback, public MidiInputCallback,
                      public LooperHost, private Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint (Graphics&) override;
    void resized() override;
    bool keyPressed (const KeyPress&) override;

    // audio
    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut, int n, const AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (AudioIODevice*) override;
    void audioDeviceStopped() override {}
    void handleIncomingMidiMessage (MidiInput*, const MidiMessage& m) override { midi.handle (m); }

    // LooperHost
    void loadAudio (int looper, const File& f) override;
    void loadRawData (int looper, const File& f) override;
    void chooseFile (int looper, bool raw) override;
    void writeLoop (int looper) override;
    void cropLoop (int looper) override;
    void undoLoop (int looper) override;
    void newEmpty (int looper, double seconds) override;
    bool canUndo (int looper) const override { return undo[(size_t) looper] != nullptr; }

    // project
    void saveProject (bool saveAs);
    void openProject();
    bool loadProjectFile (const File& f);
    void setDefaultPatch();

private:
    void timerCallback() override;
    void post (int looper, std::unique_ptr<gx::SampleBuffer> b, const String& path, bool raw);
    std::unique_ptr<gx::SampleBuffer> copyCurrent (int looper) const;
    void storeSnapshot (int k, const String& name = {}, const String& text = {});
    void recallSnapshot (int k, double morphSeconds = -1.0);
    void morphTo (const std::vector<std::pair<gx::Param*, float>>& targets, double seconds);
    void toggleRecording();
    void showAudioSettings();
    var toJson();
    void fromJson (const var& v, const File& baseDir);
    void selectLooper (int k);
    void setSkin (int t);
    void setLayoutMode (int m);
    void toggleHelp (bool show);
    void layoutHelp();
    HelpOverlay help;
    void randomAll();
    void loadDemo();
    void runSelfTest (const File& report);
    void pump (int blocks);
    void flash (const String& text);
    String flashText; uint32 flashUntil = 0; bool demoLoaded = false; int recallTicket = 0;

    // engine + context
    gx::Engine engine;
    MidiMap midi;
    Ctx ctx { engine, midi };
    AudioDeviceManager deviceManager;
    std::unique_ptr<PropertiesFile> props;
    Lnf lnf;
    TooltipWindow tooltips { this, 600 };

    // views
    std::vector<std::unique_ptr<LooperStrip>> strips;
    TabbedComponent tabs { TabbedButtonBar::TabsAtTop };
    MatrixView* matrixView = nullptr; RackView* rackView = nullptr; RackView* spectralView = nullptr; MixerView* mixerView = nullptr; ModView* modView = nullptr;
    StretchableLayoutManager split; std::unique_ptr<StretchableLayoutResizerBar> splitBar;
    Component looperArea; Viewport looperView; int layoutMode = 1; double pendingSplit = -1;
    int selected = 0;

    // top bar
    Label title, cpu, recTime, status;
    TextButton skinB, rndAllB { "RANDOM ALL" }, demoB { "DEMO" }, loopsB { "LOOPS" }, splitB { "SPLIT" }, panelB { "PANEL" }; TextButton dspB { "DSP" }, audioB { "AUDIO" }, openB { "OPEN" }, saveB { "SAVE" }, recB { "REC" }, helpB { "?" };
    Slider bpm, morph, masterGain;
    TextButton snapB[10];
    Meter masterMeter;
    // clock bar
    TextButton stochOn[2]; Slider stochRate[2], stochChaos[2]; ComboBox extIn; Slider extThresh; TextButton monoB[4];
    Label clockL, extL, monoL;

    // looper sample bookkeeping
    std::array<std::unique_ptr<gx::SampleBuffer>, 6> undo;
    std::array<String, 6> undoPath;
    std::array<String, 6> samplePath; std::array<bool, 6> sampleRaw {};

    // snapshots (10 visible buttons; click = recall, shift-click = store)
    struct Snapshot { bool valid = false; std::vector<float> params; std::vector<float> matrix; String name, text; };
    std::array<Snapshot, 10> snaps;
    struct Morph { bool active = false; std::vector<float> from, to; double t0 = 0, dur = 0; } morphState;
    std::vector<gx::Param*> allParams() const;

    // recorder
    TimeSliceThread writerThread { "recorder" };
    std::unique_ptr<AudioFormatWriter::ThreadedWriter> threaded;
    SpinLock writerLock; AudioFormatWriter::ThreadedWriter* activeWriter = nullptr;
    double recStart = 0; File recFile;

    File projectFile;
    std::unique_ptr<FileChooser> chooser;
    double sr = 48000;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
} // namespace ui
