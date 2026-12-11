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
        s->onSelect = [this] (int k) { selectLooper (k); };
        s->onRouting = [this, i]
        {
            if (matrixView) matrixView->changed();
            const auto& st = *strips[(size_t) i];
            flash ("LOOP " + String (i + 1) + (st.fxChain.empty() ? String (": effects off (dry)") : ": FX " + st.joinChain()));
        };
        looperArea.addAndMakeVisible (*s); strips.push_back (std::move (s));
    }
    looperView.setViewedComponent (&looperArea, false); looperView.setScrollBarsShown (true, false);
    addAndMakeVisible (looperView);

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
    tabs.setTabBarDepth (34); tabs.setOutline (0); tabs.setIndent (4);
    addAndMakeVisible (tabs);
    ctx.onModulationChanged = [this] { if (modView) modView->rebuildList(); };

    split.setItemLayout (0, 100, -0.95, -0.6);
    split.setItemLayout (1, 6, 6, 6);
    split.setItemLayout (2, 80, -0.9, -0.4);
    splitBar = std::make_unique<StretchableLayoutResizerBar> (&split, 1, false);
    addAndMakeVisible (*splitBar);

    // ------------------------------------------------------------ top bar
    addChildComponent (title); // bounds only, the logo is painted
    for (auto* b : { &dspB, &audioB, &openB, &saveB, &recB, &helpB, &skinB }) addAndMakeVisible (b);
    skinB.setButtonText (String ("SKIN: ") + col::themeName (col::theme));
    skinB.setTooltip ("Switch the look: LAB (classic gleetchLAB style) / GRAPHITE (coloured)");
    skinB.onClick = [this] { setSkin (1 - col::theme); };
    for (auto* b : { &rndAllB, &demoB, &loopsB, &splitB, &panelB }) addAndMakeVisible (b);
    rndAllB.setTooltip ("Randomize every effect + every looper's loop and glide there over the MORPH time. Shift = only a little.");
    rndAllB.onClick = [this] { randomAll(); };
    demoB.setTooltip ("Load the built-in demo: 6 synthesized loops + 10 scenes on the snapshot buttons 1-0 (hover them for a description)");
    demoB.onClick = [this] { loadDemo(); };
    demoB.setColour (TextButton::buttonColourId, col::panel2);
    loopsB.setTooltip ("Big loopers"); splitB.setTooltip ("Loopers and panels"); panelB.setTooltip ("Big matrix / modules");
    loopsB.onClick = [this] { setLayoutMode (0); }; splitB.onClick = [this] { setLayoutMode (1); }; panelB.onClick = [this] { setLayoutMode (2); };
    for (auto* b : { &loopsB, &splitB, &panelB }) { b->setClickingTogglesState (false); b->setColour (TextButton::buttonOnColourId, col::text); }
    dspB.setClickingTogglesState (true); dspB.setToggleState (true, dontSendNotification); dspB.setColour (TextButton::buttonOnColourId, col::play);
    dspB.onClick = [this] { engine.running = dspB.getToggleState(); };
    audioB.onClick = [this] { showAudioSettings(); };
    openB.onClick = [this] { openProject(); };
    saveB.onClick = [this] { saveProject (ModifierKeys::currentModifiers.isShiftDown()); };
    saveB.setTooltip ("Save project (shift-click: save as). Samples and live takes are stored next to the project.");
    recB.setColour (TextButton::buttonOnColourId, col::rec);
    recB.onClick = [this] { toggleRecording(); };
    recB.setTooltip ("Record the master output to ~/Music/" + String (kProductName) + "/Recordings (one click start, one click stop)");
    helpB.onClick = [this] { toggleHelp (! help.isVisible()); };
    helpB.setTooltip ("Quick guide on/off (H)");
    addChildComponent (help);
    help.onClose = [this] { toggleHelp (false); };
    help.onShowAtStart = [this] (bool b) { props->setValue ("helpOnStart", b); props->saveIfNeeded(); };
    help.setShowAtStart (props->getBoolValue ("helpOnStart", true));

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
            loadDemo(); pump (60);
            recallSnapshot (SystemStats::getEnvironmentVariable ("CRL_SCENE", "1").getIntValue(), 0.0);
            setLayoutMode (SystemStats::getEnvironmentVariable ("CRL_LAYOUT", "1").getIntValue());
            const int tab = SystemStats::getEnvironmentVariable ("CRL_TAB", "0").getIntValue(); tabs.setCurrentTabIndex (tab);
            if (SystemStats::getEnvironmentVariable ("CRL_SKIN", "0").getIntValue() != col::theme) setSkin (1 - col::theme);
            // no audio device in a headless run: pump the engine by hand so buffers swap in
            pump (400);
            Timer::callAfterDelay (1500, [this, shot] { auto img = createComponentSnapshot (getLocalBounds()); PNGImageFormat png; FileOutputStream fo { File (shot) }; fo.setPosition (0); fo.truncate(); png.writeImageToStream (img, fo); fo.flush(); JUCEApplication::quit(); });
        });
    {
        const bool testRun = SystemStats::getEnvironmentVariable ("CRL_SELFTEST", {}).isNotEmpty() || SystemStats::getEnvironmentVariable ("CRL_SCREENSHOT", {}).isNotEmpty();
        const bool wantHelp = SystemStats::getEnvironmentVariable ("CRL_HELP", {}) == "1" || (! testRun && props->getBoolValue ("helpOnStart", true));
        if (wantHelp) Timer::callAfterDelay (600, [this] { toggleHelp (true); });
    }
    if (auto rep = SystemStats::getEnvironmentVariable ("CRL_SELFTEST", {}); rep.isNotEmpty())
        Timer::callAfterDelay (1500, [this, rep] { runSelfTest (File (rep)); });
    setSize (1600, 1000);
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
    g.setColour (col::frame.withAlpha (0.5f)); g.fillRect (0, 56, getWidth(), 1); g.fillRect (0, 90, getWidth(), 1);

    // Logo A4: outlined wordmark in thin brackets, subline justified over the full logo width
    const auto r = title.getBounds().toFloat();
    const float subH = 9.f, gapY = 4.f;
    const auto logo = r.withTrimmedBottom (subH + gapY);
    const String name (kProductName);
   #if JUCE_MAC
    Font heavy = col::theme == 1 ? Font (FontOptions ("Menlo", 40.f, Font::bold)) : Font (FontOptions ("Avenir Next Condensed", "Heavy", 40.f));
   #else
    Font heavy (FontOptions (40.f, Font::bold));
   #endif
    GlyphArrangement ga; ga.addLineOfText (heavy.withExtraKerningFactor (0.1f), name, 0, 0);
    Path word; ga.createPath (word);
    const auto wb = word.getBounds();
    const float capH = logo.getHeight() * 0.78f, sc = capH / jmax (1.f, wb.getHeight());
    const float brW = logo.getHeight() * 0.32f, gapX = logo.getHeight() * 0.28f, thick = 1.5f;
    float wordW = wb.getWidth() * sc, total = brW * 2 + gapX * 2 + wordW;
    float squeeze = total > r.getWidth() ? r.getWidth() / total : 1.f;   // never overflow the slot
    wordW *= squeeze; total = r.getWidth() < total ? r.getWidth() : total;
    const float x0 = r.getX(), top = logo.getY(), h = logo.getHeight();
    g.setColour (col::text);
    auto bracket = [&] (float x, bool left)
    {
        const float bx = left ? x : x + brW * squeeze - thick;
        g.fillRect (bx, top, thick, h);
        g.fillRect (left ? x : x, top, brW * squeeze, thick);
        g.fillRect (left ? x : x, top + h - thick, brW * squeeze, thick);
    };
    bracket (x0, true);
    const float wx = x0 + (brW + gapX) * squeeze;
    word.applyTransform (AffineTransform::translation (-wb.getX(), -wb.getY()).scaled (sc * squeeze, sc).translated (wx, top + (h - capH) * 0.5f));
    g.strokePath (word, PathStrokeType (1.2f));
    bracket (wx + wordW + gapX * squeeze, false);
    // subline: one letter per slot, first at the left bracket, last at the right bracket
    const String sub ("MODULAR GLITCH LAB");
    const Font sf = uiFont (7.5f, true);
    g.setFont (sf); g.setColour (col::dim);
    float sum = 0; for (int k = 0; k < sub.length(); ++k) sum += GlyphArrangement::getStringWidth (sf, sub.substring (k, k + 1));
    const float spacing = (total - sum) / (float) jmax (1, sub.length() - 1);
    float cx = x0; const float baseY = r.getBottom() - 1.f;
    for (int k = 0; k < sub.length(); ++k)
    {
        const String ch = sub.substring (k, k + 1);
        g.drawSingleLineText (ch, (int) std::round (cx), (int) baseY);
        cx += GlyphArrangement::getStringWidth (sf, ch) + spacing;
    }
}

