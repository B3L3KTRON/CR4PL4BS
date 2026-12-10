#include "MainComponent.h"

namespace ui
{
static const char* kProductName = CRL_PRODUCT_NAME;

static File appDataDir()
{
    auto d = File::getSpecialLocation (File::userMusicDirectory).getChildFile (kProductName);
    d.createDirectory(); return d;
}

MainComponent::MainComponent()
{
    setLookAndFeel (&lnf);
    LookAndFeel::setDefaultLookAndFeel (&lnf);

    PropertiesFile::Options po; po.applicationName = kProductName; po.filenameSuffix = ".settings"; po.osxLibrarySubFolder = "Application Support";
    props = std::make_unique<PropertiesFile> (po);
    col::applyTheme (props->getIntValue ("skin", 0)); lnf.applyColours();

    // ------------------------------------------------------------ views
    for (int i = 0; i < 6; ++i)
    {
        auto s = std::make_unique<LooperStrip> (ctx, *engine.bank.loopers[(size_t) i], i, *this);
        looperArea.addAndMakeVisible (*s); strips.push_back (std::move (s));
    }
    addAndMakeVisible (looperArea);

    auto mv = std::make_unique<MatrixView> (ctx); matrixView = mv.get();
    auto rv = std::make_unique<RackView> (ctx, [] (const gx::Module& m) { return m.type != "looper" && m.type != "mixer" && m.category != gx::Category::Spectral; }); rackView = rv.get();
    auto sv = std::make_unique<RackView> (ctx, [] (const gx::Module& m) { return m.category == gx::Category::Spectral; }, 5); spectralView = sv.get();
    auto mx = std::make_unique<MixerView> (ctx); mixerView = mx.get();
    auto md = std::make_unique<ModView> (ctx); modView = md.get();
    tabs.addTab ("MATRIX", col::bg, mv.release(), true);
    tabs.addTab ("MODULES", col::bg, rv.release(), true);
    tabs.addTab ("SPECTRAL", col::bg, sv.release(), true);
    tabs.addTab ("MIXER", col::bg, mx.release(), true);
    tabs.addTab ("MODULATION", col::bg, md.release(), true);
    tabs.setTabBarDepth (30); tabs.setOutline (0); tabs.setIndent (4);
    addAndMakeVisible (tabs);
    ctx.onModulationChanged = [this] { if (modView) modView->rebuildList(); };

    split.setItemLayout (0, 300, -0.85, -0.56);
    split.setItemLayout (1, 6, 6, 6);
    split.setItemLayout (2, 160, -0.8, -0.48);
    splitBar = std::make_unique<StretchableLayoutResizerBar> (&split, 1, false);
    addAndMakeVisible (*splitBar);

    // ------------------------------------------------------------ top bar
    addChildComponent (title); // bounds only, the logo is painted
    for (auto* b : { &dspB, &audioB, &openB, &saveB, &recB, &helpB, &skinB }) addAndMakeVisible (b);
    skinB.setButtonText (String ("SKIN: ") + col::themeName (col::theme));
    skinB.setTooltip ("Switch the look: LAB (classic gleetchLAB style) / GRAPHITE (coloured)");
    skinB.onClick = [this] { setSkin (1 - col::theme); };
    dspB.setClickingTogglesState (true); dspB.setToggleState (true, dontSendNotification); dspB.setColour (TextButton::buttonOnColourId, col::play);
    dspB.onClick = [this] { engine.running = dspB.getToggleState(); };
    audioB.onClick = [this] { showAudioSettings(); };
    openB.onClick = [this] { openProject(); };
    saveB.onClick = [this] { saveProject (ModifierKeys::currentModifiers.isShiftDown()); };
    saveB.setTooltip ("Save project (shift-click: save as). Samples and live takes are stored next to the project.");
    recB.setColour (TextButton::buttonOnColourId, col::rec);
    recB.onClick = [this] { toggleRecording(); };
    recB.setTooltip ("Record the master output to ~/Music/" + String (kProductName) + "/Recordings (one click start, one click stop)");
    helpB.onClick = [this]
    {
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::NoIcon, String (kProductName) + " - quick guide",
            "LOOPERS: drop audio or ANY file (raw data) on a strip. Drag on the waveform = loop points, Alt/Cmd-drag = zone for random loop points, double-click = full.\n"
            "REC on an empty looper records a first take that sets the loop length and starts playing; REC on a filled looper overdubs.\n\n"
            "MATRIX: one grid for everything. Rows are outputs, columns are inputs. Click = on/off, drag up/down = level, right-click = clear.\n"
            "Every module panel also has IN <- / OUT -> boxes for quick patching.\n\n"
            "SNAPSHOTS 1-10: click = recall (morphs over MORPH time), shift-click or Shift+number = store. Number keys recall.\n\n"
            "KNOBS: right-click = MIDI learn / modulate by Mod A-D / reset. Double-click = default.\n\n"
            "KEYS: Up/Down select looper, Space play/stop, R record, Cmd+Z undo crop, Cmd+S save, Cmd+O open.");
    };

