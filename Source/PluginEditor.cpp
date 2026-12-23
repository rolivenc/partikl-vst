// PARTIKL - Spectral Harmonic Tuner
// Copyright (c) 2026 Rafael Olivencia (Soundkiller). All rights reserved.
#include "PluginEditor.h"
#include <cstring>

using namespace juce;

namespace
{
    constexpr int W = EditorContent::W;
    // modules
    const Rectangle<int> panelL (10, 54, 212, 196), panelC (230, 54, 260, 196), panelR (498, 54, 212, 196), strip (10, 258, 700, 116);
    const Rectangle<int> advPanel (10, 382, 700, 166);
    constexpr int sizeL = 72, sizeM = 52, sizeS = 46;
    constexpr int rowValueY = 206, stripValueY = 342, advValueY = 480;   // strip: clears the TEXTURE / OUTPUT titles

    // knob centre for a given diameter so that value text and captions line up across the row
    int knobCy (int valueY, int size) { return valueY - 3 - size / 2; }
}

//==============================================================================
EditorContent::EditorContent (PartiklAudioProcessor& p)
    : proc (p), view (p), tuneViz (p.apvts, &p.getVisualEngine()), followViz (p.apvts, &p.getVisualEngine()),
      qualitySeg (*p.apvts.getParameter (ParamID::quality), StringArray { "ZERO LATENCY", "HI-QUALITY" }, Theme::specHigh.darker (0.25f), 8.0f),
      windowSeg  (*p.apvts.getParameter (ParamID::window),  StringArray { "512", "1024", "2048", "4096" }, Theme::specMid, 9.5f),
      pitchSeg   (*p.apvts.getParameter (ParamID::grainPitch), StringArray { "SAME", "OCT+", String::fromUTF8 ("OCT\xc2\xb1"), "CLIMB", "SHIM" }, Colour (0xff4fb4ff), 8.0f),
      keyBtn ("KEY / CHORD"), presetBtn ("PRESET", true), dock (p.apvts)
{
    setLookAndFeel (&laf);
    setOpaque (true);

    addAndMakeVisible (tuneViz);  addAndMakeVisible (followViz);
    addAndMakeVisible (view);

    // ---- main controls: primary = full colour, secondary = quieter ----
    addKnob (range,    "RANGE",    ParamID::range,    Theme::cRange,   sizeM, true,  false, "RANGE - only partials within this many cents of a chord tone get tuned. Full = everything snaps.");
    addKnob (depth,    "DEPTH",    ParamID::depth,    Theme::cDepth,   sizeL, false, false, "DEPTH - how much of the chord-tuned layer replaces the original. 0% = untouched, 100% = fully tuned.");
    addKnob (focus,    "FOCUS",    ParamID::focus,    Theme::cFocus,   sizeM, true,  false, "FOCUS - 100% tunes every bin (noise becomes a chord); lower tunes only the strong tonal peaks so texture stays.");
    addKnob (spread,   "SPREAD",   ParamID::spread,   Theme::cSpread,  sizeM, false, false, "SPREAD - splits each chord tone into 3 slowly drifting, detuned voices for width and shimmer.");
    addKnob (envelope, "ENVELOPE", ParamID::envelope, Theme::cEnv,     sizeL, false, false, "ENVELOPE - lights chord tones along the input's own spectrum, so bass stays bass and filter sweeps move the colour.");
    addKnob (tone,     "TONE",     ParamID::tone,     Theme::cTone,    sizeM, true,  false, "TONE - tilts the tuned layer darker (-) or brighter (+) around 1 kHz. Use it to tame sharpness.");
    addKnob (ring,     "RING",     ParamID::ring,     Theme::cRing,    sizeM, false, false, "RING - resonant sustain: the chord tones keep ringing after the input stops.");
    addKnob (shimmer,  "SHIMMER",  ParamID::grain,    Theme::cShimmer, sizeM, false, false, "SHIMMER - level of chord-locked partial grains: tiny bursts of chord tones scattered above the sound. More in ADVANCED.");
    addKnob (dLevel,   "ECHO",     ParamID::dMix,     Theme::cDensity, sizeM, false, false, "ECHO - level of the echo that repeats the shimmer. 0% = off and costs no CPU. More in ADVANCED.");
    addKnob (mix,      "MIX",      ParamID::mix,      Theme::cMix,     sizeM, true,  false, "MIX - blends the tuned layer and shimmer with the dry signal.");
    addKnob (output,   "OUTPUT",   ParamID::output,   Theme::cOut,     sizeM, true,  false, "OUTPUT - final level in dB.");

    // ---- advanced ----
    addKnob (grainSize, "SIZE",     ParamID::grainSize, Theme::cSize,    sizeS, true, true, "GRAIN SIZE - length of each shimmer grain. Short = sparkle, long = bloom.");
    addKnob (grainDens, "DENSITY",  ParamID::grainDens, Theme::cDensity, sizeS, true, true, "DENSITY - how many shimmer grains are spawned per second.");
    addKnob (dTime,     "TIME",     ParamID::dTime,     Theme::cDensity, sizeS, true, true, "TIME - echo time in milliseconds (turn SYNC on to follow the host tempo).");
    addKnob (dRate,     "RATE",     ParamID::dDiv,      Theme::cDensity, sizeS, true, true, "RATE - echo time as a note value of the host tempo.");
    addKnob (dFeedback, "FEEDBACK", ParamID::dFeedback, Colour (0xffff8a5c), sizeS, true, true, "FEEDBACK - how much of the echo feeds back into itself.");
    addKnob (dFilter,   "FILTER",   ParamID::dTone,     Colour (0xff5ad6a0), sizeS, true, true, "FILTER - darkens (low-pass) or thins (high-pass) every repeat. Centre = flat.");
    addKnob (dWidth,    "WIDTH",    ParamID::dWidth,    Colour (0xff6c8cff), sizeS, true, true, "WIDTH - 0% = two independent echoes, 100% = ping-pong between left and right.");
    addKnob (dFeed,     "FEED",     ParamID::dFeed,     Colour (0xffc0a0ff), sizeS, true, true, "FEED - how much of the main signal (not just the shimmer) is sent into the echo.");
    dTime.dynamicCaption = dRate.dynamicCaption = true;

    addAndMakeVisible (qualitySeg); tagHint (qualitySeg, "QUALITY - ZERO LATENCY keeps your dry signal live (0 samples) and adds the tuned layer a moment later; that offset can cause phasing / comb-filtering against the dry, mostly at low Depth or Mix. HI-QUALITY fixes it: fully phase-aligned, bit-exact at 0% Depth, with the window reported as latency so the host compensates.");
    addChildComponent (windowSeg);  tagHint (windowSeg, "WINDOW - FFT size. Bigger = finer, more resonant harmonics (better for bass) but a later tuned layer / more latency.");
    addChildComponent (pitchSeg);   tagHint (pitchSeg, "GRAIN PITCH - Same / octave up / octave up+down / climb through the chord / shimmer mix of octaves and climbs.");
    tagHint (view, "SPECTRUM - the dots are the partials. Drag the grips at the bottom edge to set the Low / High cut; outside the band stays untouched.");

    addAndMakeVisible (keyBtn);    tagHint (keyBtn, "KEY / CHORD - opens the root-note keys, a scale selector and a chord selector over the texture strip.");
    addAndMakeVisible (presetBtn); tagHint (presetBtn, "PRESETS - knobs only (key, chord, window and quality stay). Saved in Documents / Soundkiller / PARTIKL / Presets.");
    addAndMakeVisible (prevPreset); addAndMakeVisible (nextPreset);
    tagHint (prevPreset, "Previous preset");  tagHint (nextPreset, "Next preset");
    prevPreset.onClick = [this] { stepPreset (-1); };
    nextPreset.onClick = [this] { stepPreset (+1); };

    addChildComponent (syncToggle);
    tagHint (syncToggle, "SYNC - lock the echo time to the host tempo using note values.");
    syncAttachment = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, ParamID::dSync, syncToggle);
    syncToggle.onClick = [this] { updateSyncVisibility(); };

    logoBtn.painter = [] (Graphics&, Rectangle<float>, bool) {};       // clickable, but no hover glow
    logoBtn.onClick = [this] { openPopup (std::make_unique<AboutPanel> (host), Rectangle<int> (W / 2 - 1, 90, 2, 2)); };
    tagHint (logoBtn, "ABOUT - version and credits.");
    addAndMakeVisible (logoBtn);

    menuBtn.painter = [] (Graphics& g, Rectangle<float> b, bool hov)
    {
        g.setColour (Colours::white.withAlpha (hov ? 0.10f : 0.04f));
        g.fillRoundedRectangle (b, Theme::rCtl);
        g.setColour (hov ? Theme::text : Theme::dim);
        for (int i = -1; i <= 1; ++i) g.fillRoundedRectangle (b.getCentreX() - 6.0f, b.getCentreY() + (float) i * 4.5f - 0.8f, 12.0f, 1.6f, 0.8f);
    };
    menuBtn.onClick = [this]
    {
        openPopup (std::make_unique<MenuPanel> (host, proc.getUiScale(),
                                                [this] (float s) { if (onScale) onScale (s); },
                                                [this] { openPopup (std::make_unique<AboutPanel> (host), Rectangle<int> (W / 2 - 1, 90, 2, 2)); }),
                   menuBtn.getBounds());
    };
    tagHint (menuBtn, "MENU - interface size, about / credits, preset folder.");
    addAndMakeVisible (menuBtn);

    advBtn.painter = [this] (Graphics& g, Rectangle<float> b, bool hov)
    {
        g.setColour (Colours::white.withAlpha (advOpen ? 0.09f : hov ? 0.08f : 0.04f));
        g.fillRoundedRectangle (b, Theme::rCtl);
        g.setColour (Colours::white.withAlpha (hov || advOpen ? 0.22f : 0.10f));
        g.drawRoundedRectangle (b.reduced (0.5f), Theme::rCtl, 1.0f);
        g.setColour (hov || advOpen ? Theme::text : Theme::dim);
        Theme::drawSpaced (g, "ADVANCED", b.withTrimmedLeft (14.0f), Justification::centredLeft, 1.8f, Theme::font (8.5f, true));
        Path chev; const float cx = b.getRight() - 18.0f, cy = b.getCentreY(), d = advOpen ? 2.2f : -2.2f;
        chev.startNewSubPath (cx - 4.0f, cy + d); chev.lineTo (cx, cy - d); chev.lineTo (cx + 4.0f, cy + d);
        g.strokePath (chev, PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded));
    };
    advBtn.onClick = [this] { setAdvancedOpen (! advOpen); };
    tagHint (advBtn, "ADVANCED - shimmer grain size / density / pitch, echo time / feedback / filter / width / feed, and the FFT window.");
    addAndMakeVisible (advBtn);

    keyBtn.onClick = [this]
    {
        dock.setOpen (! dock.isOpen());
        if (host.isOpen()) host.close();
        host.toFront (false);
    };
    presetBtn.onClick = [this]
    {
        openPopup (std::make_unique<PresetPanel> (host, proc, [this] { refreshLabels(); }), presetBtn.getBounds());
    };

    addChildComponent (dock);
    tagHint (dock, "KEY / CHORD - pick the root note (keys or arrows) and a scale family; the < > on the selected row steps through its scale / chord extensions (either order). Close with the arrow or the KEY / CHORD button.");
    addChildComponent (host);
    if (! License::isActivated())
    {
        activation = std::make_unique<ActivationOverlay>();
        activation->onActivated = [this] { auto done = std::move (activation); repaint(); };
        addAndMakeVisible (*activation);           // last = on top of everything
    }
    addMouseListener (this, true);

    ParamWatch::suppressFor (1500);                      // restoring the project state is not DAW automation
    advOpen = p.getAdvancedOpen();
    advAmt = advOpen ? 1.0f : 0.0f;
    setSize (W, advOpen ? Hopen : Hclosed);
    refreshLabels();
    updateSyncVisibility();
    startTimerHz (15);
    timerCallback();
    showPirateNoticeIfNeeded();
}

