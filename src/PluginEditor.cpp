#include "PluginEditor.h"
#include <BinaryData.h>
using namespace juce;

namespace
{
const Colour background (0xff15171b), panel (0xff1d2025), raised (0xff292d34), line (0xff353a43), text (0xffe9ebee), dim (0xff969da8), accent (0xffffb454);

void drawWave (Graphics& g, const AudioBuffer<float>& audio, Rectangle<float> r, Colour colour, double from = 0, double to = -1, bool normalise = true)
{
    if (to < 0) to = audio.getNumSamples();
    const int width = jmax (1, (int) r.getWidth());
    const double perPixel = (to - from) / width;
    const float peak = normalise ? jmax (0.02f, audio.getMagnitude (0, audio.getNumSamples())) : 1.0f;
    RectangleList<float> bars;
    for (int x = 0; x < width; ++x)
    {
        const int a = (int) (from + x * perPixel), n = jmax (1, (int) std::ceil (perPixel));
        float lo = 0, hi = 0;
        if (a >= 0 && a < audio.getNumSamples())
            for (int ch = 0; ch < audio.getNumChannels(); ++ch)
            {
                const auto range = FloatVectorOperations::findMinAndMax (audio.getReadPointer (ch, a), jmin (n, audio.getNumSamples() - a));
                lo = jmin (lo, range.getStart()); hi = jmax (hi, range.getEnd());
            }
        const float mid = r.getCentreY(), half = r.getHeight() * 0.5f / peak;
        const float top = mid - jmin (hi * half, r.getHeight() * 0.5f), bottom = mid - jmax (lo * half, -r.getHeight() * 0.5f);
        bars.addWithoutMerging ({ r.getX() + (float) x, top, 1.0f, jmax (1.0f, bottom - top) });
    }
    g.setColour (colour);
    g.fillRectList (bars);
}

String shortName (const Pad& p)
{
    static const char* codes[] = { "K", "S", "CP", "HH", "OH", "T", "CR", "RD", "RS", "P", "SH" };
    StringArray a; for (int c : p.classes) a.add (codes[c]);
    return a.joinIntoString ("+");
}

}

Colour drumColour (int c)
{
    static const uint32 colours[] = { 0xffff6b5e, 0xffffb454, 0xffff8fc7, 0xff5fd4e0, 0xff5aa2ff, 0xffb58cff, 0xffe6e05c, 0xff9ccf5a, 0xffe0956a, 0xff4fd09a, 0xffa5b4c8 };
    return Colour (isPositiveAndBelow (c, (int) std::size (colours)) ? colours[c] : colours[9]);
}

//============================================================================== look
Look::Look()
{
    regular = Typeface::createSystemTypefaceFor (BinaryData::InterRegular_ttf, BinaryData::InterRegular_ttfSize);
    semibold = Typeface::createSystemTypefaceFor (BinaryData::InterSemiBold_ttf, BinaryData::InterSemiBold_ttfSize);
    setColour (PopupMenu::backgroundColourId, raised);
    setColour (PopupMenu::textColourId, text);
    setColour (PopupMenu::highlightedBackgroundColourId, accent);
    setColour (PopupMenu::highlightedTextColourId, background);
    setColour (TooltipWindow::backgroundColourId, raised);
    setColour (TooltipWindow::textColourId, text);
    setColour (TooltipWindow::outlineColourId, line);
    setColour (TextEditor::backgroundColourId, background);
    setColour (TextEditor::textColourId, text);
    setColour (TextEditor::highlightColourId, accent.withAlpha (0.4f));
    setColour (TextEditor::focusedOutlineColourId, accent);
    setColour (TextEditor::outlineColourId, line);
    setColour (ScrollBar::thumbColourId, Colour (0xff4a515d));
    setColour (CaretComponent::caretColourId, accent);
}
Font Look::font (float height, bool bold) const { return Font (FontOptions (bold ? semibold : regular).withHeight (height * scale * 1.12f)); }
Typeface::Ptr Look::getTypefaceForFont (const Font& f) { return f.getTypefaceName() == Font::getDefaultSansSerifFontName() ? (f.isBold() ? semibold : regular) : LookAndFeel_V4::getTypefaceForFont (f); }

void Look::drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = b.getToggleState();
    g.setColour (on ? accent : raised.brighter (down ? 0.2f : over ? 0.1f : 0.0f));
    g.setOpacity (b.isEnabled() ? 1.0f : 0.45f);
    g.fillRoundedRectangle (r, 5.0f * scale);
}
void Look::drawButtonText (Graphics& g, TextButton& b, bool, bool)
{
    g.setColour ((b.getToggleState() ? background : text).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.45f));
    g.setFont (font (13.0f, true));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced ((int) (4 * scale), 0), Justification::centred, 1);
}
void Look::drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float, float, Slider::SliderStyle, Slider& s)
{
    const float cy = (float) y + (float) h * 0.5f, t = 4.0f * scale;
    const float alpha = s.isEnabled() ? 1.0f : 0.35f;
    g.setColour (line.withMultipliedAlpha (alpha)); g.fillRoundedRectangle ((float) x, cy - t / 2, (float) w, t, t / 2);
    // Filled from the default value, so a neutral setting shows no bar.
    const float from = s.getDoubleClickReturnValue() > s.getMinimum() ? s.getPositionOfValue (s.getDoubleClickReturnValue()) : (float) x;
    g.setColour (accent.withMultipliedAlpha (alpha)); g.fillRoundedRectangle (jmin (from, pos), cy - t / 2, std::abs (pos - from), t, t / 2);
    const float r = 6.0f * scale;
    g.setColour (text.withMultipliedAlpha (alpha)); g.fillEllipse (pos - r, cy - r, r * 2, r * 2);
}
void Look::drawCornerResizer (Graphics& g, int w, int h, bool over, bool)
{
    g.setColour (over ? text : dim);
    for (float i : { 0.35f, 0.6f, 0.85f }) g.drawLine ((float) w * i, (float) h * 0.95f, (float) w * 0.95f, (float) h * i, 1.3f);
}