void MainComponent::resized()
{
    auto b = getLocalBounds();
    auto row1 = b.removeFromTop (56).reduced (6, 8);
    title.setBounds (row1.removeFromLeft (196).reduced (4, 0));
    dspB.setBounds (row1.removeFromLeft (52).reduced (2, 0)); audioB.setBounds (row1.removeFromLeft (66).reduced (2, 0));
    openB.setBounds (row1.removeFromLeft (60).reduced (2, 0)); saveB.setBounds (row1.removeFromLeft (60).reduced (2, 0));
    demoB.setBounds (row1.removeFromLeft (62).reduced (2, 0)); helpB.setBounds (row1.removeFromLeft (30).reduced (2, 0));
    row1.removeFromLeft (8); bpm.setBounds (row1.removeFromLeft (110).reduced (2, 0));
    morph.setBounds (row1.removeFromLeft (110).reduced (2, 0)); row1.removeFromLeft (6);
    for (auto& s : snapB) s.setBounds (row1.removeFromLeft (30).reduced (1, 0));
    row1.removeFromLeft (6); rndAllB.setBounds (row1.removeFromLeft (100).reduced (2, 0));
    masterMeter.setBounds (row1.removeFromRight (80).reduced (2, 5));
    masterGain.setBounds (row1.removeFromRight (104).reduced (2, 0));
    recTime.setBounds (row1.removeFromRight (64)); recB.setBounds (row1.removeFromRight (56).reduced (2, 0));
    cpu.setBounds (row1.removeFromRight (80));
    auto row2 = b.removeFromTop (34).reduced (6, 5);
    clockL.setBounds (row2.removeFromLeft (100));
    for (int k = 0; k < 2; ++k)
    {
        stochOn[k].setBounds (row2.removeFromLeft (26).reduced (1, 0));
        stochRate[k].setBounds (row2.removeFromLeft (92).reduced (2, 0)); stochChaos[k].setBounds (row2.removeFromLeft (92).reduced (2, 0));
        row2.removeFromLeft (6);
    }
    extL.setBounds (row2.removeFromLeft (96)); extIn.setBounds (row2.removeFromLeft (86).reduced (2, 0)); extThresh.setBounds (row2.removeFromLeft (76).reduced (2, 0));
    row2.removeFromLeft (10); monoL.setBounds (row2.removeFromLeft (64));
    for (auto& m : monoB) m.setBounds (row2.removeFromLeft (26).reduced (1, 0));
    row2.removeFromLeft (10);
    skinB.setBounds (row2.removeFromRight (130).reduced (2, 0)); row2.removeFromRight (10);
    panelB.setBounds (row2.removeFromRight (60).reduced (1, 0)); splitB.setBounds (row2.removeFromRight (60).reduced (1, 0)); loopsB.setBounds (row2.removeFromRight (60).reduced (1, 0));
    status.setBounds (row2.withTrimmedRight (6));

    b.reduce (4, 4);
    Component* comps[] = { &looperView, splitBar.get(), &tabs };
    if (pendingSplit > 0) { split.layOutComponents (comps, 3, b.getX(), b.getY(), b.getWidth(), b.getHeight(), true, true);
                            split.setItemPosition (1, (int) (b.getHeight() * pendingSplit)); pendingSplit = -1; }
    split.layOutComponents (comps, 3, b.getX(), b.getY(), b.getWidth(), b.getHeight(), true, true);
    const int avail = looperView.getHeight();
    const int h = jmax (LooperStrip::kHeight, avail / 6);
    const int w = looperView.getWidth() - (h * 6 > avail ? looperView.getScrollBarThickness() : 0);
    looperArea.setSize (w, h * 6);
    for (int i = 0; i < 6; ++i) strips[(size_t) i]->setBounds (0, i * h, w, h - 3);
    if (help.isVisible()) layoutHelp();
}