void EditorContent::showPirateNoticeIfNeeded()
{
    static std::atomic<bool> shownThisSession { false };
    if (activation || pirateNotice || shownThisSession.load() || ! License::looksModified()) return;
    shownThisSession = true;
    pirateNotice = std::make_unique<PirateNotice>();
    pirateNotice->onClose = [this] { auto done = std::move (pirateNotice); repaint(); };
    addAndMakeVisible (*pirateNotice);
    pirateNotice->setBounds (getLocalBounds());
}

void EditorContent::setAdvancedOpen (bool open)
{
    if (open == advOpen) return;
    advOpen = open;
    proc.setAdvancedOpen (open);
    advAmt = 0.0f;
    setSize (W, open ? Hopen : Hclosed);
    updateAdvancedVisibility();
    startTimerHz (60);                                   // eased fade-in of the drawer contents
    if (onSizeChanged) onSizeChanged();
    repaint();
}

bool EditorContent::zeroLatencyMode() const { return proc.apvts.getRawParameterValue (ParamID::quality)->load() < 0.5f; }

void EditorContent::openPopup (std::unique_ptr<Component> panel, Rectangle<int> anchor)
{
    if (host.isOpen()) { host.close(); return; }
    host.setBounds (0, 0, W, getHeight());
    host.show (std::move (panel), anchor);
}

