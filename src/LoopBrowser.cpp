#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <objbase.h>
 #include <wrl.h>
 #include <WebView2.h>
#endif
#include "LoopBrowser.h"

static const juce::String hint = "Log in once, then press the download button of a loop. It opens here right away.";

#if JUCE_WINDOWS
using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

static juce::String takeString (LPWSTR s) { const juce::String result (s != nullptr ? s : L""); CoTaskMemFree (s); return result; }

// Work on a host's window has to run with that window's DPI awareness, which may differ from the thread's.
struct DpiScope
{
    explicit DpiScope (HWND w) : previous (SetThreadDpiAwarenessContext (GetWindowDpiAwarenessContext (w))) {}
    ~DpiScope() { if (previous != nullptr) SetThreadDpiAwarenessContext (previous); }
    DPI_AWARENESS_CONTEXT previous;
};

struct LoopBrowser::Page final : public juce::HWNDComponent
{
    explicit Page (LoopBrowser& o) : owner (o) {}
    ~Page() override
    {
        if (controller != nullptr) controller->Close();
        view = nullptr; controller = nullptr; environment = nullptr;
        setHWND (nullptr);                               // destroys the window
    }

    void open()
    {
        auto* peer = getPeer();
        if (window != nullptr || peer == nullptr) return;
        const auto parent = (HWND) peer->getNativeHandle();
        const DpiScope dpi (parent);
        window = CreateWindowExW (0, L"STATIC", L"", WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 10, 10, parent, nullptr, nullptr, nullptr);
        if (window == nullptr) { owner.setStatus ("The browser window could not be created"); return; }
        setHWND (window);

        const auto data = juce::File::getSpecialLocation (juce::File::windowsLocalAppData).getChildFile ("Drum Loop Splitter").getChildFile ("Browser");
        data.createDirectory();                          // keeps the login between sessions
        juce::Component::SafePointer<Page> safe (this);
        const auto hr = CreateCoreWebView2EnvironmentWithOptions (nullptr, data.getFullPathName().toWideCharPointer(), nullptr,
            Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler> ([safe] (HRESULT result, ICoreWebView2Environment* e) -> HRESULT
            {
                if (safe == nullptr) return S_OK;
                if (FAILED (result) || e == nullptr) { safe->failed (result); return S_OK; }
                safe->environment = e;
                const DpiScope scope (safe->window);
                e->CreateCoreWebView2Controller (safe->window, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler> (
                    [safe] (HRESULT r, ICoreWebView2Controller* c) -> HRESULT
                    {
                        if (safe == nullptr) { if (c != nullptr) c->Close(); return S_OK; }
                        if (FAILED (r) || c == nullptr) { safe->failed (r); return S_OK; }
                        safe->controller = c;
                        c->get_CoreWebView2 (&safe->view);
                        safe->connect();
                        return S_OK;
                    }).Get());
                return S_OK;
            }).Get());
        if (FAILED (hr)) failed (hr);
    }

    void failed (HRESULT hr)
    {
        owner.setStatus (hr == HRESULT_FROM_WIN32 (ERROR_FILE_NOT_FOUND) ? juce::String ("Please install Microsoft's free \"WebView2 Runtime\", then open this again")
                                                                         : "The browser could not start (" + juce::String::toHexString ((int) hr) + ")");
    }