    auto setupSlider = [this] (Slider& s, double lo, double hi, double v, const String& suffix, double mid = 0)
    {
        s.setSliderStyle (Slider::LinearBar); s.setRange (lo, hi, 0.01); if (mid > 0) s.setSkewFactorFromMidPoint (mid);
        s.setValue (v, dontSendNotification); s.setTextValueSuffix (suffix);
        s.setColour (Slider::trackColourId, col::panel2); s.setColour (Slider::textBoxTextColourId, col::text);
        addAndMakeVisible (s);
    };
    setupSlider (bpm, 20, 300, 120, " BPM"); bpm.setRange (20, 300, 0.1);
    bpm.onValueChange = [this] { engine.bpm = (float) bpm.getValue(); };
    setupSlider (morph, 0, 60, 2, " s morph", 4);
    morph.setTooltip ("Snapshot morph time: continuous parameters glide to the recalled snapshot");
    setupSlider (masterGain, 0, 1.5, 0.9, "", 0.6); masterGain.setTextValueSuffix (" master");
    masterGain.onValueChange = [this] { engine.masterGain = (float) masterGain.getValue(); };
    for (int k = 0; k < 10; ++k)
    {
        snapB[k].setButtonText (String ((k + 1) % 10));
        snapB[k].setColour (TextButton::buttonOnColourId, col::violet);
        snapB[k].onClick = [this, k] { if (ModifierKeys::currentModifiers.isShiftDown()) storeSnapshot (k); else recallSnapshot (k); };
        snapB[k].setTooltip ("Snapshot " + String (k + 1) + ": click = recall, shift-click = store");
        addAndMakeVisible (snapB[k]);
    }
    addAndMakeVisible (masterMeter);
    for (auto* l : { &cpu, &recTime, &status, &clockL, &extL, &monoL }) { l->setFont (uiFont (11.f)); addAndMakeVisible (l); }
    cpu.setColour (Label::textColourId, col::dim); recTime.setColour (Label::textColourId, col::rec); status.setColour (Label::textColourId, col::dim);

    // clock bar
    clockL.setText ("STOCH CLOCKS", dontSendNotification); clockL.setColour (Label::textColourId, col::cyan);
    for (int k = 0; k < 2; ++k)
    {
        stochOn[k].setButtonText (k == 0 ? "A" : "B"); stochOn[k].setClickingTogglesState (true); stochOn[k].setToggleState (true, dontSendNotification);
        stochOn[k].setColour (TextButton::buttonOnColourId, col::cyan);
        stochOn[k].onClick = [this, k] { engine.stochClock[k].on = stochOn[k].getToggleState(); };
        addAndMakeVisible (stochOn[k]);
        setupSlider (stochRate[k], 0.05, 40, k == 0 ? 2.0 : 0.5, " Hz", 2);
        stochRate[k].onValueChange = [this, k] { engine.stochClock[k].rateHz = (float) stochRate[k].getValue(); };
        setupSlider (stochChaos[k], 0, 1, 0.5, " chaos");
        stochChaos[k].onValueChange = [this, k] { engine.stochClock[k].chaos = (float) stochChaos[k].getValue(); };
        engine.stochClock[k].rateHz = (float) stochRate[k].getValue();
    }
    extL.setText ("EXT CLOCK IN", dontSendNotification); extL.setColour (Label::textColourId, col::cyan);
    extIn.addItem ("off", 1); for (int c = 0; c < 8; ++c) extIn.addItem ("input " + String (c + 1), c + 2);
    extIn.setSelectedId (1, dontSendNotification);
    extIn.onChange = [this] { engine.extClockInput = extIn.getSelectedId() - 2; };
    addAndMakeVisible (extIn);
    setupSlider (extThresh, 0.01, 1, 0.3, " thr", 0.2);
    extThresh.onValueChange = [this] { engine.extClockThresh = (float) extThresh.getValue(); };
    monoL.setText ("MONO IN", dontSendNotification); monoL.setColour (Label::textColourId, col::dim);
    for (int k = 0; k < 4; ++k)
    {
        monoB[k].setButtonText (String (k * 2 + 1)); monoB[k].setClickingTogglesState (true);
        monoB[k].setTooltip ("Input " + String (k * 2 + 1) + " is mono: copy it to " + String (k * 2 + 2));
        monoB[k].onClick = [this, k] { engine.monoIn[k] = monoB[k].getToggleState(); };
        addAndMakeVisible (monoB[k]);
    }

    // ------------------------------------------------------------ audio + midi
    engine.prepare (48000, 512);
    std::unique_ptr<XmlElement> saved (props->getXmlValue ("audio"));
    deviceManager.initialise (8, 8, saved.get(), true);
    if (! saved)
    {
        auto setup = deviceManager.getAudioDeviceSetup(); setup.bufferSize = 256;
        deviceManager.setAudioDeviceSetup (setup, true);
    }
    for (auto& d : MidiInput::getAvailableDevices()) deviceManager.setMidiInputDeviceEnabled (d.identifier, true);
    deviceManager.addMidiInputDeviceCallback ({}, this);
    midi.onNote = [this] (int note, int) { if (auto* r = dynamic_cast<gx::Resonator*> (engine.findModule ("resonator"))) r->noteOn (note); };
    deviceManager.addAudioCallback (this);
    writerThread.startThread();

    engine.masterTap = [this] (const float* l, const float* r, int n)
    {
        const SpinLock::ScopedTryLockType sl (writerLock);
        if (sl.isLocked() && activeWriter) { const float* ch[2] = { l, r }; activeWriter->write (ch, n); }
    };