void EditorContent::addKnob (Knob& k, const String& caption, const char* id, Colour colour, int size, bool secondary, bool advanced, const String& hint)
{
    k.caption = caption;
    k.colour = colour;
    k.size = size;
    k.secondary = secondary;
    k.advanced = advanced;
    k.slider.getProperties().set ("col", (int) colour.getARGB());
    k.slider.getProperties().set ("secondary", secondary);
    tagHint (k.slider, hint);
    k.slider.setRotaryParameters (MathConstants<float>::pi * 1.2f, MathConstants<float>::pi * 2.8f, true);
    k.slider.setMouseDragSensitivity (170);
    auto* prm = proc.apvts.getParameter (id);
    k.slider.setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));
    k.slider.setBufferedToImage (true);                       // a knob is only re-rendered when its value or state changes
    Knob* kp = &k;
    k.slider.onValueChange = [this, kp] { repaint (kp->valueRect().expanded (6, 1)); };
    k.slider.onDragStart   = [this, kp] { selected = kp; selectedAt = Time::getMillisecondCounter(); };
    k.slider.onDragEnd     = [this]     { selectedAt = Time::getMillisecondCounter(); };
    if (advanced) addChildComponent (k.slider); else addAndMakeVisible (k.slider);
    k.attachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, k.slider);
    k.watch = std::make_unique<ParamWatch> (*prm);
    knobs.push_back (&k);
}