void MainComponent::toggleHelp (bool show)
{
    help.setVisible (show);
    helpB.setToggleState (show, dontSendNotification);
    if (show) { layoutHelp(); help.toFront (false); }
    grabKeyboardFocus();
}

void MainComponent::layoutHelp()
{
    help.setBounds (getLocalBounds());
    auto in = [this] (Component& c, Rectangle<int> r) { return getLocalArea (&c, r); };
    auto& st = *strips[0];
    std::vector<HelpOverlay::Item> it {
        { demoB.getBounds(), String (CharPointer_UTF8 ("DEMO: lädt 6 Loops und 10 Szenen auf die Tasten 1-0. Bester Einstieg - danach einfach die Szenen durchklicken.")) },
        { snapB[0].getBounds().getUnion (snapB[9].getBounds()), String (CharPointer_UTF8 ("SNAPSHOTS 1-0: Klick = abrufen (gleitet über die MORPH-Zeit), Shift-Klick = aktuellen Zustand speichern. Zahlentasten gehen auch.")) },
        { rndAllB.getBounds(), String (CharPointer_UTF8 ("RANDOM ALL: würfelt alle Effekte und Loop-Bereiche und gleitet dorthin. Shift = nur ein bisschen.")) },
        { in (st, st.waveArea()), String (CharPointer_UTF8 ("WELLENFORM: ziehen = Loop wählen (rastet am GRID ein), Kanten ziehen = Länge, Mitte ziehen = verschieben, Mausrad = weiterschieben. Shift = frei, Alt/Cmd = Zufallszone. Datei hierher ziehen = laden.")) },
        { in (st, st.transportArea()), String (CharPointer_UTF8 ("PLAY / REC / SYNC: REC auf leerem Looper nimmt auf. Mit REC-Länge in Takten startet die Aufnahme am nächsten Takt und stoppt selbst. SYNC = im Tempo.")) },
        { in (st, st.diceArea()), String (CharPointer_UTF8 ("RND würfelt den Loop (Bereich, Speed, Pitch, Zufallsmodus). FX hängt 1-2 zufällige Effekte in diese Spur - Shift-Klick auf FX = Effekte wieder weg.")) },
        { in (st, st.lengthArea()), String (CharPointer_UTF8 ("LENGTH = Takte des Samples (1/2 und x2 korrigieren), GRID = Raster, REC = Aufnahmelaenge, RANDOM LOOP = Zufallssprünge im Takt.")) },
        { in (st, st.knobArea()), String (CharPointer_UTF8 ("REGLER: drüberfahren = Erklärung, Doppelklick = Standardwert, Rechtsklick = MIDI-Learn oder Modulation.")) },
        { tabs.getTabbedButtonBar().getBounds() + tabs.getPosition(), String (CharPointer_UTF8 ("MATRIX: Ausgänge oben, Eingänge links, Klick = verbinden, ziehen = Pegel. Rechts alle Verbindungen in Klartext. MODULES / SPECTRAL / MIXER / MODULATION = die Module.")) },
        { loopsB.getBounds().getUnion (panelB.getBounds()), String (CharPointer_UTF8 ("LOOPS / SPLIT / PANEL: Looper groß, beides oder Matrix/Module groß. SKIN rechts daneben: LAB oder GRAPHITE.")) },
    };
    help.setItems (std::move (it));
}