    setDefaultPatch();
    setWantsKeyboardFocus (true);
    if (auto shot = SystemStats::getEnvironmentVariable ("CRL_SCREENSHOT", {}); shot.isNotEmpty())
        Timer::callAfterDelay (2500, [this, shot]
        {
            for (int i = 0; i < 6; ++i) { auto b = gx::SampleBuffer::makeEmpty ((int) sr * 2, sr); b->length = (int) sr * 2; b->name = "demo " + std::to_string (i + 1);
                for (int k = 0; k < b->length; ++k) { const float t = (float) k / (float) sr; b->l[(size_t) k] = b->r[(size_t) k] = std::sin (t * 300.f * (float) (i + 1)) * std::exp (-std::fmod (t, 0.5f / (float) (i + 1)) * 8.f) * 0.8f; }
                post (i, std::move (b), {}, false); engine.bank.loopers[(size_t) i]->findParam ("play")->set (1); }
            engine.bank.loopers[1]->findParam ("start")->set (0.2f); engine.bank.loopers[1]->findParam ("end")->set (0.6f);
            engine.bank.loopers[2]->findParam ("rndMode")->set (1);
            const int tab = SystemStats::getEnvironmentVariable ("CRL_TAB", "0").getIntValue(); tabs.setCurrentTabIndex (tab);
            if (SystemStats::getEnvironmentVariable ("CRL_SKIN", "0").getIntValue() != col::theme) setSkin (1 - col::theme);
            // no audio device in a headless run: pump the engine by hand so buffers swap in
            for (int k = 0; k < 400; ++k) { float l[256] {}, r[256] {}; float* o[2] = { l, r }; engine.process (nullptr, 0, o, 2, 256); }
            Timer::callAfterDelay (1500, [this, shot] { auto img = createComponentSnapshot (getLocalBounds()); PNGImageFormat png; FileOutputStream fo { File (shot) }; fo.setPosition (0); fo.truncate(); png.writeImageToStream (img, fo); fo.flush(); JUCEApplication::quit(); });
        });
    setSize (1520, 980);
    startTimerHz (30);
    selectLooper (0);
}

MainComponent::~MainComponent()
{
    stopTimer();
    if (activeWriter) toggleRecording();
    deviceManager.removeAudioCallback (this);
    deviceManager.removeMidiInputDeviceCallback ({}, this);
    if (auto xml = deviceManager.createStateXml()) props->setValue ("audio", xml.get());
    props->saveIfNeeded();
    writerThread.stopThread (2000);
    setLookAndFeel (nullptr); LookAndFeel::setDefaultLookAndFeel (nullptr);
}

// Factory patch: every looper -> its own mixer channel, mixer -> master. Users get sound immediately.
void MainComponent::setDefaultPatch()
{
    engine.clearMatrix();
    for (int i = 0; i < 6; ++i)
        engine.setConnection (engine.findSource ("Looper " + std::to_string (i + 1)), engine.findDest ("Mixer Ch " + std::to_string (i + 1)), 1.f);
    engine.setConnection (engine.findSource ("Mixer Master"), 0, 1.f);
}

// ===================================================================== audio
void MainComponent::audioDeviceAboutToStart (AudioIODevice* d)
{
    sr = d->getCurrentSampleRate();
    engine.prepare (sr, jmin (512, d->getCurrentBufferSizeSamples()));
}

void MainComponent::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut, int n, const AudioIODeviceCallbackContext&)
{
    const auto t0 = Time::getHighResolutionTicks();
    engine.process (in, numIn, out, numOut, n);
    const double used = Time::highResolutionTicksToSeconds (Time::getHighResolutionTicks() - t0);
    const float load = (float) (used / (n / sr));
    engine.cpuLoad = engine.cpuLoad.load() * 0.95f + load * 0.05f;
}

// ===================================================================== layout
void MainComponent::paint (Graphics& g)
{
    g.fillAll (col::bg);
    g.setColour (col::frame.withAlpha (0.5f)); g.fillRect (0, 44, getWidth(), 1); g.fillRect (0, 76, getWidth(), 1);

    // bracket logo in the spirit of "[gleetch LAB]": [ CR4P L4BS ]
    auto r = title.getBounds().toFloat();
    const String name (kProductName);
    const String small = name.substring (0, name.length() / 2), big = name.substring (name.length() / 2);
    const Font br = headFont (r.getHeight() + 4.f), bigF = headFont (r.getHeight()), smallF = headFont (10.f).withExtraKerningFactor (0.3f);
    const float base = r.getBottom() - 3.f;
    float x = r.getX();
    auto put = [&] (const Font& f, const String& t, float y) { g.setFont (f); g.drawSingleLineText (t, (int) x, (int) y); x += (float) GlyphArrangement::getStringWidthInt (f, t) + 3.f; };
    g.setColour (col::text);
    put (br, "[", base + 2.f); put (smallF, small, base); put (bigF, big, base); put (br, "]", base + 2.f);
}