void EditorContent::place (Knob& k, int cx, int cy, int valueY)
{
    const int s = k.size + 14;                       // room for the soft arc glow
    k.cx = cx; k.valueY = valueY;
    k.slider.setBounds (cx - s / 2, cy - s / 2, s, s);
}

void EditorContent::resized()
{
    logoBtn.setBounds (10, 3, 170, 43);
    prevPreset.setBounds (188, 10, 26, 28);
    presetBtn.setBounds (216, 8, 212, 32);
    nextPreset.setBounds (430, 10, 26, 28);
    qualitySeg.setBounds (476, 13, 190, 22);
    menuBtn.setBounds (680, 12, 30, 24);

    tuneViz.setBounds (panelL.getX() + 12, panelL.getY() + 26, panelL.getWidth() - 24, 30);
    followViz.setBounds (panelR.getX() + 12, panelR.getY() + 26, panelR.getWidth() - 24, 30);
    view.setBounds (panelC.getX() + 8, panelC.getY() + 8, panelC.getWidth() - 16, 136);
    keyBtn.setBounds (panelC.getX() + 8, panelC.getY() + 152, panelC.getWidth() - 16, 36);

    const int lx = panelL.getX(), rx = panelR.getX();
    place (range, lx + 34, knobCy (rowValueY, sizeM), rowValueY);
    place (depth, lx + 106, knobCy (rowValueY, sizeL), rowValueY);
    place (focus, lx + 178, knobCy (rowValueY, sizeM), rowValueY);
    place (spread,   rx + 34,  knobCy (rowValueY, sizeM), rowValueY);
    place (envelope, rx + 106, knobCy (rowValueY, sizeL), rowValueY);
    place (tone,     rx + 178, knobCy (rowValueY, sizeM), rowValueY);

    const int sy = knobCy (stripValueY, sizeM);
    place (ring, 64, sy, stripValueY);  place (shimmer, 144, sy, stripValueY);  place (dLevel, 224, sy, stripValueY);
    place (mix, 330, sy, stripValueY);  place (output, 410, sy, stripValueY);
    advBtn.setBounds (484, 270, 210, 26);

    // advanced drawer
    const int ay = knobCy (advValueY, sizeS);
    windowSeg.setBounds (24, 434, 152, 24);
    place (grainSize, 226, ay, advValueY);  place (grainDens, 300, ay, advValueY);
    pitchSeg.setBounds (198, 518, 192, 22);
    syncToggle.setBounds (612, 386, 80, 20);
    place (dTime, 438, ay, advValueY);  place (dRate, 438, ay, advValueY);
    place (dFeedback, 496, ay, advValueY);  place (dFilter, 554, ay, advValueY);
    place (dWidth, 612, ay, advValueY);     place (dFeed, 670, ay, advValueY);

    host.setBounds (0, 0, W, getHeight());
    dock.setBounds (strip);
    if (activation) activation->setBounds (getLocalBounds());
    if (pirateNotice) pirateNotice->setBounds (getLocalBounds());
    updateAdvancedVisibility();
}

