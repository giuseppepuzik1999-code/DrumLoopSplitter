// Windows only: opens the plugin's browser on a small local page, lets that page start a download and
// checks that the file arrives in the plugin as a loop. Looperman itself is never contacted by the test.
#include "PluginEditor.h"
#include <iostream>
#if JUCE_WINDOWS
#include <windows.h>

struct Server final : public juce::Thread
{
    explicit Server (juce::File f) : Thread ("server") { f.loadFileAsData (wav); ok = socket.createListener (0, "127.0.0.1"); startThread(); }
    ~Server() override { signalThreadShouldExit(); socket.close(); stopThread (3000); }
    void run() override
    {
        while (! threadShouldExit())
        {
            std::unique_ptr<juce::StreamingSocket> c (socket.waitForNextConnection());
            if (c == nullptr) break;
            char buffer[4096] {}; if (c->waitUntilReady (true, 2000) != 1) continue;
            c->read (buffer, sizeof (buffer) - 1, false);
            const juce::String request (buffer);
            const bool file = request.startsWith ("GET /get");
            const juce::String html = "<body style='font:22px sans-serif;background:#fff;color:#222;padding:40px'><h1>Local test page</h1><p>The plugin shows the website here. This page downloads a loop by itself.</p><script>setTimeout(()=>{location='/get'},4000)</script>";
            juce::MemoryBlock body (html.toRawUTF8(), html.getNumBytesAsUTF8()); if (file) body = wav;
            const auto head = juce::String ("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: ") + (file ? "audio/wav\r\nContent-Disposition: attachment; filename=\"browser test loop.wav\"" : "text/html") + "\r\nContent-Length: " + juce::String (body.getSize()) + "\r\n\r\n";
            c->write (head.toRawUTF8(), (int) head.getNumBytesAsUTF8()); c->write (body.getData(), (int) body.getSize());
            if (! file && request.startsWith ("GET / ") && served == 0) served = juce::Time::getMillisecondCounter();
            c->waitUntilReady (true, 1000);
        }
    }
    juce::StreamingSocket socket; juce::MemoryBlock wav; bool ok = false;
    std::atomic<juce::uint32> served { 0 };              // when the page was first sent
};

static void pump (int ms, const std::function<bool()>& until)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
    while (juce::Time::getMillisecondCounter() < end && ! until())
    {
        MSG m; while (PeekMessageW (&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage (&m); DispatchMessageW (&m); }
        Sleep (5);
    }
}

// Returns whether the white test page really fills the page area on screen.
static bool capture (HWND window, const juce::File& file)
{
    RECT r; GetWindowRect (window, &r); const int w = r.right - r.left, h = r.bottom - r.top;
    HDC screen = GetDC (nullptr), memory = CreateCompatibleDC (screen);
    BITMAPINFO info {}; info.bmiHeader = { sizeof (BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB, 0, 0, 0, 0, 0 };
    void* bits = nullptr; HBITMAP bitmap = CreateDIBSection (screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    auto old = SelectObject (memory, bitmap); BitBlt (memory, 0, 0, w, h, screen, r.left, r.top, SRCCOPY);
    juce::Image image (juce::Image::RGB, w, h, false);
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) { const auto p = ((const juce::uint32*) bits)[y * w + x]; image.setPixelAt (x, y, juce::Colour (p | 0xff000000u)); }
    SelectObject (memory, old); DeleteObject (bitmap); DeleteDC (memory); ReleaseDC (nullptr, screen);
    file.deleteFile(); juce::FileOutputStream out (file); juce::PNGImageFormat().writeImageToStream (image, out);
    return image.getPixelAt (w / 2, h * 3 / 4).getBrightness() > 0.95f;
}

bool checkBrowser (const juce::File& loop, const juce::File& out)
{
    Server server (loop);
    LoopBrowser::home = "http://127.0.0.1:" + juce::String (server.socket.getBoundPort()) + "/";
    Processor p; p.setRateAndBufferSizeDetails (48000, 512); p.prepareToPlay (48000, 512);
    std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
    auto& editor = *dynamic_cast<Editor*> (e.get());
    editor.setSize (900, 600); editor.addToDesktop (0); editor.setTopLeftPosition (20, 20); editor.setVisible (true); editor.toFront (true);
    editor.showBrowser (true);
    const auto started = juce::Time::getMillisecondCounter();
    bool shot = false, visible = false;
    pump (60000, [&]
    {
        if (! shot && server.served != 0 && juce::Time::getMillisecondCounter() - server.served > 2500) { shot = true; visible = capture ((HWND) editor.getPeer()->getNativeHandle(), out.getChildFile ("browser.png")); }
        return p.getKit() != nullptr;
    });
    const auto kit = p.getKit();
    std::cout << "  arrived: " << (kit != nullptr ? kit->loop->name : juce::String ("nothing")) << " after " << (juce::Time::getMillisecondCounter() - started) << " ms, page visible on screen: " << (visible ? "yes" : "no") << "\n";
    const bool ok = server.ok && visible && kit != nullptr && kit->loop->name.startsWith ("browser test loop") && kit->pads.size() > 2 && ! editor.isBrowserOpen();
    editor.showBrowser (true); pump (500, [] { return false; });      // closing the editor with the page open must be safe
    e = nullptr; pump (500, [] { return false; });
    return ok;
}
#else
bool checkBrowser (const juce::File&, const juce::File&) { return true; }
#endif
