// The real Looperman website inside the plugin. The user browses, logs in and presses the site's own
// download button; the plugin only takes over where the finished file is stored.
#pragma once
#include <juce_gui_extra/juce_gui_extra.h>

class LoopBrowser final : public juce::Component
{
public:
    explicit LoopBrowser (juce::File downloadFolder);
    ~LoopBrowser() override;

    static bool isSupported();                       // Windows only for now
    static inline juce::String home { "https://www.looperman.com/loops" };

    std::function<void (juce::File)> onDownloaded;   // called on the message thread
    std::function<void()> onClose;
    std::function<juce::Font (float, bool)> font;

    void setScale (float s) { scale = s; resized(); repaint(); }
    void resized() override;
    void paint (juce::Graphics&) override;
    void visibilityChanged() override;

private:
    struct Page;
    void setStatus (juce::String s) { status = std::move (s); repaint(); }
    juce::File folder;
    juce::TextButton back { "<" }, forward { ">" }, reload { "Reload" }, start { "Start page" }, close { "Close" };
    juce::String status; juce::Rectangle<int> statusArea, pageArea;
    float scale = 1.0f;
    std::unique_ptr<Page> page;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LoopBrowser)
};