void EditorContent::updateAdvancedVisibility()
{
    const bool sync = proc.apvts.getRawParameterValue (ParamID::dSync)->load() > 0.5f;
    for (auto* k : knobs)
        if (k->advanced)
        {
            k->slider.setVisible (advOpen && ! (&k->slider == &dTime.slider && sync) && ! (&k->slider == &dRate.slider && ! sync));
            k->slider.setAlpha (advAmt);
        }
    for (Component* c : std::initializer_list<Component*> { &windowSeg, &pitchSeg, &syncToggle })
    {
        c->setVisible (advOpen);
        c->setAlpha (advAmt);
    }
}

void EditorContent::updateSyncVisibility()
{
    lastSync = proc.apvts.getRawParameterValue (ParamID::dSync)->load() > 0.5f;
    updateAdvancedVisibility();
    repaint (dTime.valueRect().expanded (6, 1).getUnion (dTime.captionRect()));
}

void EditorContent::refreshLabels()
{
    const int root = (int) proc.apvts.getRawParameterValue (ParamID::key)->load();
    const int chord = jlimit (0, ht::numChords - 1, (int) proc.apvts.getRawParameterValue (ParamID::chord)->load());
    const bool custom = proc.apvts.getRawParameterValue (ParamID::custom)->load() > 0.5f;
    const int notes = jlimit (1, 4095, (int) proc.apvts.getRawParameterValue (ParamID::customNotes)->load());
    String txt;
    if (custom)
    {
        txt = "Custom  ";
        for (int pc = 0; pc < 12; ++pc) if ((notes >> pc) & 1) txt << " " << ht::noteNames[pc];
    }
    else if (chord == ht::chordChromatic) txt = "Chromatic";
    else txt = String (ht::noteNames[jlimit (0, 11, root)]) + "  " + ht::chordTable[chord].name;
    keyBtn.setValueText (txt);
    keyBtn.setDot (custom ? Theme::specHigh : chord == ht::chordChromatic ? Theme::specMid : Theme::specLow);
    presetBtn.setValueText (PresetManager::displayName (proc.getPresetName(), proc.getPresetAuthor()));
}

void EditorContent::stepPreset (int dir)
{
    const auto presets = PresetManager::all();
    const int n = (int) presets.size();
    if (n == 0) return;
    int i = -1;
    for (int k = 0; k < n; ++k) if (presets[(size_t) k].name == proc.getPresetName()) { i = k; break; }
    i = i < 0 ? (dir > 0 ? 0 : n - 1) : (i + dir + n) % n;
    const auto& p = presets[(size_t) i];
    if (p.name == PresetManager::initName) PresetManager::loadByName (proc.apvts, p.name);
    else PresetManager::loadFile (proc.apvts, p.file);
    proc.setPresetName (p.name);
    proc.setPresetAuthor (p.author);
    refreshLabels();
}

// selected / inactive / automated-by-the-DAW looks are driven by slider properties that the knob painter reads
void EditorContent::updateKnobStates()
{
    const auto get = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
    const bool tuneIdle    = get (ParamID::depth) < 0.5f && get (ParamID::grain) < 0.5f;
    const bool shimmerIdle = get (ParamID::grain) < 0.5f;
    const bool echoIdle    = get (ParamID::dMix) < 0.5f;
    const auto now = Time::getMillisecondCounter();
    if (selected != nullptr && testAuto == nullptr && ! selected->slider.isMouseButtonDown() && now - selectedAt > 2200) selected = nullptr;

    for (auto* k : knobs)
    {
        bool dim = false;
        if (k == &range || k == &focus || k == &spread || k == &envelope || k == &tone || k == &ring) dim = tuneIdle;
        else if (k == &grainSize || k == &grainDens) dim = shimmerIdle;
        else if (k == &dTime || k == &dRate || k == &dFeedback || k == &dFilter || k == &dWidth || k == &dFeed) dim = echoIdle;

        float au = k->watch->activity();
       #ifdef HT_TESTING
        if (k == testAuto) au = 1.0f;
       #endif
        au = std::round (au * 6.0f) / 6.0f;
        const bool sel = (k == selected);
        if (au != k->lastAuto || dim != k->lastDim || sel != k->lastSel)
        {
            k->lastAuto = au; k->lastDim = dim; k->lastSel = sel;
            k->slider.getProperties().set ("auto", (double) au);
            k->slider.getProperties().set ("dim", dim);
            k->slider.getProperties().set ("sel", sel);
            k->slider.repaint();
            repaint (k->captionRect().expanded (2, 1));
        }
    }
}