void MainComponent::resized()
{
    auto b = getLocalBounds();
    auto row1 = b.removeFromTop (44).reduced (6, 7);
    title.setBounds (row1.removeFromLeft (170).reduced (4, 2));
    dspB.setBounds (row1.removeFromLeft (52).reduced (2, 0)); audioB.setBounds (row1.removeFromLeft (64).reduced (2, 0));
    openB.setBounds (row1.removeFromLeft (60).reduced (2, 0)); saveB.setBounds (row1.removeFromLeft (60).reduced (2, 0));
    helpB.setBounds (row1.removeFromLeft (30).reduced (2, 0));
    row1.removeFromLeft (10); bpm.setBounds (row1.removeFromLeft (110).reduced (2, 0));
    morph.setBounds (row1.removeFromLeft (110).reduced (2, 0)); row1.removeFromLeft (6);
    for (auto& s : snapB) s.setBounds (row1.removeFromLeft (30).reduced (1, 0));
    masterMeter.setBounds (row1.removeFromRight (90).reduced (2, 4));
    masterGain.setBounds (row1.removeFromRight (110).reduced (2, 0));
    recTime.setBounds (row1.removeFromRight (70)); recB.setBounds (row1.removeFromRight (60).reduced (2, 0));
    cpu.setBounds (row1.removeFromRight (90));
    auto row2 = b.removeFromTop (32).reduced (6, 5);
    clockL.setBounds (row2.removeFromLeft (96));
    for (int k = 0; k < 2; ++k)
    {
        stochOn[k].setBounds (row2.removeFromLeft (26).reduced (1, 0));
        stochRate[k].setBounds (row2.removeFromLeft (96).reduced (2, 0)); stochChaos[k].setBounds (row2.removeFromLeft (96).reduced (2, 0));
        row2.removeFromLeft (8);
    }
    extL.setBounds (row2.removeFromLeft (92)); extIn.setBounds (row2.removeFromLeft (90).reduced (2, 0)); extThresh.setBounds (row2.removeFromLeft (80).reduced (2, 0));
    row2.removeFromLeft (12); monoL.setBounds (row2.removeFromLeft (60));
    for (auto& m : monoB) m.setBounds (row2.removeFromLeft (26).reduced (1, 0));
    row2.removeFromLeft (12); skinB.setBounds (row2.removeFromRight (120).reduced (2, 0)); status.setBounds (row2);

    b.reduce (4, 4);
    Component* comps[] = { &looperArea, splitBar.get(), &tabs };
    split.layOutComponents (comps, 3, b.getX(), b.getY(), b.getWidth(), b.getHeight(), true, true);
    const int h = looperArea.getHeight() / 6;
    for (int i = 0; i < 6; ++i) strips[(size_t) i]->setBounds (0, i * h, looperArea.getWidth(), h - 3);
}

bool MainComponent::keyPressed (const KeyPress& k)
{
    const auto c = k.getKeyCode(); const auto mods = k.getModifiers();
    if (mods.isCommandDown() && (c == 'S' || c == 's')) { saveProject (mods.isShiftDown()); return true; }
    if (mods.isCommandDown() && (c == 'O' || c == 'o')) { openProject(); return true; }
    if (mods.isCommandDown() && (c == 'Z' || c == 'z')) { undoLoop (selected); return true; }
    // number row: recall / shift = store (works with shifted symbols too)
    const String shifted = "!@#$%^&*()";
    for (int n = 0; n < 10; ++n)
    {
        const juce_wchar digit = (juce_wchar) ('0' + (n + 1) % 10);
        if (c == digit || k.getTextCharacter() == digit) { if (mods.isShiftDown()) storeSnapshot (n); else recallSnapshot (n); return true; }
        if (k.getTextCharacter() == shifted[n]) { storeSnapshot (n); return true; }
    }
    if (c == KeyPress::upKey)   { selectLooper ((selected + 5) % 6); return true; }
    if (c == KeyPress::downKey) { selectLooper ((selected + 1) % 6); return true; }
    auto& lp = *engine.bank.loopers[(size_t) selected];
    if (c == KeyPress::spaceKey) { auto* p = lp.findParam ("play"); p->set (p->get() > 0.5f ? 0.f : 1.f); return true; }
    if (c == 'R' || c == 'r')    { auto* p = lp.findParam ("rec");  p->set (p->get() > 0.5f ? 0.f : 1.f); return true; }
    return false;
}

void MainComponent::setSkin (int t)
{
    const int from = col::theme; if (t == from) return;
    col::applyTheme (t); lnf.applyColours();
    retint (*this, from, t);
    for (int i = 0; i < tabs.getNumTabs(); ++i) tabs.setTabBackgroundColour (i, col::bg);
    sendLookAndFeelChange();
    skinB.setButtonText (String ("SKIN: ") + col::themeName (t));
    props->setValue ("skin", t); props->saveIfNeeded();
    repaint();
}

void MainComponent::selectLooper (int k)
{
    selected = k;
    for (int i = 0; i < 6; ++i) strips[(size_t) i]->setSelected (i == k);
}

// ===================================================================== timer
void MainComponent::timerCallback()
{
    // hand old sample buffers back for deletion (never freed on the audio thread)
    for (auto* lp : engine.bank.loopers) lp->slot().collectGarbage();

    for (auto& s : strips) s->refresh();
    if (auto* c = tabs.getCurrentContentComponent())
    {
        if (c == matrixView) matrixView->refresh();
        else if (c == rackView) rackView->refresh();
        else if (c == spectralView) spectralView->refresh();
        else if (c == mixerView) mixerView->refresh();
        else if (c == modView) modView->refresh();
    }
    masterMeter.set (engine.masterMeter[0], engine.masterMeter[1]);
    cpu.setText ("CPU " + String (roundToInt (engine.cpuLoad.load() * 100)) + "%", dontSendNotification);
    if (activeWriter) recTime.setText (String (Time::getMillisecondCounterHiRes() * 0.001 - recStart, 1) + " s", dontSendNotification);
    status.setText (midi.learnTarget.load() ? "MIDI LEARN: move a controller..." : (projectFile.existsAsFile() ? projectFile.getFileName() : String ("untitled project")), dontSendNotification);
    status.setColour (Label::textColourId, midi.learnTarget.load() ? col::green : col::dim);
    for (int k = 0; k < 10; ++k) snapB[k].setToggleState (snaps[(size_t) k].valid, dontSendNotification);

    // snapshot morph
    if (morphState.active)
    {
        auto ps = allParams();
        const double t = morphState.dur <= 0 ? 1.0 : jlimit (0.0, 1.0, (Time::getMillisecondCounterHiRes() * 0.001 - morphState.t0) / morphState.dur);
        const float e = (float) (t * t * (3 - 2 * t));
        for (size_t i = 0; i < ps.size() && i < morphState.to.size(); ++i)
            if (ps[i]->kind == gx::Param::Kind::Continuous) ps[i]->set (morphState.from[i] + (morphState.to[i] - morphState.from[i]) * e);
        if (t >= 1.0) morphState.active = false;
    }
}

