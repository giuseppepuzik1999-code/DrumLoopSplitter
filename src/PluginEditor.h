#pragma once
#include "PluginProcessor.h"
#include "LoopBrowser.h"

juce::Colour drumColour (int drumClass);

class Look final : public juce::LookAndFeel_V4
{
public:
    Look();
    juce::Font font (float height, bool bold = false) const;
    float scale = 1.0f;

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
    void drawLinearSlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
    int getSliderThumbRadius (juce::Slider&) override { return (int) (6 * scale); }
    juce::Font getPopupMenuFont() override { return font (14.0f); }
    juce::Font getLabelFont (juce::Label& l) override { return font (l.getFont().getHeight() / scale, l.getFont().isBold()); }
    void drawCornerResizer (juce::Graphics&, int, int, bool, bool) override;
    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;
private:
    juce::Typeface::Ptr regular, semibold;
};

// A slider that can lock onto coarse steps when dragged or scrolled. Holding Shift uses whole units instead.
class StepSlider final : public juce::Slider
{
public:
    double detent = 0;                                   // 0 = no steps
    static double step (double detent, bool fine) { return fine ? 1.0 : detent; }
    double snapValue (double value, DragMode mode) override
    {
        if (detent <= 0 || mode == notDragging) return value;
        const double s = step (detent, juce::ModifierKeys::currentModifiers.isShiftDown());
        return std::round (value / s) * s;
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (detent <= 0) { Slider::mouseWheelMove (e, w); return; }
        const float amount = std::abs (w.deltaY) >= std::abs (w.deltaX) ? w.deltaY : -w.deltaX;   // Shift can turn the wheel sideways
        if (! isEnabled() || w.isInertial || amount == 0.0f) return;
        rolled = amount * rolled < 0 ? amount : rolled + amount;
        if (std::abs (rolled) < 0.15f) return;           // trackpads send many tiny moves
        rolled = 0;
        const double s = step (detent, e.mods.isShiftDown()), now = getValue() / s;
        setValue ((amount > 0) != w.isReversed ? (std::floor (now + 1e-6) + 1) * s : (std::ceil (now - 1e-6) - 1) * s, juce::sendNotificationSync);
    }
private:
    float rolled = 0;
};

// A slider with its caption on the left and its value on the right.
class Knob final : public juce::Component
{
public:
    Knob (Look&, juce::String caption, double lo, double hi, double step, double defaultValue, std::function<juce::String (double)> text);
    void resized() override;
    void paint (juce::Graphics&) override;
    StepSlider slider;
private:
    Look& look; juce::String caption; std::function<juce::String (double)> text;
};

class Editor;

class WaveView final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit WaveView (Editor& e) : editor (e) {}
    void paint (juce::Graphics&) override;
    void resized() override { cache = {}; }
    void kitChanged (bool newLoop);
    void setPlayhead (double);
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
private:
    float xOf (double sample) const;
    double sampleAt (float x) const;
    int markerAt (juce::Point<float>) const;
    int sliceAt (float x) const;
    void renderCache();
    void setView (double start, double length);
    Editor& editor;
    juce::Image cache;
    double viewStart = 0, viewLength = 1, playhead = -1;
    int hoverMarker = -1, hoverSlice = -1, dragMarker = -1; double dragSample = 0;
};

class PadCard final : public juce::Component, public juce::SettableTooltipClient
{
public:
    PadCard (Editor& e, int i) : editor (e), index (i) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void flash() { glow = 1.0f; repaint(); }
    void tick() { if (glow > 0) { glow = glow < 0.05f ? 0 : glow * 0.82f; repaint(); } }
private:
    Editor& editor;
public:
    const int index;
private:
    float glow = 0; bool dragging = false;
};

// Small tile that is dragged into the DAW.
class DragTile final : public juce::Component, public juce::SettableTooltipClient
{
public:
    DragTile (Editor& e, juce::String t, std::function<juce::StringArray()> f) : editor (e), text (std::move (t)), files (std::move (f)) { setMouseCursor (juce::MouseCursor::DraggingHandCursor); }
    void paint (juce::Graphics&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override { dragging = false; }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
private:
    Editor& editor; juce::String text; std::function<juce::StringArray()> files; bool dragging = false;
};

class Editor final : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::ChangeListener, private juce::Timer
{
public:
    explicit Editor (Processor&);
    ~Editor() override;
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dropHover = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dropHover = false; repaint(); }
    void filesDropped (const juce::StringArray&, int, int) override;

    void refresh();                                // picks up the processor's current kit
    void selectPad (int);
    void selectSlice (int);
    void renamePad (int);
    void padMenu (int);
    void sliceMenu (int);
    void dragFilesOut (const juce::StringArray&, juce::Component*);
    void chooseFile();
    void showBrowser (bool);
    bool isBrowserOpen() const { return browser != nullptr && browser->isVisible(); }
    void say (const juce::String&);

    Processor& processor;
    Look look;
    Kit::Ptr kit;
    int selectedPad = 0, selectedSlice = -1;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }
    void timerCallback() override;
    void layoutPads();
    void updateInspector();
    void orderMenu (juce::TextButton&, int Pad::* order);
    int px (float v) const { return juce::roundToInt (v * look.scale); }

    juce::TextButton open { "Open" }, browse { "Looperman" }, play { "Play loop" }, exportAll { "Export all" }, drums { "Drums" }, slices { "Slices" }, gate { "Gate" };
    juce::TextButton previousHit { "<" }, nextHit { ">" }, reverse { "Reverse" }, rename { "Rename" }, lowOrder, highOrder;
    Knob sensitivity, grouping, volume, padGain, padPunch, padPitch, padLength, padLowCut, padHighCut;
    DragTile midiTile, loopTile, allTile, padTile;
    WaveView wave { *this };
    juce::Viewport viewport; juce::Component grid;
    std::vector<std::unique_ptr<PadCard>> cards;
    std::array<juce::uint32, 128> seenNotes {};
    juce::TextEditor nameEditor; int namingPad = -1;
    juce::Rectangle<int> header, inspector, waveArea, strip;
    juce::AudioProcessorValueTreeState::SliderAttachment volumeAttachment;
    juce::AudioProcessorValueTreeState::ButtonAttachment gateAttachment;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<LoopBrowser> browser;              // made on first use, then kept with its page
    juce::TooltipWindow tooltips { this, 600 };
    LoopPtr shownLoop; int shownMode = -1;
    bool dropHover = false, draggingOut = false;
    juce::String toast; int toastTicks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Editor)
};
