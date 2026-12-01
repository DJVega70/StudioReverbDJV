#include "PluginEditor.h"

namespace
{
    juce::String fmtHz(double v)
    {
        return v >= 1000.0 ? juce::String(v / 1000.0, v >= 10000.0 ? 1 : 2) + " kHz" : juce::String(juce::roundToInt(v)) + " Hz";
    }
    juce::String fmtSec(double v)  { return v < 1.0 ? juce::String(juce::roundToInt(v * 1000.0)) + " ms" : juce::String(v, 2) + " s"; }
    juce::String fmtPct(double v)  { return juce::String(juce::roundToInt(v)) + "%"; }
    juce::String fmtMs(double v)   { return juce::String(v, v < 10.0 ? 1 : 0) + " ms"; }
    juce::String fmtRate(double v) { return juce::String(v, 2) + " Hz"; }
    juce::String fmtDb(double v)   { return v <= -59.9 ? juce::String("-inf") : (v > 0 ? "+" : "") + juce::String(v, 1) + " dB"; }
    juce::String fmtSemi(double v) { return (v > 0 ? "+" : "") + juce::String(v, 2) + " st"; }
    juce::String fmtX(double v)    { return juce::String(v, 2); }
    juce::String fmtSigned(double v) { return (v > 0 ? "+" : "") + juce::String(v, 2); }
}

//==============================================================================
void EnvelopeView::push(float levelDb, float factor)
{
    levels[(size_t) head] = levelDb;
    factors[(size_t) head] = factor;
    head = (head + 1) % historySize;
    repaint();
}

void EnvelopeView::paint(juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    vegaui::drawScreen(g, b);
    auto plot = b.reduced(10.0f, 8.0f).withTrimmedTop(12.0f);

    auto yForDb = [&](float db) { return juce::jmap(juce::jlimit(-60.0f, 0.0f, db), -60.0f, 0.0f, plot.getBottom(), plot.getY()); };
    auto yForF  = [&](float f)  { return juce::jmap(juce::jlimit(0.0f, 1.0f, f), 0.0f, 1.0f, plot.getBottom(), plot.getY()); };

    g.setFont(VegaFonts::ui(9.0f));
    for (float db : { -12.0f, -24.0f, -36.0f, -48.0f })
    {
        const float y = yForDb(db);
        g.setColour(juce::Colours::white.withAlpha(0.06f));
        g.drawHorizontalLine((int) y, plot.getX(), plot.getRight());
        g.setColour(VegaColours::textDim.withAlpha(0.6f));
        g.drawText(juce::String((int) db), (int) plot.getRight() - 24, (int) y - 11, 24, 10, juce::Justification::right);
    }

    const int mode = juce::roundToInt(proc.apvts.getRawParameterValue("envmode")->load());
    const float thr = proc.apvts.getRawParameterValue("threshold")->load();

    auto trace = [&](const std::array<float, historySize>& data, auto yFor, juce::Colour c, bool filled)
    {
        juce::Path p;
        for (int i = 0; i < historySize; ++i)
        {
            const float x = plot.getX() + plot.getWidth() * (float) i / (float) (historySize - 1);
            const float y = yFor(data[(size_t) ((head + i) % historySize)]);
            if (i == 0) p.startNewSubPath(x, y); else p.lineTo(x, y);
        }
        if (filled)
        {
            juce::Path f(p);
            f.lineTo(plot.getRight(), plot.getBottom()); f.lineTo(plot.getX(), plot.getBottom()); f.closeSubPath();
            g.setGradientFill(juce::ColourGradient(c.withAlpha(0.22f), 0, plot.getY(), c.withAlpha(0.02f), 0, plot.getBottom(), false));
            g.fillPath(f);
        }
        g.setColour(c);
        g.strokePath(p, juce::PathStrokeType(1.2f));
    };

    // level (white like the Vega analyser), threshold (gold), envelope result (cyan)
    trace(levels, yForDb, juce::Colours::white.withAlpha(0.6f), true);
    g.setColour(VegaColours::gold.withAlpha(mode == 0 ? 0.3f : 0.85f));
    const float ty = yForDb(thr);
    for (float x = plot.getX(); x < plot.getRight(); x += 6.0f)
        g.drawLine(x, ty, juce::jmin(x + 3.0f, plot.getRight()), ty, 1.2f);
    if (mode != 0)
        trace(factors, yForF, VegaColours::accent, false);

    g.setColour(VegaColours::textDim);
    g.setFont(VegaFonts::ui(10.0f, true));
    const char* caption = mode == 1 ? "ENVELOPE  >  WET LEVEL" : mode == 2 ? "ENVELOPE  >  DECAY" : "ENVELOPE  (OFF)";
    g.drawText(caption, (int) b.getX() + 14, (int) b.getY() + 6, 220, 12, juce::Justification::left);
}