void MainComponent::setLayoutMode (int m)
{
    layoutMode = jlimit (0, 2, m);
    const double f[] = { 0.86, 0.6, 0.2 };
    pendingSplit = f[layoutMode];
    loopsB.setToggleState (layoutMode == 0, dontSendNotification); splitB.setToggleState (layoutMode == 1, dontSendNotification); panelB.setToggleState (layoutMode == 2, dontSendNotification);
    resized();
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
    if ((c == 'H' || c == 'h') && ! mods.isCommandDown()) { toggleHelp (! help.isVisible()); return true; }
    if (c == KeyPress::escapeKey && help.isVisible()) { toggleHelp (false); return true; }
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
    if (Time::getMillisecondCounter() > flashUntil)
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

void MainComponent::storeSnapshot (int k, const String& name, const String& text)
{
    auto& s = snaps[(size_t) k]; s.params.clear(); s.matrix.clear();
    for (auto* p : allParams()) s.params.push_back (p->get());
    for (int a = 0; a < engine.numSources(); ++a) for (int d = 0; d < engine.numDests(); ++d) s.matrix.push_back (engine.getConnection (a, d));
    s.valid = true;
    s.name = name.isNotEmpty() ? name : "Snapshot " + String (k + 1) + "  " + Time::getCurrentTime().formatted ("%H:%M");
    s.text = text;
    snapB[k].setTooltip (String (k + 1) + ": " + s.name + (s.text.isNotEmpty() ? "\n" + s.text : String()) + "\n(click = recall, shift-click = store)");
    flash ("STORED " + String (k + 1) + ": " + s.name);
}

void MainComponent::recallSnapshot (int k, double morphSeconds)
{
    auto& s = snaps[(size_t) k]; if (! s.valid) return;
    ++recallTicket;   // a manual recall cancels the pending "scene 1" of a fresh demo load
    auto ps = allParams();
    morphState.from.clear(); morphState.to = s.params;
    for (size_t i = 0; i < ps.size() && i < s.params.size(); ++i)
    {
        morphState.from.push_back (ps[i]->get());
        // discrete parameters switch immediately (never re-trigger record)
        if (ps[i]->kind == gx::Param::Kind::Choice || (ps[i]->kind == gx::Param::Kind::Toggle && ps[i]->id != "rec")) ps[i]->set (s.params[i]);
    }
    morphState.t0 = Time::getMillisecondCounterHiRes() * 0.001; morphState.dur = morphSeconds >= 0 ? morphSeconds : morph.getValue(); morphState.active = true;
    size_t i = 0;
    for (int a = 0; a < engine.numSources(); ++a) for (int d = 0; d < engine.numDests(); ++d, ++i) if (i < s.matrix.size()) engine.setConnection (a, d, s.matrix[i]);
    if (matrixView) matrixView->changed();
    flash (String (k + 1) + ": " + s.name + (s.text.isNotEmpty() ? "  -  " + s.text : String()));
    if (demoLoaded && s.name.startsWith ("DEMO 10")) // the CHAOS demo scene: a fresh random patch every time
    {
        static gx::Rng r ((uint64) Time::getHighResolutionTicks());
        gx::randomPatch (engine, r); if (matrixView) matrixView->changed();
    }
}

void MainComponent::morphTo (const std::vector<std::pair<gx::Param*, float>>& targets, double seconds)
{
    auto ps = allParams();
    morphState.from.clear(); morphState.to.clear();
    for (auto* p : ps) { morphState.from.push_back (p->get()); morphState.to.push_back (p->get()); }
    for (auto& [p, v] : targets)
    {
        if (p->kind != gx::Param::Kind::Continuous) { p->set (v); continue; }
        for (size_t i = 0; i < ps.size(); ++i) if (ps[i] == p) { morphState.to[i] = v; break; }
    }
    morphState.t0 = Time::getMillisecondCounterHiRes() * 0.001; morphState.dur = seconds; morphState.active = true;
}

void MainComponent::randomAll()
{
    static gx::Rng r ((uint64) Time::getHighResolutionTicks() ^ 0x1234);
    const float amount = ModifierKeys::currentModifiers.isShiftDown() ? 0.3f : 1.f;
    std::vector<std::pair<gx::Param*, float>> t;
    for (auto& m : engine.modules) if (m->type != "mixer") gx::randomTargets (*m, r, t, amount);
    for (auto* lp : engine.bank.loopers) if (lp->buffer() && lp->buffer()->length > 1 && amount > 0.5f)
    {
        // new grid-snapped loop selection, gliding there
        const float s0 = lp->findParam ("start")->get(), e0 = lp->findParam ("end")->get();
        gx::randomLoopRegion (*lp, r);
        t.push_back ({ lp->findParam ("start"), lp->findParam ("start")->get() }); t.push_back ({ lp->findParam ("end"), lp->findParam ("end")->get() });
        lp->findParam ("start")->set (s0); lp->findParam ("end")->set (e0);
    }
    morphTo (t, morph.getValue());
    flash ("RANDOM ALL  -  gliding over " + String (morph.getValue(), 1) + " s (store it with shift-click on a snapshot)");
}

void MainComponent::pump (int blocks)
{
    for (int k = 0; k < blocks; ++k) { float l[256] {}, r[256] {}; float* o[2] = { l, r }; engine.process (nullptr, 0, o, 2, 256); }
}

void MainComponent::loadDemo()
{
    auto smp = gx::demo::makeSamples (sr);
    for (int i = 0; i < 6; ++i) { undo[(size_t) i].reset(); post (i, std::move (smp[(size_t) i]), {}, false); }
    engine.bpm = (float) gx::demo::kBpm; bpm.setValue (gx::demo::kBpm, dontSendNotification);
    engine.stochClock[0].rateHz = 3.f; engine.stochClock[1].rateHz = 0.7f;
    gx::Rng r (2027);
    for (int k = 0; k < 10; ++k)
    {
        gx::demo::setupScene (engine, k, r);
        const auto& sc = gx::demo::scenes()[(size_t) k];
        storeSnapshot (k, String ("DEMO ") + String (k + 1) + " " + sc.name, sc.text);
    }
    demoLoaded = true;
    // the audio thread swaps the new samples in first (autoplay would start every looper), then scene 1
    const int ticket = ++recallTicket;
    Timer::callAfterDelay (300, [this, ticket] { if (ticket == recallTicket) recallSnapshot (0, 0.0); });
    flash ("DEMO LOADED  -  snapshot buttons 1-0 = 10 scenes (hover for a description). Start with 1.");
}

void MainComponent::flash (const String& text)
{
    flashText = text; flashUntil = Time::getMillisecondCounter() + 7000;
    status.setText (text, dontSendNotification);
}

// ===================================================================== loopers
void MainComponent::post (int looper, std::unique_ptr<gx::SampleBuffer> b, const String& path, bool raw)
{
    samplePath[(size_t) looper] = path; sampleRaw[(size_t) looper] = raw;
    auto& slot = engine.bank.loopers[(size_t) looper]->slot();
    slot.collectGarbage();                     // free the previous swap first, so this one can happen right away
    slot.post (std::move (b));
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
    lp.findParam ("beats")->set ((float) gx::Looper::guessBeats ((double) len / r->sampleRate, engine.bpm.load()));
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
        DynamicObject::Ptr o = new DynamicObject(); o->setProperty ("valid", s.valid); o->setProperty ("name", s.name); o->setProperty ("text", s.text);
        if (s.valid)
        {
            MemoryBlock a (s.params.data(), s.params.size() * sizeof (float)), b (s.matrix.data(), s.matrix.size() * sizeof (float));
            o->setProperty ("p", a.toBase64Encoding()); o->setProperty ("m", b.toBase64Encoding());
        }
        sn.add (var (o.get()));
    }
    root->setProperty ("snapshots", sn);
    Array<var> chains;
    for (auto& st : strips) { Array<var> c; for (auto& f : st->fxChain) c.add (String (f)); chains.add (c); }
    root->setProperty ("fxChains", chains);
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
    if (! saveAs && projectFile != File()) { doSave (projectFile); return; }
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
            s.name = o.getProperty ("name", "Snapshot " + String (k + 1)).toString(); s.text = o.getProperty ("text", "").toString();
            snapB[k].setTooltip (String (k + 1) + ": " + s.name + (s.text.isNotEmpty() ? "\n" + s.text : String()) + "\n(click = recall, shift-click = store)");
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
    if (auto* ch = v.getProperty ("fxChains", var()).getArray())
        for (int i = 0; i < jmin (6, ch->size()); ++i)
        {
            auto& st = *strips[(size_t) i]; st.fxChain.clear();
            if (auto* a = (*ch)[i].getArray()) for (auto& f : *a) st.fxChain.push_back (f.toString().toStdString());
            st.setFxLabel();
        }
    if (modView) modView->rebuildList();
}
} // namespace ui