// ===================================================================== snapshots
std::vector<gx::Param*> MainComponent::allParams() const
{
    std::vector<gx::Param*> v;
    for (auto& m : engine.modules) for (auto& p : m->params) v.push_back (p.get());
    return v;
}

void MainComponent::storeSnapshot (int k)
{
    auto& s = snaps[(size_t) k]; s.params.clear(); s.matrix.clear();
    for (auto* p : allParams()) s.params.push_back (p->get());
    for (int a = 0; a < engine.numSources(); ++a) for (int d = 0; d < engine.numDests(); ++d) s.matrix.push_back (engine.getConnection (a, d));
    s.valid = true;
}

void MainComponent::recallSnapshot (int k)
{
    auto& s = snaps[(size_t) k]; if (! s.valid) return;
    auto ps = allParams();
    morphState.from.clear(); morphState.to = s.params;
    for (size_t i = 0; i < ps.size() && i < s.params.size(); ++i)
    {
        morphState.from.push_back (ps[i]->get());
        // discrete parameters switch immediately (never re-trigger record)
        if (ps[i]->kind == gx::Param::Kind::Choice || (ps[i]->kind == gx::Param::Kind::Toggle && ps[i]->id != "rec")) ps[i]->set (s.params[i]);
    }
    morphState.t0 = Time::getMillisecondCounterHiRes() * 0.001; morphState.dur = morph.getValue(); morphState.active = true;
    size_t i = 0;
    for (int a = 0; a < engine.numSources(); ++a) for (int d = 0; d < engine.numDests(); ++d, ++i) if (i < s.matrix.size()) engine.setConnection (a, d, s.matrix[i]);
}

// ===================================================================== loopers
void MainComponent::post (int looper, std::unique_ptr<gx::SampleBuffer> b, const String& path, bool raw)
{
    samplePath[(size_t) looper] = path; sampleRaw[(size_t) looper] = raw;
    engine.bank.loopers[(size_t) looper]->slot().post (std::move (b));
}

std::unique_ptr<gx::SampleBuffer> MainComponent::copyCurrent (int looper) const
{
    auto* cur = engine.bank.loopers[(size_t) looper]->buffer();
    if (! cur) return nullptr;
    auto c = std::make_unique<gx::SampleBuffer>(); *c = *cur; return c;
}

void MainComponent::loadAudio (int looper, const File& f)
{
    AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f));
    if (! r) { status.setText ("cannot read " + f.getFileName(), dontSendNotification); return; }
    const int len = (int) jmin<int64> (r->lengthInSamples, (int64) (r->sampleRate * 60 * 20)); // max 20 min
    AudioBuffer<float> tmp ((int) jmax (1u, r->numChannels), len);
    r->read (&tmp, 0, len, 0, true, true);
    auto b = gx::SampleBuffer::makeEmpty (jmax (len, (int) (sr * 2)), r->sampleRate);
    for (int i = 0; i < len; ++i) { b->l[(size_t) i] = tmp.getSample (0, i); b->r[(size_t) i] = tmp.getSample (jmin (1, tmp.getNumChannels() - 1), i); }
    b->length = len; b->name = f.getFileNameWithoutExtension().toStdString();
    undo[(size_t) looper] = copyCurrent (looper); undoPath[(size_t) looper] = samplePath[(size_t) looper];
    auto& lp = *engine.bank.loopers[(size_t) looper];
    for (auto* id : { "start", "viewStart" }) lp.findParam (id)->set (0);
    for (auto* id : { "end", "viewEnd" }) lp.findParam (id)->set (1);
    post (looper, std::move (b), f.getFullPathName(), false);
    selectLooper (looper);
}

// Gleetchlab "Data Recorder": any file's bytes become a waveform
void MainComponent::loadRawData (int looper, const File& f)
{
    MemoryBlock mb; if (! f.loadFileAsData (mb) || mb.getSize() == 0) return;
    const int len = (int) jmin<size_t> (mb.getSize() / 2, (size_t) (sr * 120));
    auto b = gx::SampleBuffer::makeEmpty (jmax (len, 1024), sr);
    auto* bytes = static_cast<const uint8*> (mb.getData());
    for (int i = 0; i < len; ++i)
    {
        const int16 v = (int16) (bytes[i * 2] | (bytes[i * 2 + 1] << 8));
        b->l[(size_t) i] = (float) v / 32768.f * 0.7f;
        b->r[(size_t) i] = ((float) bytes[i * 2] / 127.5f - 1.f) * 0.5f; // right = 8-bit reading for stereo difference
    }
    b->length = len; b->name = (f.getFileName() + " [data]").toStdString();
    undo[(size_t) looper] = copyCurrent (looper); undoPath[(size_t) looper] = samplePath[(size_t) looper];
    post (looper, std::move (b), f.getFullPathName(), true);
}