void EditorContent::timerCallback()
{
    // drawer animation
    if (advOpen && advAmt < 1.0f)
    {
        advAmt = jmin (1.0f, advAmt + 0.09f);
        updateAdvancedVisibility();
        repaint (advPanel.expanded (20));
        if (advAmt >= 1.0f) startTimerHz (15);
    }
    else if (getTimerInterval() < 50) startTimerHz (15);

    updateKnobStates();

    if (++tickCount % 4 == 0)                     // labels refresh at ~4 Hz
    {
        refreshLabels();
        if (activation && ! activation->isWorking() && tickCount % 16 == 0 && License::recheck())
            activation->onActivated();                // activated from another PARTIKL window or DAW: unlock this one too
        if (tickCount % 64 == 0) showPirateNoticeIfNeeded();
        if ((proc.apvts.getRawParameterValue (ParamID::dSync)->load() > 0.5f) != lastSync) updateSyncVisibility();
    }

    const int n = SpectralEngine::sizes[jlimit (0, 3, (int) proc.apvts.getRawParameterValue (ParamID::window)->load())];
    const double sr = proc.getSampleRate() > 0 ? proc.getSampleRate() : 44100.0;
    const double ms = 1000.0 * n / sr;
    String title, line, lat;
    if (zeroLatencyMode())
    {
        title = "ZERO LATENCY";
        line  = "Your dry signal is never delayed. The tuned layer arrives " + String (roundToInt (ms)) + " ms behind it, like a resonant pre-delay.";
        lat   = "LATENCY  0 SMP  /  0.0 MS";
    }
    else
    {
        title = "HI-QUALITY";
        line  = "Fully phase-aligned, bit-exact at 0% depth. The host is told to compensate " + String (n) + " samples.";
        lat   = "LATENCY  " + String (n) + " SMP  /  " + String (ms, 1) + " MS  -  COMPENSATED";
    }
    if (title != modeTitle || line != modeLine) { modeTitle = title; modeLine = line; repaint (472, 300, 232, 70); }
    if (lat != latencyText) { latencyText = lat; repaint (W - 270, footerY(), 262, 24); }
}

void EditorContent::updateHint (Component* c)
{
    while (c != nullptr && c != this)
    {
        const auto h = c->getProperties()["hint"].toString();
        if (h.isNotEmpty()) { setHint (h); return; }
        c = c->getParentComponent();
    }
    setHint ({});
}

void EditorContent::setHint (const String& t)
{
    if (t == hintText) return;
    hintText = t;
    repaint (0, footerY(), W - 272, 24);
}

//==============================================================================
static void drawPanel (Graphics& g, Rectangle<int> r)
{
    auto rf = r.toFloat();
    Path p; p.addRoundedRectangle (rf, Theme::rPanel);
    DropShadow (Colours::black.withAlpha (0.7f), 12, { 0, 4 }).drawForPath (g, p);
    g.setGradientFill (ColourGradient (Theme::panelTop, 0, rf.getY(), Theme::panelBot, 0, rf.getBottom(), false));
    g.fillPath (p);
    g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.09f), 0, rf.getY(), Colours::white.withAlpha (0.015f), 0, rf.getY() + 40.0f, false));
    g.strokePath (p, PathStrokeType (1.0f));
}

static void caption (Graphics& g, const String& t, float x, float y, float w = 160.0f)
{
    g.setColour (Theme::dim);
    Theme::drawSpaced (g, t, Rectangle<float> (x, y, w, 11.0f), Justification::left, 2.0f, Theme::font (8.0f, true));
}