Knob::Knob (Look& l, String c, double lo, double hi, double step, double def, std::function<String (double)> t) : look (l), caption (std::move (c)), text (std::move (t))
{
    slider.setSliderStyle (Slider::LinearHorizontal);
    slider.setTextBoxStyle (Slider::NoTextBox, true, 0, 0);
    slider.setRange (lo, hi, step);
    slider.setValue (def, dontSendNotification);
    slider.setDoubleClickReturnValue (true, def);
    slider.setWantsKeyboardFocus (false);
    slider.onValueChange = [this] { repaint(); };
    addAndMakeVisible (slider);
}
void Knob::resized() { auto r = getLocalBounds(); r.removeFromTop (r.getHeight() / 2); slider.setBounds (r); }
void Knob::paint (Graphics& g)
{
    auto r = getLocalBounds(); r = r.removeFromTop (r.getHeight() / 2).reduced ((int) (4 * look.scale), 0);
    g.setFont (look.font (12.0f));
    const float a = isEnabled() ? 1.0f : 0.4f;
    g.setColour (::text.withMultipliedAlpha (a)); g.drawText (text (slider.getValue()), r, Justification::centredRight);
    g.setColour (dim.withMultipliedAlpha (a)); g.drawText (caption, r, Justification::centredLeft);
}

//============================================================================== waveform
float WaveView::xOf (double s) const { return (float) ((s - viewStart) / viewLength * getWidth()); }
double WaveView::sampleAt (float x) const { return viewStart + x / jmax (1, getWidth()) * viewLength; }

void WaveView::kitChanged (bool newLoop)
{
    if (newLoop) { viewStart = 0; viewLength = editor.kit != nullptr ? editor.kit->loop->audio->getNumSamples() : 1; playhead = -1; }
    hoverMarker = hoverSlice = -1; cache = {}; repaint();
}
void WaveView::setPlayhead (double p) { if (p != playhead) { playhead = p; repaint(); } }
void WaveView::setView (double start, double length)
{
    if (editor.kit == nullptr) return;
    const double total = editor.kit->loop->audio->getNumSamples();
    viewLength = jlimit (jmin (400.0, total), total, length); viewStart = jlimit (0.0, total - viewLength, start);
    cache = {}; repaint();
}
int WaveView::markerAt (Point<float> p) const
{
    if (editor.kit == nullptr) return -1;
    int best = -1; float distance = 6.0f * editor.look.scale;
    for (size_t i = 0; i < editor.kit->slices.size(); ++i)
    {
        const float d = std::abs (xOf (editor.kit->slices[i].start) - p.x);
        if (d < distance) { distance = d; best = (int) i; }
    }
    return best;
}
int WaveView::sliceAt (float x) const
{
    if (editor.kit == nullptr) return -1;
    const double s = sampleAt (x);
    for (size_t i = 0; i < editor.kit->slices.size(); ++i) if (s >= editor.kit->slices[i].start && s < editor.kit->slices[i].end) return (int) i;
    return -1;
}

void WaveView::renderCache()
{
    const float ratio = (float) Component::getApproximateScaleFactorForComponent (this) * (float) (getPeer() != nullptr ? getPeer()->getPlatformScaleFactor() : 1.0);
    cache = Image (Image::ARGB, jmax (1, roundToInt ((float) getWidth() * ratio)), jmax (1, roundToInt ((float) getHeight() * ratio)), true);
    Graphics g (cache);
    const auto& k = *editor.kit;
    const float w = (float) cache.getWidth(), h = (float) cache.getHeight();
    const float peak = jmax (0.02f, k.loop->audio->getMagnitude (0, k.loop->audio->getNumSamples()));
    auto sx = [&] (double s) { return (float) ((s - viewStart) / viewLength) * w; };
    auto draw = [&] (double a, double b, Colour c, bool tint)
    {
        const float x0 = jmax (0.0f, std::floor (sx (a))), x1 = jmin (w, std::floor (sx (b)));
        if (x1 <= x0) return;
        if (tint) { g.setColour (c.withAlpha (0.09f)); g.fillRect (x0, 0.0f, x1 - x0, h); }
        Graphics::ScopedSaveState state (g);
        const float mid = h * 0.5f, amp = h * 0.44f / peak;
        const double from = viewStart + x0 / w * viewLength, to = viewStart + x1 / w * viewLength;
        drawWave (g, *k.loop->audio, { x0, mid - amp, x1 - x0, amp * 2.0f }, c, from, to, false);
    };
    if (k.slices.empty()) { draw (0, k.loop->audio->getNumSamples(), dim, false); return; }
    if (k.slices.front().start > 0) draw (0, k.slices.front().start, dim, false);
    for (auto& s : k.slices) draw (s.start, s.end, drumColour (k.pads[(size_t) s.pad].mainClass()), true);
}

void WaveView::paint (Graphics& g)
{
    const float u = editor.look.scale;
    Path clip; clip.addRoundedRectangle (getLocalBounds().toFloat(), 7 * u);
    g.reduceClipRegion (clip);
    g.fillAll (panel);
    if (editor.kit == nullptr) return;
    if (! cache.isValid()) renderCache();
    const auto& k = *editor.kit;

    for (size_t i = 0; i < k.slices.size(); ++i)
    {
        const auto& s = k.slices[i];
        const bool selected = editor.processor.getMode() == Processor::Slices ? (int) i == editor.selectedSlice : s.pad == editor.selectedPad;
        if (selected || (int) i == hoverSlice)
        {
            g.setColour (drumColour (k.pads[(size_t) s.pad].mainClass()).withAlpha (selected ? 0.17f : 0.08f));
            g.fillRect (Rectangle<float>::leftTopRightBottom (xOf (s.start), 0, xOf (s.end), (float) getHeight()));
        }
    }
    g.setColour (Colours::white);
    g.drawImage (cache, getLocalBounds().toFloat());
    g.setFont (editor.look.font (11.0f, true));
    for (size_t i = 0; i < k.slices.size(); ++i)
    {
        const auto& s = k.slices[i];
        const float x = (int) i == dragMarker ? xOf (dragSample) : xOf (s.start), width = xOf (s.end) - x;
        if (x < -width || x > (float) getWidth()) continue;
        const auto colour = drumColour (k.pads[(size_t) s.pad].mainClass());
        const bool hot = (int) i == hoverMarker || (int) i == dragMarker;
        g.setColour (hot ? text : colour.withAlpha (0.8f));
        g.fillRect (x, 0.0f, hot ? 2.0f * u : 1.0f * u, (float) getHeight());
        auto name = k.pads[(size_t) s.pad].name;
        auto fits = [&] { return GlyphArrangement::getStringWidth (g.getCurrentFont(), name) + 13 * u < width; };
        if (! fits()) name = shortName (k.pads[(size_t) s.pad]);
        if (fits())
        {
            const float wanted = GlyphArrangement::getStringWidth (g.getCurrentFont(), name) + 8 * u;
            const Rectangle<float> tag (x + 3 * u, 4 * u, wanted, 15 * u);
            g.setColour (panel.withAlpha (0.85f)); g.fillRoundedRectangle (tag, 3 * u);
            g.setColour (colour); g.drawText (name, tag.reduced (4 * u, 0), Justification::centredLeft, true);
        }
    }
    if (playhead >= 0) { g.setColour (text); g.fillRect (xOf (playhead), 0.0f, 1.5f * u, (float) getHeight()); }
}