//==============================================================================
StudioReverbAudioProcessorEditor::StudioReverbAudioProcessorEditor(StudioReverbAudioProcessor& p)
    : AudioProcessorEditor(&p), proc(p),
      wetGain   (p.apvts, "wetgain",    "Wet Gain",   false, fmtDb),
      lowCut    (p.apvts, "lowcut",     "Low Cut",    false, fmtHz),
      highCut   (p.apvts, "highcut",    "High Cut",   false, fmtHz),
      decay     (p.apvts, "decay",      "Decay",      true,  fmtSec),
      size      (p.apvts, "size",       "Size",       true,  fmtPct),
      brightness(p.apvts, "brightness", "Brightness", false, fmtPct),
      diffusion (p.apvts, "diffusion",  "Diffusion",  false, fmtPct),
      character (p.apvts, "character",  "Character",  false, fmtX),
      predelay  (p.apvts, "predelay",   "Pre-Delay",  false, fmtMs),
      modAmp    (p.apvts, "modamp",     "Mod Amp",    false, fmtPct),
      modFreq   (p.apvts, "modfreq",    "Mod Freq",   false, fmtRate),
      reverbOn  (p.apvts, "reverbon",   "Reverb"),
      hq        (p.apvts, "hq",         "HQ"),
      freeze    (p.apvts, "freeze",     "Freeze Mode"),
      pitchOn   (p.apvts, "pitchon",    "Pitch"),
      pitch     (p.apvts, "pitch",      "Shift",      false, fmtSemi),
      pitchFb   (p.apvts, "pitchfb",    "Feedback",   false, fmtPct),
      dry       (p.apvts, "dry",        "Dry",        false, fmtDb),
      wet       (p.apvts, "wet",        "Wet",        true,  fmtDb),
      width     (p.apvts, "width",      "Width",      false, fmtX),
      peakFreq  (p.apvts, "peakfreq",   "Peak Freq",  false, fmtHz),
      peakGain  (p.apvts, "peakgain",   "Peak Gain",  false, fmtDb),
      peakQ     (p.apvts, "peakq",      "Peak Q",     false, fmtX),
      limiter   (p.apvts, "limiter",    "Limiter"),
      envMode   (p.apvts, "envmode",    "Mode"),
      sidechain (p.apvts, "sidechain",  "Side Chain"),
      threshold (p.apvts, "threshold",  "Threshold",  false, fmtDb),
      scale     (p.apvts, "scale",      "Scale",      false, fmtSigned),
      attack    (p.apvts, "attack",     "Attack",     false, fmtMs),
      release   (p.apvts, "release",    "Release",    false, fmtMs),
      envView(p)
{
    setLookAndFeel(&lnf);
    for (juce::Component* c : std::initializer_list<juce::Component*> {
             &wetGain, &lowCut, &highCut,
             &decay, &size, &brightness, &diffusion, &character, &predelay, &modAmp, &modFreq, &reverbOn, &hq, &freeze,
             &pitchOn, &pitch, &pitchFb,
             &dry, &wet, &width, &peakFreq, &peakGain, &peakQ, &limiter,
             &envMode, &sidechain, &threshold, &scale, &attack, &release,
             &meter, &oled, &envView })
        addAndMakeVisible(c);

    decay.slider.setTooltip("Time for the tail to fall 60 dB");
    size.slider.setTooltip("0-10 plate, 10-50 acoustic rooms, 50+ cavernous. Changes echo spacing, not decay time");
    character.slider.setTooltip("0.5 = smoothest tail. Lower = grittier, higher = bunched / fuzzy echoes");
    diffusion.slider.setTooltip("Smears the early echoes so they don't sound like distinct repeats");
    freeze.box.setTooltip("Freeze: hold the tail forever and stop new input. Sustain: hold the tail but keep adding input");
    scale.slider.setTooltip("Positive = gated reverb, negative = ducking reverb");
    sidechain.button.setTooltip("Use the plugin's sidechain input (route a mixer track to it in FL Studio) instead of the main input");

    resetButton.onClick = [this] { vegaui::resetAllParameters(proc); };
    resetButton.setTooltip("Reset all controls to default");
    addAndMakeVisible(resetButton);

    setSize(W, H);
    startTimerHz(30);
}

StudioReverbAudioProcessorEditor::~StudioReverbAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

void StudioReverbAudioProcessorEditor::timerCallback()
{
    meter.setLevels(proc.outPeakL.exchange(0.0f), proc.outPeakR.exchange(0.0f));
    envView.push(proc.engine.meterEnvDb.exchange(-100.0f), proc.engine.meterEnvFactor.load());

    auto v = [this](const char* id) { return proc.apvts.getRawParameterValue(id)->load(); };
    const int fz = juce::roundToInt(v("freeze"));
    oled.setLines(fz == 1 ? "** FREEZE **" : fz == 2 ? "** SUSTAIN **" : "DECAY TIME",
                  fmtSec(v("decay")),
                  "SIZE", juce::String(juce::roundToInt(v("size"))),
                  "PRE-DELAY", juce::String(juce::roundToInt(v("predelay"))) + " ms");

    const bool lim = proc.engine.inputLimiting.load();
    if (lim != limitLed) { limitLed = lim; repaint(limitLedArea); }
    const bool sc = proc.sidechainConnected.load();
    if (sc != scLed) { scLed = sc; repaint(scLedArea); }
}

void StudioReverbAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(VegaColours::background);
    vegaui::drawTopBar(g, W, "REVERB  VP-2");
    vegaui::drawBody(g, { 0, 35, W, 357 });
    vegaui::drawBody(g, { 0, 396, W, H - 30 - 396 });

    const char* titles[] { "INPUT", "REVERB", "PITCH", "OUTPUT", "OUT" };
    for (int i = 0; i < 5; ++i)
        vegaui::drawSection(g, { sectionX[(size_t) i], 40, sectionX[(size_t) i + 1] - sectionX[(size_t) i], 348 }, titles[i], i > 0);
    vegaui::drawSection(g, { 0, 400, 560, 166 }, "ENVELOPE", false);

    // input limiter LED (lights when Wet Gain drives the reverb input too hard)
    auto led = [&g](juce::Rectangle<int> r, bool on, juce::Colour c, const char* text)
    {
        auto dot = juce::Rectangle<float>(7.0f, 7.0f).withCentre({ (float) r.getX() + 5.0f, (float) r.getCentreY() });
        g.setColour(on ? c : juce::Colour(0xff3a3a3a));
        g.fillEllipse(dot);
        if (on) { g.setColour(c.withAlpha(0.35f)); g.fillEllipse(dot.expanded(3.0f)); }
        g.setColour(VegaColours::textDim);
        g.setFont(VegaFonts::ui(9.0f, true));
        g.drawText(text, r.withTrimmedLeft(13), juce::Justification::centredLeft);
    };
    led(limitLedArea, limitLed, juce::Colour(0xffff5a5a), "LIMIT");
    led(scLedArea, scLed, VegaColours::accent, "SC INPUT");

    vegaui::drawBottomBar(g, { 0, H - 30, W, 30 }, "STEREO ALGORITHMIC REVERB  -  V E G A   P R O D U C T I O N S");
}

void StudioReverbAudioProcessorEditor::resized()
{
    sectionX = { 0, 130, 570, 690, 990, W };
    resetButton.setBounds(W - 70, 7, 60, 20);

    // INPUT
    const int ix = sectionX[0] + 10, iw = sectionX[1] - sectionX[0] - 20;
    wetGain.setBounds(ix, 56, iw, 100);
    lowCut .setBounds(ix, 158, iw, 100);
    highCut.setBounds(ix, 260, iw, 100);
    limitLedArea = { ix + 28, 368, 60, 12 };

    // REVERB: 4 x 2 knobs + switches row
    const int rx = sectionX[1] + 5, cw = (sectionX[2] - sectionX[1] - 10) / 4;
    vegaui::Knob* grid[2][4] { { &decay, &size, &brightness, &diffusion }, { &character, &predelay, &modAmp, &modFreq } };
    for (int row = 0; row < 2; ++row)
        for (int col = 0; col < 4; ++col)
            grid[row][col]->setBounds(rx + col * cw + 3, 56 + row * 120, cw - 6, 118);
    reverbOn.setBounds(rx + 3, 302, cw - 6, 80);
    freeze  .setBounds(rx + cw + 10, 310, cw * 2 - 20, 50);
    hq      .setBounds(rx + 3 * cw + 3, 302, cw - 6, 80);

    // PITCH
    const int px = sectionX[2] + 8, pw = sectionX[3] - sectionX[2] - 16;
    pitchOn.setBounds(px, 56, pw, 80);
    pitch  .setBounds(px, 142, pw, 118);
    pitchFb.setBounds(px, 264, pw, 118);

    // OUTPUT: 3 x 2 knobs + limiter
    const int ox = sectionX[3] + 5, ow = (sectionX[4] - sectionX[3] - 10) / 3;
    vegaui::Knob* og[2][3] { { &dry, &wet, &width }, { &peakFreq, &peakGain, &peakQ } };
    for (int row = 0; row < 2; ++row)
        for (int col = 0; col < 3; ++col)
            og[row][col]->setBounds(ox + col * ow + 3, 56 + row * 120, ow - 6, 118);
    limiter.setBounds(ox + ow + 3, 302, ow - 6, 80);

    // meters
    meter.setBounds(sectionX[4] + 18, 52, 70, 330);

    // ENVELOPE row
    envMode  .setBounds(14, 420, 106, 50);
    sidechain.setBounds(14, 472, 106, 78);
    scLedArea = { 24, 551, 90, 12 };
    vegaui::Knob* ek[] { &threshold, &scale, &attack, &release };
    for (int i = 0; i < 4; ++i)
        ek[i]->setBounds(132 + i * 106, 418, 100, 128);

    envView.setBounds(570, 406, 290, 158);
    oled   .setBounds(870, 406, 200, 158);
}