void EditorContent::renderStatic (Graphics& g)
{
    const int H = Hopen;
    g.setTiledImageFill (Theme::carbonTile(), 0, 0, 1.0f);
    g.fillAll();
    g.setGradientFill (ColourGradient (Colours::transparentBlack, W * 0.5f, H * 0.3f, Colours::black.withAlpha (0.75f), 0.0f, 0.0f, true));
    g.fillAll();

    for (auto r : { panelL, panelC, panelR, strip }) drawPanel (g, r);

    // header: PARTIKL logo (the PNG is pre-cropped; high-quality resampling)
    {
        const auto& lg = Theme::logoMark();
        const float lh = 34.0f, lw = lh * (float) lg.getWidth() / (float) lg.getHeight();
        const auto px = Theme::smoothScaled (lg, roundToInt (lw * bgScale), roundToInt (lh * bgScale));
        g.drawImage (px, Rectangle<float> (14.0f, 7.0f, lw, lh));
    }
    g.setColour (Colours::white.withAlpha (0.05f));
    g.drawHorizontalLine (47, 12.0f, (float) W - 12.0f);

    caption (g, "TUNE",  (float) panelL.getX() + 14.0f, (float) panelL.getY() + 9.0f);
    caption (g, "FOLLOW", (float) panelR.getX() + 14.0f, (float) panelR.getY() + 9.0f);
    caption (g, "TEXTURE", 24.0f, 266.0f);
    caption (g, "OUTPUT", 296.0f, 266.0f);

    g.setColour (Colours::white.withAlpha (0.06f));
    g.drawVerticalLine (272, 268.0f, 366.0f);
    g.drawVerticalLine (458, 268.0f, 366.0f);

    for (auto* k : knobs)
    {
        if (k->advanced) continue;
        g.setColour (k->secondary ? Theme::dim : k->colour.withAlpha (0.90f));
        Theme::drawSpaced (g, k->caption, k->captionRect().toFloat(), Justification::centred, 1.3f, Theme::font (8.5f, true));
    }
}

// the drawer is cached on its own so fading it in costs one image draw
void EditorContent::renderAdvancedPanel (Graphics& g)
{
    // local space: panel at (16,16); the image is the panel plus a margin for its shadow
    Graphics::ScopedSaveState ss (g);
    g.addTransform (AffineTransform::translation ((float) (16 - advPanel.getX()), (float) (16 - advPanel.getY())));
    drawPanel (g, advPanel);

    caption (g, "ADVANCED", 24.0f, 390.0f);
    caption (g, "ANALYSIS", 24.0f, 414.0f);
    caption (g, "SHIMMER GRAINS", 198.0f, 414.0f, 190.0f);
    caption (g, "ECHO  -  FED BY THE SHIMMER", 414.0f, 414.0f, 190.0f);

    g.setColour (Colours::white.withAlpha (0.06f));
    g.drawVerticalLine (186, 412.0f, 538.0f);
    g.drawVerticalLine (402, 412.0f, 538.0f);
    g.drawHorizontalLine (406, 24.0f, 696.0f);
}

void EditorContent::ensureBackground (float scale)
{
    if (scale == bgScale && bg.isValid()) return;
    bgScale = scale;
    bg = Image (Image::RGB, roundToInt ((float) W * scale), roundToInt ((float) Hopen * scale), false);
    {
        Graphics g (bg);
        g.addTransform (AffineTransform::scale (scale));
        renderStatic (g);
    }
    advBg = Image (Image::ARGB, roundToInt ((float) (advPanel.getWidth() + 32) * scale), roundToInt ((float) (advPanel.getHeight() + 32) * scale), true);
    {
        Graphics g (advBg);
        g.addTransform (AffineTransform::scale (scale));
        renderAdvancedPanel (g);
    }
}