void WaveView::mouseMove (const MouseEvent& e)
{
    const int m = markerAt (e.position), s = sliceAt (e.position.x);
    if (m != hoverMarker || s != hoverSlice) { hoverMarker = m; hoverSlice = s; repaint(); }
    setMouseCursor (m >= 0 ? MouseCursor::LeftRightResizeCursor : MouseCursor::NormalCursor);
}
void WaveView::mouseExit (const MouseEvent&) { hoverMarker = hoverSlice = -1; repaint(); }
void WaveView::mouseDown (const MouseEvent& e)
{
    if (editor.kit == nullptr) { editor.chooseFile(); return; }
    const int s = sliceAt (e.position.x);
    if (e.mods.isPopupMenu()) { const int m = markerAt (e.position); if (m >= 0 || s >= 0) editor.sliceMenu (m >= 0 ? m : s); return; }
    if (const int m = markerAt (e.position); m >= 0) { dragMarker = m; dragSample = editor.kit->slices[(size_t) m].start; return; }
    if (s < 0) return;
    const int pad = editor.kit->slices[(size_t) s].pad;
    editor.selectSlice (s); editor.selectPad (pad);
    editor.processor.audition (editor.processor.getMode() == Processor::Slices ? s : pad);
}
void WaveView::mouseDrag (const MouseEvent& e)
{
    if (dragMarker < 0) return;
    const auto& sl = editor.kit->slices; const double gap = editor.kit->loop->sampleRate * 0.01;
    const double lo = dragMarker > 0 ? sl[(size_t) dragMarker - 1].start + gap : 0, hi = sl[(size_t) dragMarker].end - gap;
    dragSample = jlimit (lo, jmax (lo, hi), sampleAt (e.position.x)); repaint();
}
void WaveView::mouseUp (const MouseEvent& e)
{
    if (dragMarker < 0) return;
    std::vector<int> positions; for (auto& s : editor.kit->slices) positions.push_back (s.start);
    positions[(size_t) dragMarker] = (int) dragSample; dragMarker = -1;
    if (e.mouseWasDraggedSinceMouseDown()) editor.processor.setSlicePositions (positions);
}
void WaveView::mouseDoubleClick (const MouseEvent& e)
{
    if (editor.kit == nullptr || markerAt (e.position) >= 0) return;
    std::vector<int> positions { (int) sampleAt (e.position.x) };
    for (auto& s : editor.kit->slices) positions.push_back (s.start);
    editor.processor.setSlicePositions (positions);
}
void WaveView::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY)) { setView (viewStart - (w.deltaX != 0 ? w.deltaX : w.deltaY) * viewLength * 0.4, viewLength); return; }
    const double anchor = sampleAt (e.position.x), length = viewLength * std::pow (0.3, (double) w.deltaY);
    setView (anchor - e.position.x / getWidth() * length, length);
}

//============================================================================== pads
void PadCard::paint (Graphics& g)
{
    const auto& k = *editor.kit; const float u = editor.look.scale;
    const bool isSlice = editor.processor.getMode() == Processor::Slices;
    if (index >= (int) (isSlice ? k.slices.size() : k.pads.size())) return;
    const auto& pad = k.pads[(size_t) (isSlice ? k.slices[(size_t) index].pad : index)];
    const bool selected = isSlice ? editor.selectedSlice == index : editor.selectedPad == index;
    const auto colour = drumColour (pad.mainClass());
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (raised.interpolatedWith (colour, 0.10f + 0.45f * glow).brighter (isMouseOver() ? 0.07f : 0.0f));
    g.fillRoundedRectangle (r, 7 * u);
    if (selected) { g.setColour (colour); g.drawRoundedRectangle (r.reduced (0.5f), 7 * u, 1.8f * u); }
    r = r.reduced (9 * u, 7 * u);

    auto top = r.removeFromTop (17 * u);
    const int note = Processor::firstNote + index;
    g.setFont (editor.look.font (11.5f)); g.setColour (dim);
    if (note < 128) g.drawText (flNoteName (note), top.removeFromRight (30 * u), Justification::centredRight);
    g.setFont (editor.look.font (14.0f, true)); g.setColour (text);
    g.drawText (isSlice ? String (index + 1) + "  " + pad.name : pad.name, top, Justification::centredLeft, true);

    auto bottom = r.removeFromBottom (14 * u);
    g.setFont (editor.look.font (11.5f)); g.setColour (dim);
    String info;
    if (isSlice) info = (pad.hits.size() > 1 ? "Hit " + String (std::find (pad.hits.begin(), pad.hits.end(), index) - pad.hits.begin() + 1) + ", " : String()) + String ((k.slices[(size_t) index].end - k.slices[(size_t) index].start) / k.loop->sampleRate, 2) + " s";
    else if (pad.isolated != nullptr) info = "separated from " + String (dls::className (pad.removed.empty() ? -1 : pad.removed[0]));
    else info = String (pad.hits.size()) + (pad.hits.size() == 1 ? " hit" : " hits");
    g.drawText (info, bottom, Justification::centredLeft, true);

    r = r.reduced (0, 3 * u);
    const auto colourNow = colour.withAlpha (0.9f);
    if (isSlice) { const auto& s = k.slices[(size_t) index]; drawWave (g, *k.loop->audio, r, colourNow, s.start, s.end); }
    else if (pad.rendered != nullptr) drawWave (g, *pad.rendered, r, colourNow, 0, jmin ((double) pad.rendered->getNumSamples(), k.loop->sampleRate * 0.6));
}
void PadCard::mouseDown (const MouseEvent& e)
{
    dragging = false;
    const bool isSlice = editor.processor.getMode() == Processor::Slices;
    if (isSlice) { editor.selectSlice (index); editor.selectPad (editor.kit->slices[(size_t) index].pad); } else editor.selectPad (index);
    if (e.mods.isPopupMenu()) { if (isSlice) editor.sliceMenu (index); else editor.padMenu (index); return; }
    editor.processor.audition (index);
}
void PadCard::mouseDrag (const MouseEvent& e)
{
    if (dragging || e.mods.isPopupMenu() || e.getDistanceFromDragStart() < 6) return;
    dragging = true;
    const auto f = editor.processor.getMode() == Processor::Slices ? editor.processor.writeSlice (index) : editor.processor.writePad (index);
    editor.dragFilesOut (f == File() ? StringArray() : StringArray (f.getFullPathName()), this);
}
void PadCard::mouseUp (const MouseEvent&) { dragging = false; }
void PadCard::mouseDoubleClick (const MouseEvent& e) { if (! e.mods.isPopupMenu() && editor.processor.getMode() == Processor::Drums) editor.renamePad (index); }