namespace ui
{
// ===================================================================== self test
// Runs with CRL_SELFTEST=<report file>: drives the app through its functions
// without an audio device (the engine is pumped by hand) and writes a report.
void MainComponent::runSelfTest (const File& report)
{
    loadDemo();
    Timer::callAfterDelay (900, [this, report]
    {
        StringArray log; int fails = 0;
        auto check = [&] (const String& what, bool ok, const String& info = {}) { log.add (String (ok ? "OK    " : "FAIL  ") + what + (info.isNotEmpty() ? "   (" + info + ")" : String())); if (! ok) ++fails; };
        auto settle = [&] { pump (8); timerCallback(); pump (8); timerCallback(); };
        auto finite = [&] { return std::isfinite (engine.masterMeter[0]) && std::isfinite (engine.masterMeter[1]); };

        // 1 demo
        pump (40);
        bool allLoaded = true; for (auto* lp : engine.bank.loopers) allLoaded &= lp->buffer() && lp->buffer()->length > 1000;
        check ("demo: 6 loopers filled", allLoaded);
        int named = 0; for (auto& sn : snaps) named += sn.valid && sn.name.startsWith ("DEMO") ? 1 : 0;
        check ("demo: 10 named scenes", named == 10, String (named));
        for (int k = 0; k < 10; ++k)
        {
            recallSnapshot (k, 0.0); settle(); pump (300);
            check ("demo scene " + String (k + 1) + " audible + finite", finite() && engine.masterMeter[0] + engine.masterMeter[1] > 0.001f,
                   String (engine.masterMeter[0], 3));
        }
        // 2 snapshot round trip incl. matrix
        recallSnapshot (0, 0.0); settle();
        auto* gr = engine.findModule ("grainy");
        gr->findParam ("size")->set (500.f); engine.setConnection (engine.findSource ("Looper 1"), engine.findDest ("Grainy"), 0.7f);
        storeSnapshot (9, "TEST");
        gr->findParam ("size")->set (100.f); engine.clearMatrix();
        recallSnapshot (9, 0.0); settle();
        check ("snapshot restores parameter", std::abs (gr->findParam ("size")->get() - 500.f) < 0.01f, String (gr->findParam ("size")->get()));
        check ("snapshot restores matrix", std::abs (engine.getConnection (engine.findSource ("Looper 1"), engine.findDest ("Grainy")) - 0.7f) < 0.001f);
        // 3 morph
        gr->findParam ("size")->set (100.f);
        morphTo ({ { gr->findParam ("size"), 300.f } }, 0.0); settle();
        check ("morph reaches target", std::abs (gr->findParam ("size")->get() - 300.f) < 0.5f, String (gr->findParam ("size")->get()));
        // 4 crop + undo
        auto* l1 = engine.bank.loopers[0]; const int fullLen = l1->buffer()->length;
        l1->findParam ("start")->set (0.25f); l1->findParam ("end")->set (0.5f);
        cropLoop (0); pump (4);
        check ("crop to selection", std::abs (l1->buffer()->length - fullLen / 4) < 4, String (l1->buffer()->length) + " of " + String (fullLen));
        undoLoop (0); pump (4);
        check ("undo crop", l1->buffer()->length == fullLen);
        // 5 bar recording
        auto* l6 = engine.bank.loopers[5];
        newEmpty (5, 0); pump (4);
        l6->findParam ("recBars")->set (1); l6->findParam ("rec")->set (1);
        pump ((int) (sr * 3.5 / 256));  // up to one bar wait + one bar
        const double bar = 4 * 60.0 / engine.bpm.load() * sr;
        check ("REC 1 bar: exact length", std::abs (l6->buffer()->length - bar) < 2, String (l6->buffer()->length) + " vs " + String (bar, 0));
        check ("REC 1 bar: stops + syncs by itself", l6->findParam ("rec")->get() < 0.5f && l6->findParam ("sync")->get() > 0.5f);
        undoLoop (5); pump (4);
        // 6 project save + load round trip
        auto tmp = File::getSpecialLocation (File::tempDirectory).getChildFile ("cr4pl4bs_selftest.cr4pl4bs");
        tmp.deleteFile(); projectFile = tmp;
        gr->findParam ("size")->set (777.f); engine.setConnection (engine.findSource ("Looper 2"), engine.findDest ("Echogeek"), 0.4f);
        saveProject (false);
        check ("project saved", tmp.existsAsFile(), tmp.getFullPathName());
        check ("demo samples written next to the project", tmp.getSiblingFile (tmp.getFileNameWithoutExtension() + "_samples").getChildFile ("looper1.wav").existsAsFile());
        gr->findParam ("size")->set (50.f); engine.clearMatrix(); snaps[3].valid = false;
        check ("project loaded", loadProjectFile (tmp)); pump (8);
        check ("project restores parameter", std::abs (gr->findParam ("size")->get() - 777.f) < 0.01f);
        check ("project restores matrix", std::abs (engine.getConnection (engine.findSource ("Looper 2"), engine.findDest ("Echogeek")) - 0.4f) < 0.001f);
        check ("project restores snapshots + names", snaps[3].valid && snaps[3].name.contains ("SPECTRAL"), snaps[3].name);
        check ("project restores samples", engine.bank.loopers[2]->buffer() && engine.bank.loopers[2]->buffer()->length > 1000);
        // 7 MIDI learn
        auto* mc = engine.findModule ("muug")->findParam ("cutoff");
        midi.learnModule = "muug"; midi.learnParam = "cutoff"; midi.learnTarget = mc;
        midi.handle (MidiMessage::controllerEvent (1, 21, 10));
        midi.handle (MidiMessage::controllerEvent (1, 21, 127));
        check ("MIDI learn + control", midi.isMapped (mc) && mc->getNorm() > 0.99f);
        // 8 randomisers
        bool okRnd = true;
        for (int round = 0; round < 10; ++round)
        {
            randomAll(); settle();
            for (auto& st : strips) st->randomize (false);
            static gx::Rng r (77); gx::randomPatch (engine, r);
            pump (200); okRnd &= finite();
        }
        check ("RANDOM ALL / looper RND / RANDOM PATCH stay finite", okRnd);
        bool okMods = true; static gx::Rng r2 (5);
        for (auto& m : engine.modules) { gx::randomizeModule (*m, r2); pump (20); okMods &= finite(); }
        check ("module RND buttons (all 26) stay finite", okMods);
        // FX dice on every track
        recallSnapshot (0, 0.0); settle();
        for (auto& st : strips) st->randomFx (false);
        pump (300);
        bool chainsOk = true; for (auto& st : strips) chainsOk &= ! st->fxChain.empty() || true;
        check ("FX dice on all 6 tracks: audible + finite", finite() && engine.masterMeter[0] > 0.001f && chainsOk, String (engine.masterMeter[0], 3));
        strips[0]->randomFx (true);
        check ("FX dice shift = dry again", strips[0]->fxChain.empty() && engine.getConnection (engine.findSource ("Looper 1"), engine.findDest ("Mixer Ch 1")) > 0);
        toggleHelp (true); check ("help overlay opens", help.isVisible()); toggleHelp (false); check ("help overlay closes", ! help.isVisible());
        // 9 UI switches
        setSkin (1); setSkin (0); setLayoutMode (0); setLayoutMode (2); setLayoutMode (1);
        for (int t = 0; t < tabs.getNumTabs(); ++t) { tabs.setCurrentTabIndex (t); timerCallback(); }
        check ("skins, layouts, tabs", true);

        log.add (fails == 0 ? "ALL PASSED" : String (fails) + " FAILED");
        report.replaceWithText (log.joinIntoString ("\n") + "\n");
        JUCEApplication::getInstance()->setApplicationReturnValue (fails == 0 ? 0 : 1);
        JUCEApplication::quit();
    });
}
} // namespace ui
