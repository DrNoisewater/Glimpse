#pragma once
// In-window video preview for the Recent captures dashboard: Media Foundation's
// media engine decodes, and each new frame is copied into a Direct3D swap chain
// on the video window. Use from the UI thread only.
#include <windows.h>
#include <filesystem>
#include <memory>

namespace glimpse {
// Posted to the notify window. wParam: MF_MEDIA_ENGINE_EVENT; lParam: source id (see isCurrent).
constexpr UINT WM_PREVIEW_EVENT = WM_APP + 30;

class PreviewPlayer {
public:
    PreviewPlayer(HWND video, HWND notify); // throws winrt::hresult_error if Direct3D is unavailable
    ~PreviewPlayer();
    PreviewPlayer(const PreviewPlayer&) = delete;
    PreviewPlayer& operator=(const PreviewPlayer&) = delete;

    void open(const std::filesystem::path& file); // shows the first frame, paused
    void close();                                  // stops and releases the file
    bool isCurrent(LPARAM source) const;           // event belongs to the open file
    bool loaded() const;
    bool playing() const;
    void toggle();
    double position() const;
    double duration() const;                       // 0 until known
    void seek(double seconds);
    bool muted() const;
    void mute(bool on);
    void resize();                                 // the video window changed size
    // Draws a new frame if one is due, or always when `force` (after a resize or seek).
    void render(bool force = false);
    static bool isError(WPARAM event);   // WM_PREVIEW_EVENT kinds, so callers need no Media Foundation headers
    static bool isSeeked(WPARAM event);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