void DragTile::paint (Graphics& g)
{
    const float u = editor.look.scale;
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (isMouseOver() && isEnabled() ? raised.brighter (0.1f) : raised.withAlpha (isEnabled() ? 0.6f : 0.3f)); g.fillRoundedRectangle (r, 5 * u);
    Path outline; outline.addRoundedRectangle (r, 5 * u);
    const float dash[] = { 3 * u, 3 * u }; Path dashed; PathStrokeType (1.0f * u).createDashedStroke (dashed, outline, dash, 2);
    g.setColour (dim.withMultipliedAlpha (isEnabled() ? 1.0f : 0.4f)); g.fillPath (dashed);
    g.setColour (::text.withMultipliedAlpha (isEnabled() ? 1.0f : 0.4f)); g.setFont (editor.look.font (13.0f, true));
    g.drawFittedText (text, getLocalBounds().reduced (4), Justification::centred, 1);
}
void DragTile::mouseDrag (const MouseEvent& e)
{
    if (dragging || ! isEnabled() || e.getDistanceFromDragStart() < 5) return;
    dragging = true; editor.dragFilesOut (files(), this);
}

//============================================================================== editor
static String percent (double v) { return String (roundToInt (v * 100)) + " %"; }
static String signedPercent (double v) { return (v > 0.004 ? "+" : "") + percent (v); }
static String hertz (double v) { return v < 1000 ? String (roundToInt (v)) + " Hz" : String (v / 1000, v < 10000 ? 2 : 1) + " kHz"; }
static String slope (int order) { return String (order * 6) + " dB/oct"; }
static String decibels (double v) { return (v > 0 ? "+" : "") + String (v, 1) + " dB"; }
static String semitones (double v) { return (v > 0 ? "+" : "") + String (v, std::abs (v - std::round (v)) < 0.005 ? 0 : 2) + " st"; }