void MainComponent::chooseFile (int looper, bool raw)
{
    chooser = std::make_unique<FileChooser> (raw ? "Any file to turn into sound" : "Load audio", File(), raw ? "*" : "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this, looper, raw] (const FileChooser& fc)
    {
        auto f = fc.getResult(); if (! f.existsAsFile()) return;
        if (raw) loadRawData (looper, f); else loadAudio (looper, f);
    });
}

static bool writeWav (const File& f, const gx::SampleBuffer& b, int from, int to)
{
    f.deleteFile();
    std::unique_ptr<OutputStream> os (f.createOutputStream()); if (! os) return false;
    WavAudioFormat wav;
    auto writer = wav.createWriterFor (os, AudioFormatWriterOptions{}.withSampleRate (b.sourceRate).withNumChannels (2).withBitsPerSample (24));
    if (! writer) return false;
    const float* ch[2] = { b.l.data() + from, b.r.data() + from };
    return writer->writeFromFloatArrays (ch, 2, to - from);
}

void MainComponent::writeLoop (int looper)
{
    auto* b = engine.bank.loopers[(size_t) looper]->buffer(); if (! b || b->length < 2) return;
    chooser = std::make_unique<FileChooser> ("Write loop", appDataDir().getChildFile ("loop" + String (looper + 1) + ".wav"), "*.wav");
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting, [this, looper] (const FileChooser& fc)
    {
        auto f = fc.getResult(); if (f == File()) return;
        auto copy = copyCurrent (looper); auto& lp = *engine.bank.loopers[(size_t) looper];
        const float s = jmin (lp.findParam ("start")->get(), lp.findParam ("end")->get()), e = jmax (lp.findParam ("start")->get(), lp.findParam ("end")->get());
        writeWav (f.withFileExtension ("wav"), *copy, (int) (s * copy->length), jmax ((int) (s * copy->length) + 1, (int) (e * copy->length)));
    });
}

void MainComponent::cropLoop (int looper)
{
    auto cur = copyCurrent (looper); if (! cur || cur->length < 64) return;
    auto& lp = *engine.bank.loopers[(size_t) looper];
    const float s = jmin (lp.findParam ("start")->get(), lp.findParam ("end")->get()), e = jmax (lp.findParam ("start")->get(), lp.findParam ("end")->get());
    const int a = (int) (s * cur->length), z = jmax (a + 64, (int) (e * cur->length));
    auto b = gx::SampleBuffer::makeEmpty (z - a, cur->sourceRate);
    std::copy (cur->l.begin() + a, cur->l.begin() + z, b->l.begin()); std::copy (cur->r.begin() + a, cur->r.begin() + z, b->r.begin());
    b->length = z - a; b->name = cur->name + " (crop)";
    undo[(size_t) looper] = std::move (cur); undoPath[(size_t) looper] = samplePath[(size_t) looper];
    for (auto* id : { "start", "viewStart" }) lp.findParam (id)->set (0);
    for (auto* id : { "end", "viewEnd" }) lp.findParam (id)->set (1);
    post (looper, std::move (b), {}, false);
}

void MainComponent::undoLoop (int looper)
{
    if (! undo[(size_t) looper]) return;
    auto redo = copyCurrent (looper); const String redoPath = samplePath[(size_t) looper];
    post (looper, std::move (undo[(size_t) looper]), undoPath[(size_t) looper], false);
    undo[(size_t) looper] = std::move (redo); undoPath[(size_t) looper] = redoPath; // undo again = redo
}

void MainComponent::newEmpty (int looper, double seconds)
{
    undo[(size_t) looper] = copyCurrent (looper); undoPath[(size_t) looper] = samplePath[(size_t) looper];
    auto b = gx::SampleBuffer::makeEmpty ((int) (sr * jmax (120.0, seconds)), sr);
    b->length = (int) (sr * seconds); b->name = seconds > 0 ? "new " + std::to_string ((int) seconds) + " s" : "empty";
    post (looper, std::move (b), {}, false);
}

// ===================================================================== recorder
void MainComponent::toggleRecording()
{
    if (activeWriter)
    {
        { const SpinLock::ScopedLockType sl (writerLock); activeWriter = nullptr; }
        threaded.reset();
        recB.setToggleState (false, dontSendNotification);
        recTime.setText ({}, dontSendNotification);
        status.setText ("saved " + recFile.getFileName(), dontSendNotification);
        return;
    }
    auto dir = appDataDir().getChildFile ("Recordings"); dir.createDirectory();
    recFile = dir.getChildFile (String (kProductName) + "_" + Time::getCurrentTime().formatted ("%Y-%m-%d_%H-%M-%S") + ".wav");
    std::unique_ptr<OutputStream> os (recFile.createOutputStream());
    if (! os) return;
    WavAudioFormat wav;
    if (auto w = wav.createWriterFor (os, AudioFormatWriterOptions{}.withSampleRate (sr).withNumChannels (2).withBitsPerSample (24)))
    {
        threaded = std::make_unique<AudioFormatWriter::ThreadedWriter> (w.release(), writerThread, 1 << 17);
        recStart = Time::getMillisecondCounterHiRes() * 0.001;
        const SpinLock::ScopedLockType sl (writerLock); activeWriter = threaded.get();
        recB.setToggleState (true, dontSendNotification);
    }
}