void EditorContent::paint (Graphics& g)
{
    const float scale = jmax (1.0f, std::round (g.getInternalContext().getPhysicalPixelScaleFactor() * 2.0f) * 0.5f);
    ensureBackground (scale);
    g.drawImage (bg, Rectangle<float> (0, 0, (float) W, (float) Hopen));

    const auto clip = g.getClipBounds();
    if (advOpen && advAmt > 0.0f)
    {
        g.setOpacity (Theme::easeOut (advAmt));
        g.drawImage (advBg, Rectangle<float> ((float) advPanel.getX() - 16.0f, (float) advPanel.getY() - 16.0f, (float) advPanel.getWidth() + 32.0f, (float) advPanel.getHeight() + 32.0f));
    }

    for (auto* k : knobs)
    {
        if (! k->slider.isVisible()) continue;
        const float a = k->advanced ? advAmt : 1.0f;
        if (clip.intersects (k->valueRect().expanded (8, 2)))
        {
            const float au = k->lastAuto;
            g.setColour ((au > 0.0f ? Colours::white : Theme::text).withAlpha ((k->lastDim ? 0.45f : k->secondary ? 0.78f : 0.95f) * a));
            g.setFont (Theme::font (9.5f, true));
            g.drawText (k->slider.getTextFromValue (k->slider.getValue()), k->valueRect(), Justification::centred);
        }
        if (k->advanced && clip.intersects (k->captionRect()))
        {
            g.setColour (Theme::dim.withAlpha (a));
            Theme::drawSpaced (g, k->caption, k->captionRect().toFloat(), Justification::centred, 1.3f, Theme::font (8.5f, true));
        }
    }

    // quality mode explainer (right side of the texture strip)
    if (clip.intersects (Rectangle<int> (472, 298, 232, 70)))
    {
        g.setColour (Theme::text);
        Theme::drawSpaced (g, modeTitle, Rectangle<float> (484.0f, 304.0f, 210.0f, 12.0f), Justification::left, 1.8f, Theme::font (8.5f, true));
        g.setColour (Theme::dim);
        g.setFont (Theme::font (9.0f));
        g.drawFittedText (modeLine, Rectangle<int> (484, 320, 212, 44), Justification::topLeft, 3, 1.0f);
    }

    // advanced drawer: window explainer
    if (advOpen && advAmt > 0.0f && clip.intersects (Rectangle<int> (24, 466, 160, 70)))
    {
        const int n = SpectralEngine::sizes[jlimit (0, 3, (int) proc.apvts.getRawParameterValue (ParamID::window)->load())];
        g.setColour (Theme::dim.withAlpha (advAmt));
        g.setFont (Theme::font (9.0f));
        g.drawFittedText (String (n) + " samples. Bigger windows resolve low notes and ring longer, but the tuned layer comes later.",
                          Rectangle<int> (24, 468, 154, 64), Justification::topLeft, 4, 1.0f);
    }

    if (clip.getBottom() > footerY())
    {
        g.setColour (hintText.isEmpty() ? Theme::faint : Theme::text.withAlpha (0.85f));
        g.setFont (Theme::font (9.5f));
        g.drawText (hintText.isEmpty() ? String ("hover over any control for a hint") : hintText,
                    Rectangle<int> (22, footerY(), W - 292, 22), Justification::centredLeft, true);
        g.setColour (Theme::faint);
        Theme::drawSpaced (g, latencyText, Rectangle<float> ((float) W - 270.0f, (float) footerY() + 5.0f, 256.0f, 12.0f), Justification::right, 1.2f, Theme::font (7.5f, true));
    }
}

//==============================================================================
PartiklAudioProcessorEditor::PartiklAudioProcessorEditor (PartiklAudioProcessor& p)
    : AudioProcessorEditor (&p), proc (p), content (p)
{
    p.setEditorOpen (true);
    addAndMakeVisible (content);
    content.onScale = [this] (float s) { applyScale (s); };
    content.onSizeChanged = [this] { applyScale (scale); };
    setResizable (false, false);
    applyScale (p.getUiScale());
}

void PartiklAudioProcessorEditor::applyScale (float s)
{
    scale = jlimit (0.6f, 2.0f, s);
    proc.setUiScale (scale);
    content.setTransform (AffineTransform::scale (scale));
    content.setBounds (0, 0, EditorContent::W, content.getHeight());
    setSize (roundToInt ((float) EditorContent::W * scale), roundToInt ((float) content.getHeight() * scale));
}

#ifdef HT_TESTING
void EditorContent::debugOpen (int which)
{
    host.setBounds (0, 0, W, getHeight());
    switch (which)
    {
        case 0: keyBtn.onClick(); break;
        case 1: keyBtn.onClick(); break;
        case 2: presetBtn.onClick(); break;
        case 3: menuBtn.onClick(); break;
        case 4: logoBtn.onClick(); break;
        case 5: setAdvancedOpen (true); advAmt = 1.0f; updateAdvancedVisibility(); break;
        default: break;
    }
}
void EditorContent::debugKnobStates()
{
    selected = &depth; selectedAt = Time::getMillisecondCounter();
    testAuto = &envelope;
    updateKnobStates();
}
#endif