Editor::Editor (Processor& p)
    : AudioProcessorEditor (p), processor (p),
      sensitivity (look, "Hit sensitivity", 0, 1, 0.01, 0.5, percent),
      grouping (look, "Merge similar", 0, 1, 0.01, 0.5, percent),
      volume (look, "Volume", -36, 12, 0.1, 0, decibels),
      padGain (look, "Gain", -24, 12, 0.1, 0, decibels),
      padPunch (look, "Punch", -1, 1, 0.01, 0, signedPercent),
      padPitch (look, "Pitch", -24, 24, 0.01, 0, semitones),
      padLength (look, "Length", 0.05, 1, 0.01, 1, percent),
      padLowCut (look, "Low cut", Pad::lowCutOff, Pad::highCutOff, 1, Pad::lowCutOff, [] (double v) { return v <= Pad::lowCutOff ? String ("Off") : hertz (v); }),
      padHighCut (look, "High cut", Pad::lowCutOff, Pad::highCutOff, 1, Pad::highCutOff, [] (double v) { return v >= Pad::highCutOff ? String ("Off") : hertz (v); }),
      midiTile (*this, "Drag MIDI", [this] { auto f = processor.writeMidi(); return f == File() ? StringArray() : StringArray (f.getFullPathName()); }),
      loopTile (*this, "Drag loop", [this] { auto f = processor.writeLoop(); return f == File() ? StringArray() : StringArray (f.getFullPathName()); }),
      allTile (*this, "Drag all", [this] { StringArray a; for (auto& f : processor.writeAllPads()) a.add (f.getFullPathName()); return a; }),
      padTile (*this, "Drag sample", [this]
      {
          auto f = processor.getMode() == Processor::Slices && selectedSlice >= 0 ? processor.writeSlice (selectedSlice) : processor.writePad (selectedPad);
          return f == File() ? StringArray() : StringArray (f.getFullPathName());
      }),
      volumeAttachment (p.params, "gain", volume.slider), gateAttachment (p.params, "gate", gate)
{
    setLookAndFeel (&look); tooltips.setLookAndFeel (&look);
    for (auto* b : { &open, &browse, &play, &exportAll, &drums, &slices, &gate, &previousHit, &nextHit, &reverse, &rename, &lowOrder, &highOrder }) { b->setWantsKeyboardFocus (false); addAndMakeVisible (b); }
    for (auto* c : std::initializer_list<Component*> { &sensitivity, &grouping, &volume, &padGain, &padPunch, &padPitch, &padLength, &padLowCut, &padHighCut, &midiTile, &loopTile, &allTile, &padTile, &wave, &viewport }) addAndMakeVisible (c);
    viewport.setViewedComponent (&grid, false); viewport.setScrollBarsShown (true, false);
    gate.setClickingTogglesState (true);

    open.setTooltip ("Load a drum loop. You can also drop a file anywhere on this window.");
    play.setTooltip ("Play the original loop");
    exportAll.setTooltip ("Save every drum as a WAV file and show the folder");
    drums.setTooltip ("Keys play one sample per drum, starting at C5");
    slices.setTooltip ("Keys play every slice of the loop in order, starting at C5");
    gate.setTooltip ("On: a sound stops when the key is released. Off: it always plays to its end.");
    midiTile.setTooltip ("Drag onto the playlist or piano roll: the loop's rhythm as notes");
    loopTile.setTooltip ("Drag the whole original loop out as one sample");
    allTile.setTooltip ("Drag every drum sample out at once");
    sensitivity.slider.setTooltip ("Higher finds quieter hits. Starts over from automatic slice markers.");
    grouping.slider.setTooltip ("Higher merges hits that sound alike, lower tells them apart");
    padPunch.slider.setTooltip ("Right makes the attack louder, left makes it softer. Timing adapts to the drum.");
    previousHit.setTooltip ("Use another hit of this drum"); nextHit.setTooltip ("Use another hit of this drum");

    browse.setTooltip ("Find loops on looperman.com and load them straight into the plugin");
    browse.setVisible (LoopBrowser::isSupported());
    browse.onClick = [this] { showBrowser (! isBrowserOpen()); };
    open.onClick = [this] { chooseFile(); };
    play.onClick = [this] { processor.toggleLoop(); };
    exportAll.onClick = [this]
    {
        const auto files = processor.writeAllPads();
        if (files.isEmpty()) { say ("Could not write to " + processor.exportFolder().getFullPathName()); return; }
        say (String (files.size()) + " samples saved"); files[0].revealToUser();
    };
    drums.onClick = [this] { processor.setMode (Processor::Drums); refresh(); };
    slices.onClick = [this] { processor.setMode (Processor::Slices); refresh(); };
    sensitivity.slider.setValue (processor.sensitivity, dontSendNotification);
    grouping.slider.setValue (processor.grouping, dontSendNotification);
    sensitivity.slider.onValueChange = [this] { sensitivity.repaint(); processor.sensitivity = (float) sensitivity.slider.getValue(); processor.reslice (false); };
    grouping.slider.onValueChange = [this] { grouping.repaint(); processor.grouping = (float) grouping.slider.getValue(); processor.reslice (true); };

    auto edit = [this] (std::function<void (Pad&)> f) { processor.editPad (selectedPad, f); };
    padGain.slider.onValueChange = [this, edit] { padGain.repaint(); edit ([v = (float) padGain.slider.getValue()] (Pad& x) { x.gainDb = v; }); };
    padPunch.slider.onValueChange = [this, edit] { padPunch.repaint(); edit ([v = (float) padPunch.slider.getValue()] (Pad& x) { x.punch = v; }); };
    padPitch.slider.detent = 6;
    padPitch.slider.setTooltip ("Locks to steps of 6 semitones. Hold Shift for single semitones, double-click for 0.");
    padPitch.slider.onValueChange = [this, edit] { padPitch.repaint(); edit ([v = (float) padPitch.slider.getValue()] (Pad& x) { x.semitones = v; }); };
    padLength.slider.onValueChange = [this, edit] { padLength.repaint(); edit ([v = (float) padLength.slider.getValue()] (Pad& x) { x.length = v; }); };
    padLowCut.slider.setSkewFactorFromMidPoint (640); padHighCut.slider.setSkewFactorFromMidPoint (640);
    padLowCut.slider.onValueChange = [this, edit] { padLowCut.repaint(); edit ([v = (float) padLowCut.slider.getValue()] (Pad& x) { x.lowCut = v; }); };
    padHighCut.slider.onValueChange = [this, edit] { padHighCut.repaint(); edit ([v = (float) padHighCut.slider.getValue()] (Pad& x) { x.highCut = v; }); };
    lowOrder.onClick = [this] { orderMenu (lowOrder, &Pad::lowOrder); }; highOrder.onClick = [this] { orderMenu (highOrder, &Pad::highOrder); };
    lowOrder.setTooltip ("Steepness of the low cut"); highOrder.setTooltip ("Steepness of the high cut");
    for (auto* s : { &padGain.slider, &padPunch.slider, &padPitch.slider, &padLength.slider, &padLowCut.slider, &padHighCut.slider }) s->onDragEnd = [this] { if (processor.getMode() == Processor::Drums) processor.audition (selectedPad); };
    reverse.onClick = [edit] { edit ([] (Pad& x) { x.reverse = ! x.reverse; }); };
    auto step = [this, edit] (int d) { edit ([d] (Pad& x) { const int n = (int) x.hits.size(); if (n > 0) x.chosen = (x.chosen + d + n) % n; }); if (processor.getMode() == Processor::Drums) processor.audition (selectedPad); };
    previousHit.onClick = [step] { step (-1); }; nextHit.onClick = [step] { step (1); };
    rename.onClick = [this] { renamePad (selectedPad); };
    nameEditor.setSelectAllWhenFocused (true);
    nameEditor.onReturnKey = [this]
    {
        const auto name = nameEditor.getText().trim(); const int pad = namingPad;
        namingPad = -1; nameEditor.setVisible (false); nameEditor.giveAwayKeyboardFocus();
        if (name.isNotEmpty()) processor.editPad (pad, [name] (Pad& x) { x.name = name; x.renamed = true; });
    };
    nameEditor.onEscapeKey = [this] { namingPad = -1; nameEditor.setVisible (false); nameEditor.giveAwayKeyboardFocus(); };
    nameEditor.onFocusLost = [this] { if (namingPad >= 0) nameEditor.onReturnKey(); };
    addChildComponent (nameEditor);

    for (size_t i = 0; i < seenNotes.size(); ++i) seenNotes[i] = processor.noteCount[i];
    setWantsKeyboardFocus (false);
    const auto size = processor.editorSize;
    setResizable (true, true);
    setResizeLimits (640, 440, 4000, 3000);
    setSize (size.x, size.y);
    processor.addChangeListener (this);
    refresh();
    startTimerHz (30);
}