    void connect()
    {
        juce::Component::SafePointer<Page> safe (this);
        EventRegistrationToken token {};
        ComPtr<ICoreWebView2_4> downloads;
        if (SUCCEEDED (view.As (&downloads)))
            downloads->add_DownloadStarting (Callback<ICoreWebView2DownloadStartingEventHandler> ([safe] (ICoreWebView2*, ICoreWebView2DownloadStartingEventArgs* args) -> HRESULT
            {
                if (safe != nullptr) safe->downloadStarting (args);
                return S_OK;
            }).Get(), &token);

        view->add_NewWindowRequested (Callback<ICoreWebView2NewWindowRequestedEventHandler> ([safe] (ICoreWebView2* sender, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT
        {
            args->put_Handled (TRUE);                    // no stray windows on top of the DAW
            BOOL wanted = FALSE; args->get_IsUserInitiated (&wanted);
            LPWSTR raw = nullptr; args->get_Uri (&raw);
            const juce::URL url (takeString (raw));
            if (! wanted || safe == nullptr) return S_OK;
            if (url.getDomain().endsWithIgnoreCase ("looperman.com")) sender->Navigate (url.toString (true).toWideCharPointer());
            else url.launchInDefaultBrowser();
            return S_OK;
        }).Get(), &token);

        fit(); shown (isShowing());
        view->Navigate (LoopBrowser::home.toWideCharPointer());
    }

    void downloadStarting (ICoreWebView2DownloadStartingEventArgs* args)
    {
        LPWSTR raw = nullptr; args->get_ResultFilePath (&raw);
        const juce::File suggested (takeString (raw));
        if (! suggested.hasFileExtension ("wav;aif;aiff;flac;ogg;mp3") || owner.folder.createDirectory().failed()) return;   // the browser handles it as usual
        const auto target = owner.folder.getNonexistentChildFile (suggested.getFileNameWithoutExtension(), suggested.getFileExtension());
        ComPtr<ICoreWebView2DownloadOperation> operation;
        if (FAILED (args->put_ResultFilePath (target.getFullPathName().toWideCharPointer())) || FAILED (args->get_DownloadOperation (&operation))) return;
        args->put_Handled (TRUE);                        // hides the browser's own download list
        owner.setStatus ("Downloading " + target.getFileName() + "...");
        running = operation;
        juce::Component::SafePointer<Page> safe (this);
        EventRegistrationToken token {};
        operation->add_StateChanged (Callback<ICoreWebView2StateChangedEventHandler> ([safe, target] (ICoreWebView2DownloadOperation* op, IUnknown*) -> HRESULT
        {
            COREWEBVIEW2_DOWNLOAD_STATE state {}; op->get_State (&state);
            if (safe == nullptr || state == COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS) return S_OK;
            const bool done = state == COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED;
            // Not from inside the browser's own callback, because the owner hides the page.
            juce::MessageManager::callAsync ([safe, target, done]
            {
                if (safe == nullptr) return;
                auto& o = safe->owner;
                o.setStatus (done ? hint : juce::String ("The download did not finish"));
                if (done && o.onDownloaded) o.onDownloaded (target);
            });
            return S_OK;
        }).Get(), &token);
    }

    void fit()
    {
        if (window == nullptr) return;
        updateHWNDBounds();
        if (controller == nullptr) return;
        const DpiScope dpi (window);
        RECT r {}; GetClientRect (window, &r); controller->put_Bounds (r);
    }

    void shown (bool visible)
    {
        if (controller == nullptr) return;
        controller->put_IsVisible (visible);
        ComPtr<ICoreWebView2_8> audio;                   // a preview must not keep playing behind the plugin
        if (SUCCEEDED (view.As (&audio))) audio->put_IsMuted (! visible);
        if (! visible) view->ExecuteScript (L"document.querySelectorAll('audio,video').forEach(e=>e.pause())", nullptr);
    }

    void resized() override { fit(); }
    void moved() override { fit(); if (controller != nullptr) controller->NotifyParentWindowPositionChanged(); }

    LoopBrowser& owner;
    HWND window = nullptr;
    ComPtr<ICoreWebView2Environment> environment; ComPtr<ICoreWebView2Controller> controller; ComPtr<ICoreWebView2> view;
    ComPtr<ICoreWebView2DownloadOperation> running;
};
bool LoopBrowser::isSupported() { return true; }
#else
struct LoopBrowser::Page final : public juce::Component {};
bool LoopBrowser::isSupported() { return false; }
#endif

LoopBrowser::LoopBrowser (juce::File f) : folder (std::move (f)), status (hint)
{
    setOpaque (true);
   #if JUCE_WINDOWS
    page = std::make_unique<Page> (*this);
    back.onClick = [this] { if (page->view != nullptr) page->view->GoBack(); };
    forward.onClick = [this] { if (page->view != nullptr) page->view->GoForward(); };
    reload.onClick = [this] { if (page->view != nullptr) page->view->Reload(); };
    start.onClick = [this] { if (page->view != nullptr) page->view->Navigate (home.toWideCharPointer()); };
   #else
    page = std::make_unique<Page>();
   #endif
    close.onClick = [this] { if (onClose) onClose(); };
    for (auto* b : { &back, &forward, &reload, &start, &close }) { b->setWantsKeyboardFocus (false); addAndMakeVisible (b); }
    addAndMakeVisible (*page);
}
LoopBrowser::~LoopBrowser() = default;

void LoopBrowser::visibilityChanged()
{
   #if JUCE_WINDOWS
    if (isShowing()) { page->open(); page->fit(); }
    page->shown (isShowing());
   #endif
}

void LoopBrowser::resized()
{
    auto px = [this] (float v) { return juce::roundToInt (v * scale); };
    auto r = getLocalBounds();
    auto row = r.removeFromTop (px (30)); r.removeFromTop (px (8));
    back.setBounds (row.removeFromLeft (px (30))); row.removeFromLeft (px (4));
    forward.setBounds (row.removeFromLeft (px (30))); row.removeFromLeft (px (4));
    reload.setBounds (row.removeFromLeft (px (64))); row.removeFromLeft (px (4));
    start.setBounds (row.removeFromLeft (px (92))); row.removeFromLeft (px (12));
    close.setBounds (row.removeFromRight (px (64))); row.removeFromRight (px (8));
    statusArea = row; pageArea = r;
    page->setBounds (r);
}

void LoopBrowser::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff15171b));
    if (font) g.setFont (font (12.5f, false));
    g.setColour (juce::Colour (0xff969da8));
    g.drawFittedText (status, statusArea, juce::Justification::centredLeft, 1, 0.8f);
    g.setColour (juce::Colour (0xff1d2025)); g.fillRect (pageArea);
}