void MainComponent::showAudioSettings()
{
    auto sel = std::make_unique<AudioDeviceSelectorComponent> (deviceManager, 0, 8, 0, 8, true, true, true, false);
    sel->setSize (520, 460);
    DialogWindow::LaunchOptions o; o.content.setOwned (sel.release()); o.dialogTitle = "Audio & MIDI";
    o.dialogBackgroundColour = col::panel; o.useNativeTitleBar = true; o.resizable = false;
    o.launchAsync();
}

// ===================================================================== project
var MainComponent::toJson()
{
    DynamicObject::Ptr root = new DynamicObject();
    root->setProperty ("app", kProductName); root->setProperty ("version", 1);
    root->setProperty ("bpm", engine.bpm.load()); root->setProperty ("ramp", engine.rampMs.load()); root->setProperty ("master", engine.masterGain.load());
    root->setProperty ("morph", morph.getValue());
    DynamicObject::Ptr mods = new DynamicObject();
    for (auto& m : engine.modules)
    {
        DynamicObject::Ptr o = new DynamicObject();
        for (auto& p : m->params) if (p->kind != gx::Param::Kind::Trigger && p->id != "rec") o->setProperty (Identifier (p->id), p->get());
        o->setProperty ("_enabled", m->enabled.load());
        mods->setProperty (Identifier (String (m->name).replaceCharacter (' ', '_')), var (o.get()));
    }
    root->setProperty ("modules", var (mods.get()));
    Array<var> mat;
    for (int s = 0; s < engine.numSources(); ++s) for (int d = 0; d < engine.numDests(); ++d)
        if (const float g = engine.getConnection (s, d); g > 0) mat.add (Array<var> { String (engine.sourceName (s)), String (engine.destName (d)), g });
    root->setProperty ("matrix", mat);
    Array<var> msrc, mslots;
    for (auto& m : engine.modSrc) msrc.add (Array<var> { m.kind.load(), m.rateHz.load(), m.clockSrc.load(), m.clockDiv.load() });
    for (auto& s : engine.modSlots)
        if (s.source.load() >= 0 && s.module.load() >= 0)
        {
            auto& m = *engine.modules[(size_t) s.module.load()];
            mslots.add (Array<var> { s.source.load(), String (m.name), String (m.params[(size_t) s.param.load()]->id), s.depth.load() });
        }
    root->setProperty ("modSources", msrc); root->setProperty ("modSlots", mslots);
    Array<var> clocks; for (auto& c : engine.stochClock) clocks.add (Array<var> { c.on.load(), c.rateHz.load(), c.chaos.load() });
    root->setProperty ("stochClocks", clocks);
    Array<var> midiMap;
    { const SpinLock::ScopedLockType sl (midi.lock); for (auto& e : midi.entries) midiMap.add (Array<var> { e.channel, e.cc, e.moduleType, e.paramId }); }
    root->setProperty ("midi", midiMap);
    Array<var> sn;
    for (auto& s : snaps)
    {
        DynamicObject::Ptr o = new DynamicObject(); o->setProperty ("valid", s.valid);
        if (s.valid)
        {
            MemoryBlock a (s.params.data(), s.params.size() * sizeof (float)), b (s.matrix.data(), s.matrix.size() * sizeof (float));
            o->setProperty ("p", a.toBase64Encoding()); o->setProperty ("m", b.toBase64Encoding());
        }
        sn.add (var (o.get()));
    }
    root->setProperty ("snapshots", sn);
    return var (root.get());
}

void MainComponent::saveProject (bool saveAs)
{
    auto doSave = [this] (File f)
    {
        f = f.withFileExtension ("cr4pl4bs");
        // collect samples: live takes / cropped buffers are written next to the project
        auto sampleDir = f.getSiblingFile (f.getFileNameWithoutExtension() + "_samples"); sampleDir.createDirectory();
        Array<var> samples;
        for (int i = 0; i < 6; ++i)
        {
            auto* b = engine.bank.loopers[(size_t) i]->buffer();
            String path = samplePath[(size_t) i];
            if (b && b->length > 1 && (path.isEmpty() || ! File (path).existsAsFile()))
            {
                auto copy = copyCurrent (i);
                auto wf = sampleDir.getChildFile ("looper" + String (i + 1) + ".wav");
                if (writeWav (wf, *copy, 0, copy->length)) { path = wf.getFullPathName(); samplePath[(size_t) i] = path; sampleRaw[(size_t) i] = false; }
            }
            samples.add (Array<var> { path, sampleRaw[(size_t) i] });
        }
        auto json = toJson(); json.getDynamicObject()->setProperty ("samples", samples);
        if (f.replaceWithText (JSON::toString (json))) { projectFile = f; status.setText ("saved " + f.getFileName(), dontSendNotification); }
    };
    if (! saveAs && projectFile.existsAsFile()) { doSave (projectFile); return; }
    chooser = std::make_unique<FileChooser> ("Save project", appDataDir().getChildFile ("project.cr4pl4bs"), "*.cr4pl4bs");
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting, [doSave] (const FileChooser& fc)
    { if (fc.getResult() != File()) doSave (fc.getResult()); });
}