Editor::~Editor()
{
    processor.removeChangeListener (this);
    nameEditor.onFocusLost = nullptr;
    tooltips.setLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

void Editor::refresh()
{
    kit = processor.getKit();
    const auto loop = kit != nullptr ? kit->loop : nullptr;
    const int mode = processor.getMode();
    const bool newLoop = loop != shownLoop;
    shownLoop = loop; shownMode = mode;
    if (newLoop) { selectedPad = 0; selectedSlice = -1; }
    selectedPad = kit != nullptr ? jlimit (0, jmax (0, (int) kit->pads.size() - 1), selectedPad) : 0;
    if (kit == nullptr || selectedSlice >= (int) kit->slices.size()) selectedSlice = -1;
    if (! sensitivity.slider.isMouseButtonDown()) { sensitivity.slider.setValue (processor.sensitivity, dontSendNotification); sensitivity.repaint(); }
    if (! grouping.slider.isMouseButtonDown()) { grouping.slider.setValue (processor.grouping, dontSendNotification); grouping.repaint(); }
    drums.setToggleState (mode == Processor::Drums, dontSendNotification);
    slices.setToggleState (mode == Processor::Slices, dontSendNotification);

    const size_t count = kit == nullptr ? 0 : mode == Processor::Slices ? kit->slices.size() : kit->pads.size();
    while (cards.size() > count) cards.pop_back();
    while (cards.size() < count)
    {
        cards.push_back (std::make_unique<PadCard> (*this, (int) cards.size()));
        cards.back()->setTooltip ("Click to hear it, drag it into the DAW, right-click for more");
        grid.addAndMakeVisible (*cards.back());
    }
    for (auto* c : std::initializer_list<Component*> { &play, &exportAll, &midiTile, &loopTile, &allTile, &sensitivity, &grouping }) c->setEnabled (kit != nullptr);
    for (auto* c : std::initializer_list<Component*> { &drums, &slices, &gate, &sensitivity, &grouping, &volume, &viewport }) c->setVisible (kit != nullptr);
    wave.kitChanged (newLoop);
    updateInspector(); layoutPads(); repaint();
}

void Editor::updateInspector()
{
    const bool has = kit != nullptr && isPositiveAndBelow (selectedPad, (int) kit->pads.size());
    for (auto* c : std::initializer_list<Component*> { &padGain, &padPunch, &padPitch, &padLength, &padLowCut, &padHighCut, &reverse, &rename, &previousHit, &nextHit, &padTile, &lowOrder, &highOrder }) c->setVisible (has);
    if (! has) return;
    const auto& p = kit->pads[(size_t) selectedPad];
    auto set = [] (Knob& k, double v) { if (! k.slider.isMouseButtonDown()) k.slider.setValue (v, dontSendNotification); k.repaint(); };
    set (padGain, p.gainDb); set (padPunch, p.punch); set (padPitch, p.semitones); set (padLength, p.length); set (padLowCut, p.lowCut); set (padHighCut, p.highCut);
    lowOrder.setButtonText (slope (p.lowOrder)); highOrder.setButtonText (slope (p.highOrder));
    reverse.setToggleState (p.reverse, dontSendNotification);
    const bool choice = p.hits.size() > 1 && p.isolated == nullptr;
    const bool drumMode = processor.getMode() == Processor::Drums;   // slices always play the untouched loop
    previousHit.setEnabled (choice && drumMode); nextHit.setEnabled (choice && drumMode); reverse.setEnabled (drumMode); lowOrder.setEnabled (drumMode); highOrder.setEnabled (drumMode);
    for (auto* k : { &padGain, &padPunch, &padPitch, &padLength, &padLowCut, &padHighCut }) { k->setEnabled (drumMode); k->repaint(); }
}

void Editor::orderMenu (TextButton& button, int Pad::* order)
{
    PopupMenu m; m.setLookAndFeel (&look);
    for (int o = 1; o <= 8; ++o)
        m.addItem ("Order " + String (o) + "  (" + slope (o) + ")", true, kit->pads[(size_t) selectedPad].*order == o, [this, o, order] { processor.editPad (selectedPad, [o, order] (Pad& x) { x.*order = o; }); });
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (button).withParentComponent (this));
}

void Editor::selectPad (int i) { selectedPad = i; updateInspector(); repaint(); }
void Editor::selectSlice (int i) { selectedSlice = i; repaint(); }

void Editor::renamePad (int i)
{
    if (kit == nullptr || ! isPositiveAndBelow (i, (int) kit->pads.size())) return;
    selectPad (i); namingPad = i;
    nameEditor.setFont (look.font (15.0f)); nameEditor.setText (kit->pads[(size_t) i].name, false);
    nameEditor.setBounds (inspector.getX() + px (12), inspector.getY() + px (9), px (164), px (26));
    nameEditor.setVisible (true); nameEditor.toFront (true); nameEditor.grabKeyboardFocus();
}

void Editor::padMenu (int i)
{
    PopupMenu m, type, merge; m.setLookAndFeel (&look);
    for (int c = 0; c < dls::NumClasses; ++c)
        type.addItem (dls::className (c), [this, i, c] { processor.editPad (i, [c] (Pad& p) { p.classes = { c }; p.name = dls::className (c); p.renamed = true; }); });
    for (int k = 0; k < (int) kit->pads.size(); ++k) if (k != i) merge.addItem (kit->pads[(size_t) k].name, [this, i, k] { processor.mergePads (i, k); });
    m.addItem ("Rename", [this, i] { renamePad (i); });
    m.addSubMenu ("This is a", type);
    m.addSubMenu ("Merge into", merge, kit->pads.size() > 1);
    m.addSeparator();
    m.addItem ("Save and show file", [this, i] { const auto f = processor.writePad (i); if (f != File()) f.revealToUser(); });
    m.showMenuAsync (PopupMenu::Options().withParentComponent (this).withMousePosition());
}

void Editor::sliceMenu (int i)
{
    PopupMenu m, move; m.setLookAndFeel (&look);
    for (int k = 0; k < (int) kit->pads.size(); ++k) if (k != kit->slices[(size_t) i].pad && kit->pads[(size_t) k].isolated == nullptr) move.addItem (kit->pads[(size_t) k].name, [this, i, k] { processor.moveSlice (i, k); });
    move.addSeparator(); move.addItem ("New drum", [this, i] { processor.moveSlice (i, -1); });
    m.addSubMenu ("Move hit to", move);
    m.addItem ("Remove this marker", kit->slices.size() > 1, false, [this, i]
    {
        std::vector<int> positions; for (int k = 0; k < (int) kit->slices.size(); ++k) if (k != i) positions.push_back (kit->slices[(size_t) k].start);
        processor.setSlicePositions (positions);
    });
    m.addSeparator();
    m.addItem ("Save and show file", [this, i] { const auto f = processor.writeSlice (i); if (f != File()) f.revealToUser(); });
    m.showMenuAsync (PopupMenu::Options().withParentComponent (this).withMousePosition());
}

void Editor::dragFilesOut (const StringArray& files, Component* source)
{
    if (files.isEmpty()) { say ("Could not write to " + processor.exportFolder().getFullPathName()); return; }
    draggingOut = true;                                    // so that our own drag is not taken as a new loop
    Component::SafePointer<Editor> safe (this);
    if (! DragAndDropContainer::performExternalDragDropOfFiles (files, false, source, [safe] { MessageManager::callAsync ([safe] { if (safe != nullptr) safe->draggingOut = false; }); }))
        draggingOut = false;
}

void Editor::chooseFile()
{
    chooser = std::make_unique<FileChooser> ("Open a drum loop", File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& c) { if (c.getResult().existsAsFile()) processor.load (c.getResult()); });
}

bool Editor::isInterestedInFileDrag (const StringArray& files)
{
    return ! draggingOut && files.size() > 0 && File (files[0]).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3");
}
void Editor::filesDropped (const StringArray& files, int, int) { dropHover = false; repaint(); if (! draggingOut) processor.load (File (files[0])); }
void Editor::mouseUp (const MouseEvent&) { if (kit == nullptr && ! processor.isBusy()) chooseFile(); }
void Editor::say (const String& s) { toast = s; toastTicks = 150; repaint(); }

void Editor::timerCallback()
{
    if (processor.getMode() != shownMode) refresh();       // automated by the host
    for (size_t i = 0; i < seenNotes.size(); ++i)
    {
        const auto n = processor.noteCount[i].load();
        if (n != seenNotes[i]) { seenNotes[i] = n; const int c = (int) i - Processor::firstNote; if (isPositiveAndBelow (c, (int) cards.size())) cards[(size_t) c]->flash(); }
    }
    for (auto& c : cards) c->tick();
    wave.setPlayhead (processor.getLoopPosition());
    const auto label = processor.isLoopPlaying() ? "Stop" : "Play loop";
    if (play.getButtonText() != label) { play.setButtonText (label); play.setToggleState (processor.isLoopPlaying(), dontSendNotification); }
    if (toastTicks > 0 && --toastTicks == 0) { toast = {}; repaint(); }
}

void Editor::resized()
{
    processor.editorSize = { getWidth(), getHeight() };
    look.scale = jlimit (0.8f, 2.2f, jmin ((float) getWidth() / 1000.0f, (float) getHeight() / 680.0f));
    const int gap = px (10);
    auto r = getLocalBounds().reduced (px (14), px (10));

    header = r.removeFromTop (px (40));
    auto h = header.reduced (0, px (5));
    const int buttons = 84 * 4 + 92 + 64 + 6 * 6 + (LoopBrowser::isSupported() ? 92 + 6 : 0);
    const float squeeze = jlimit (0.7f, 1.0f, (float) (h.getWidth() - px (90)) / (float) px ((float) buttons));   // keeps room for the loop's name
    auto right = [&] (Component& c, int w) { c.setBounds (h.removeFromRight (px ((float) w * squeeze))); h.removeFromRight (px (6 * squeeze)); };
    right (allTile, 84); right (loopTile, 84); right (midiTile, 92); right (exportAll, 84); right (play, 84); right (open, 64); if (LoopBrowser::isSupported()) right (browse, 92);
    header = h;
    r.removeFromTop (px (6));

    inspector = r.removeFromBottom (px (102)); r.removeFromBottom (gap);
    auto in = inspector.reduced (px (12), px (8));
    auto left = in.removeFromLeft (px (160)); in.removeFromLeft (px (14));
    left.removeFromTop (px (28));                          // the drum's name is painted here
    auto row = left.removeFromTop (px (24));
    previousHit.setBounds (row.removeFromLeft (px (26))); nextHit.setBounds (row.removeFromRight (px (26)));
    left.removeFromTop (px (6));
    rename.setBounds (left.removeFromLeft (left.getWidth() / 2 - px (2))); left.removeFromLeft (px (4)); reverse.setBounds (left);
    auto side = in.removeFromRight (px (112)); in.removeFromRight (px (14));
    padTile.setBounds (side);
    auto upper = in.removeFromTop (in.getHeight() / 2);
    const int knob = (upper.getWidth() - 3 * px (12)) / 4;
    for (auto* k : { &padGain, &padPunch, &padPitch, &padLength }) { k->setBounds (upper.removeFromLeft (knob)); upper.removeFromLeft (px (12)); }
    const int half = (in.getWidth() - px (12)) / 2;
    auto filters = [&] (Rectangle<int> area, Knob& k, TextButton& b) { b.setBounds (area.removeFromRight (px (84)).withSizeKeepingCentre (px (84), px (24))); area.removeFromRight (px (6)); k.setBounds (area); };
    filters (in.removeFromLeft (half), padLowCut, lowOrder); in.removeFromLeft (px (12)); filters (in, padHighCut, highOrder);

    waveArea = r.removeFromTop (jlimit (px (90), px (420), (int) ((float) r.getHeight() * 0.38f))); wave.setBounds (waveArea);
    r.removeFromTop (px (8));
    strip = r.removeFromTop (px (40)); r.removeFromTop (px (8));
    auto s = strip;
    auto toggles = s.removeFromLeft (px (136)).reduced (0, px (6));
    drums.setBounds (toggles.removeFromLeft (px (66))); toggles.removeFromLeft (px (4)); slices.setBounds (toggles);
    s.removeFromLeft (px (8)); gate.setBounds (s.removeFromLeft (px (52)).reduced (0, px (6)));
    s.removeFromLeft (px (16));
    const int each = (s.getWidth() - 2 * px (14)) / 3;
    for (auto* k : { &sensitivity, &grouping, &volume }) { k->setBounds (s.removeFromLeft (each)); s.removeFromLeft (px (14)); }

    viewport.setBounds (r); viewport.setScrollBarThickness (px (9));
    layoutPads();
    if (browser != nullptr)
    {
        browser->setScale (look.scale);
        browser->setBounds (getLocalBounds().withTop (wave.getY()).reduced (px (14), 0).withTrimmedBottom (px (16)));   // the resize corner stays free
    }
}