void MainComponent::openProject()
{
    chooser = std::make_unique<FileChooser> ("Open project", appDataDir(), "*.cr4pl4bs");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc)
    { if (fc.getResult().existsAsFile()) loadProjectFile (fc.getResult()); });
}

bool MainComponent::loadProjectFile (const File& f)
{
    auto v = JSON::parse (f); if (! v.isObject()) return false;
    fromJson (v, f.getParentDirectory()); projectFile = f; return true;
}

void MainComponent::fromJson (const var& v, const File&)
{
    engine.bpm = (float) v.getProperty ("bpm", 120.0); bpm.setValue (engine.bpm.load(), dontSendNotification);
    engine.rampMs = (float) v.getProperty ("ramp", 50.0);
    engine.masterGain = (float) v.getProperty ("master", 0.9); masterGain.setValue (engine.masterGain.load(), dontSendNotification);
    morph.setValue ((double) v.getProperty ("morph", 2.0), dontSendNotification);
    if (auto* mods = v.getProperty ("modules", var()).getDynamicObject())
        for (auto& m : engine.modules)
            if (auto* o = mods->getProperty (Identifier (String (m->name).replaceCharacter (' ', '_'))).getDynamicObject())
            {
                for (auto& p : m->params) if (o->hasProperty (Identifier (p->id))) p->set ((float) o->getProperty (Identifier (p->id)));
                m->enabled = (bool) o->getProperty ("_enabled");
            }
    engine.clearMatrix();
    if (auto* mat = v.getProperty ("matrix", var()).getArray())
        for (auto& c : *mat)
            if (c.isArray() && c.size() == 3)
                engine.setConnection (engine.findSource (c[0].toString().toStdString()), engine.findDest (c[1].toString().toStdString()), (float) c[2]);
    if (auto* ms = v.getProperty ("modSources", var()).getArray())
        for (int k = 0; k < jmin (ms->size(), gx::Engine::kModSources); ++k)
        { const var a = (*ms)[k]; engine.modSrc[k].kind = (int) a[0]; engine.modSrc[k].rateHz = (float) a[1]; engine.modSrc[k].clockSrc = (int) a[2]; engine.modSrc[k].clockDiv = (int) a[3]; }
    for (auto& s : engine.modSlots) { s.source = -1; s.module = -1; s.param = -1; }
    if (auto* sl = v.getProperty ("modSlots", var()).getArray())
        for (auto& a : *sl)
            for (auto& m : engine.modules)
                if (String (m->name) == a[1].toString())
                    if (auto* p = m->findParam (a[2].toString().toStdString())) ctx.addModulation (m.get(), p, (int) a[0], (float) a[3]);
    if (auto* cl = v.getProperty ("stochClocks", var()).getArray())
        for (int k = 0; k < jmin (2, cl->size()); ++k)
        {
            const var a = (*cl)[k]; engine.stochClock[k].on = (bool) a[0]; engine.stochClock[k].rateHz = (float) a[1]; engine.stochClock[k].chaos = (float) a[2];
            stochOn[k].setToggleState ((bool) a[0], dontSendNotification); stochRate[k].setValue ((double) a[1], dontSendNotification); stochChaos[k].setValue ((double) a[2], dontSendNotification);
        }
    { const SpinLock::ScopedLockType sl (midi.lock); midi.entries.clear(); }
    if (auto* mm = v.getProperty ("midi", var()).getArray())
        for (auto& a : *mm)
            if (auto* m = engine.findModule (a[2].toString().toStdString()))
                if (auto* p = m->findParam (a[3].toString().toStdString()))
                { const SpinLock::ScopedLockType sl (midi.lock); midi.entries.push_back ({ (int) a[0], (int) a[1], p, a[2].toString(), a[3].toString() }); }
    if (auto* sn = v.getProperty ("snapshots", var()).getArray())
        for (int k = 0; k < jmin (10, sn->size()); ++k)
        {
            const var o = (*sn)[k]; auto& s = snaps[(size_t) k]; s.valid = (bool) o.getProperty ("valid", false);
            if (! s.valid) continue;
            MemoryBlock a, b; a.fromBase64Encoding (o.getProperty ("p", "").toString()); b.fromBase64Encoding (o.getProperty ("m", "").toString());
            s.params.assign ((const float*) a.getData(), (const float*) a.getData() + a.getSize() / sizeof (float));
            s.matrix.assign ((const float*) b.getData(), (const float*) b.getData() + b.getSize() / sizeof (float));
        }
    if (auto* smp = v.getProperty ("samples", var()).getArray())
        for (int i = 0; i < jmin (6, smp->size()); ++i)
        {
            const String path = (*smp)[i][0].toString(); const bool raw = (bool) (*smp)[i][1];
            if (path.isNotEmpty() && File (path).existsAsFile())
            {
                // keep the loop points from the project (loadAudio resets them)
                auto& lp = *engine.bank.loopers[(size_t) i];
                float keep[4]; const char* ids[4] = { "start", "end", "viewStart", "viewEnd" };
                for (int k = 0; k < 4; ++k) keep[k] = lp.findParam (ids[k])->get();
                if (raw) loadRawData (i, File (path)); else loadAudio (i, File (path));
                for (int k = 0; k < 4; ++k) lp.findParam (ids[k])->set (keep[k]);
                undo[(size_t) i].reset();
            }
        }
    if (modView) modView->rebuildList();
}
} // namespace ui