void Editor::showBrowser (bool shouldShow)
{
    if (shouldShow && browser == nullptr)
    {
        browser = std::make_unique<LoopBrowser> (Processor::exportRoot().getChildFile ("Looperman"));
        browser->font = [this] (float h, bool b) { return look.font (h, b); };
        browser->onClose = [this] { showBrowser (false); };
        browser->onDownloaded = [this] (File f) { showBrowser (false); processor.load (f); };
        addChildComponent (*browser);
        resized();
    }
    if (browser != nullptr) { browser->setVisible (shouldShow); if (shouldShow) browser->toFront (false); }
    browse.setToggleState (shouldShow, dontSendNotification);
    repaint();
}

void Editor::layoutPads()
{
    const int count = (int) cards.size(), gap = px (8);
    if (count == 0) { grid.setSize (viewport.getWidth(), 1); return; }
    const int minWidth = px (158), minHeight = px (84);
    auto place = [&] (int width)
    {
        const int columns = jlimit (1, jmax (1, (width + gap) / (minWidth + gap)), count), rows = (count + columns - 1) / columns;
        const int height = jlimit (minHeight, px (150), (viewport.getHeight() - gap * (rows - 1)) / rows);
        const float w = jmin ((float) px (260), (float) (width - gap * (columns - 1)) / (float) columns);
        for (int i = 0; i < count; ++i)
        {
            const float x = (float) (i % columns) * (w + (float) gap);
            cards[(size_t) i]->setBounds (Rectangle<float> (x, (float) ((i / columns) * (height + gap)), w, (float) height).toNearestInt());
        }
        return rows * (height + gap) - gap;
    };
    int width = viewport.getWidth(), height = place (width);
    if (height > viewport.getHeight()) { width -= viewport.getScrollBarThickness() + px (4); height = place (width); }
    grid.setSize (width, height);
}

void Editor::paint (Graphics& g)
{
    g.fillAll (background);
    auto h = header;
    g.setColour (text); g.setFont (look.font (16.0f, true));
    if (kit == nullptr) { g.drawText ("Drum Loop Splitter", h, Justification::centredLeft); }
    else
    {
        g.drawText (kit->loop->name, h.removeFromTop (h.getHeight() * 11 / 20), Justification::centredLeft, true);
        String info = String (kit->pads.size()) + " sounds, " + String (kit->slices.size()) + " hits";
        if (kit->bpm > 0) info << ", " << String (kit->bpm, std::abs (kit->bpm - std::round (kit->bpm)) < 0.05 ? 0 : 1) << " BPM";
        g.setColour (dim); g.setFont (look.font (12.5f)); g.drawText (info, h, Justification::centredLeft, true);
    }
    if (kit != nullptr && isPositiveAndBelow (selectedPad, (int) kit->pads.size()))
    {
        g.setColour (panel); g.fillRoundedRectangle (inspector.toFloat(), 7 * look.scale);
        const auto& p = kit->pads[(size_t) selectedPad];
        g.setColour (drumColour (p.mainClass())); g.setFont (look.font (15.0f, true));
        g.drawText (p.name, inspector.getX() + px (12), inspector.getY() + px (7), px (164), px (22), Justification::centredLeft, true);
        g.setColour (dim); g.setFont (look.font (12.0f));
        g.drawText ("Hit " + String (p.chosen + 1) + "/" + String (jmax (1, (int) p.hits.size())), previousHit.getBounds().withLeft (previousHit.getRight()).withRight (nextHit.getX()), Justification::centred);
    }
}

void Editor::paintOverChildren (Graphics& g)
{
    if (isBrowserOpen()) return;
    const float u = look.scale;
    if (kit == nullptr || dropHover)
    {
        auto r = (kit == nullptr ? getLocalBounds().withTop (wave.getY()).reduced (px (14), px (0)).withTrimmedBottom (px (12)) : getLocalBounds().reduced (px (14))).toFloat();
        g.setColour (background.withAlpha (kit == nullptr ? 1.0f : 0.9f)); g.fillRect (r.expanded (2));
        g.setColour (dropHover ? accent : line); Path p, d; p.addRoundedRectangle (r.reduced (2), 10 * u);
        const float dash[] = { 7 * u, 6 * u }; PathStrokeType (1.8f * u).createDashedStroke (d, p, dash, 2); g.fillPath (d);
        g.setColour (text); g.setFont (look.font (21.0f, true));
        g.drawText (processor.isBusy() ? "Listening..." : "Drop a drum loop here", r.withTrimmedBottom (30 * u), Justification::centred);
        g.setColour (dim); g.setFont (look.font (13.5f));
        if (! processor.isBusy()) g.drawText ("or click to choose a WAV, AIFF, FLAC, OGG or MP3 file", r.withTrimmedTop (34 * u), Justification::centred);
    }
    const auto note = toast.isNotEmpty() ? toast : processor.getMessage();
    if (note.isNotEmpty())
    {
        const auto f = look.font (13.0f, true);
        auto r = Rectangle<float> (jmin ((float) getWidth() - 20, GlyphArrangement::getStringWidth (f, note) + 30 * u), 30 * u).withCentre ({ (float) getWidth() / 2, (float) inspector.getY() - 22 * u });
        g.setColour (accent); g.fillRoundedRectangle (r, 15 * u);
        g.setColour (background); g.setFont (f); g.drawText (note, r, Justification::centred, true);
    }
}
