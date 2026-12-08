#include "preview.hpp"
#include <d3d10.h> // ID3D10Multithread
#include <d3d11.h>
#include <dxgi1_2.h>
#include <mfapi.h>
#undef GetCurrentTime // winbase.h macro; collides with IMFMediaEngine::GetCurrentTime
#include <mfmediaengine.h>
#include <oleauto.h>
#include <winrt/base.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <iterator>

using winrt::check_hresult;
using winrt::com_ptr;

namespace glimpse {
namespace {
// Media engine events arrive on a Media Foundation thread; forward them to the UI thread.
class Notify final : public IMFMediaEngineNotify {
    std::atomic<LONG> refs_{1};
    std::atomic<HWND> target_;
    LPARAM source_;
public:
    Notify(HWND target, LPARAM source) : target_(target), source_(source) {}
    void detach() { target_ = nullptr; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** p) override {
        if(!p) return E_POINTER;
        if(id == __uuidof(IUnknown) || id == __uuidof(IMFMediaEngineNotify)) { *p = static_cast<IMFMediaEngineNotify*>(this); AddRef(); return S_OK; }
        *p = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ULONG(++refs_); }
    ULONG STDMETHODCALLTYPE Release() override { LONG n = --refs_; if(!n) delete this; return ULONG(n); }
    HRESULT STDMETHODCALLTYPE EventNotify(DWORD event, DWORD_PTR, DWORD) override {
        if(HWND t = target_.load()) PostMessageW(t, WM_PREVIEW_EVENT, event, source_);
        return S_OK;
    }
};
constexpr float Letterbox[4]{12/255.f, 12/255.f, 14/255.f, 1.f};
}

struct PreviewPlayer::Impl {
    HWND video{}, notify{};
    bool mf{}, hasFrame{};
    LPARAM source{};
    UINT token{};
    com_ptr<ID3D11Device> device;
    com_ptr<ID3D11DeviceContext> context;
    com_ptr<IMFDXGIDeviceManager> manager;
    com_ptr<IDXGISwapChain1> swap;
    com_ptr<IMFMediaEngine> engine;
    com_ptr<Notify> events;

    void createDevice() {
        const UINT flags = D3D11_CREATE_DEVICE_VIDEO_SUPPORT | D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        const D3D_FEATURE_LEVEL levels[]{D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
        HRESULT hr = E_FAIL;
        for(auto type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
            hr = D3D11CreateDevice(nullptr, type, nullptr, flags, levels, UINT(std::size(levels)), D3D11_SDK_VERSION, device.put(), nullptr, context.put());
            if(SUCCEEDED(hr)) break;
        }
        check_hresult(hr);
        device.as<ID3D10Multithread>()->SetMultithreadProtected(TRUE); // the engine decodes on its own threads
        check_hresult(MFCreateDXGIDeviceManager(&token, manager.put()));
        check_hresult(manager->ResetDevice(device.get(), token));
        RECT r{}; GetClientRect(video, &r);
        com_ptr<IDXGIAdapter> adapter; check_hresult(device.as<IDXGIDevice>()->GetAdapter(adapter.put()));
        com_ptr<IDXGIFactory2> factory; check_hresult(adapter->GetParent(IID_PPV_ARGS(factory.put())));
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = UINT(std::max<LONG>(1, r.right)); desc.Height = UINT(std::max<LONG>(1, r.bottom));
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM; desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; desc.BufferCount = 2;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL; desc.Scaling = DXGI_SCALING_STRETCH;
        check_hresult(factory->CreateSwapChainForHwnd(device.get(), video, &desc, nullptr, nullptr, swap.put()));
        factory->MakeWindowAssociation(video, DXGI_MWA_NO_ALT_ENTER);
    }
    void createEngine() {
        ++source;
        events.attach(new Notify(notify, source));
        com_ptr<IMFAttributes> attributes; check_hresult(MFCreateAttributes(attributes.put(), 3));
        check_hresult(attributes->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, events.get()));
        check_hresult(attributes->SetUnknown(MF_MEDIA_ENGINE_DXGI_MANAGER, manager.get()));
        check_hresult(attributes->SetUINT32(MF_MEDIA_ENGINE_VIDEO_OUTPUT_FORMAT, DXGI_FORMAT_B8G8R8A8_UNORM));
        com_ptr<IMFMediaEngineClassFactory> factory;
        check_hresult(CoCreateInstance(CLSID_MFMediaEngineClassFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.put())));
        check_hresult(factory->CreateInstance(0, attributes.get(), engine.put()));
        engine->SetAutoPlay(FALSE);
        engine->SetPreload(MF_MEDIA_ENGINE_PRELOAD_AUTOMATIC);
    }
    void shutdownEngine() {
        if(events) { events->detach(); events = nullptr; }
        if(engine) { engine->Shutdown(); engine = nullptr; }
        hasFrame = false;
    }
};

PreviewPlayer::PreviewPlayer(HWND video, HWND notify) : impl_(std::make_unique<Impl>()) {
    impl_->video = video; impl_->notify = notify;
    check_hresult(MFStartup(MF_VERSION, MFSTARTUP_LITE)); impl_->mf = true;
    try { impl_->createDevice(); }
    catch(...) { MFShutdown(); impl_->mf = false; throw; }
}
PreviewPlayer::~PreviewPlayer() {
    impl_->shutdownEngine();
    impl_->swap = nullptr; impl_->manager = nullptr; impl_->context = nullptr; impl_->device = nullptr;
    if(impl_->mf) MFShutdown();
}
void PreviewPlayer::open(const std::filesystem::path& file) {
    // A fresh engine per file: shutting the old one down is the only sure way to unlock its file.
    impl_->shutdownEngine();
    impl_->createEngine();
    BSTR url = SysAllocString(file.c_str());
    HRESULT hr = url ? impl_->engine->SetSource(url) : E_OUTOFMEMORY;
    SysFreeString(url);
    check_hresult(hr);
    render(true);
}
void PreviewPlayer::close() { impl_->shutdownEngine(); render(true); }
bool PreviewPlayer::isCurrent(LPARAM source) const { return impl_->engine && source == impl_->source; }
bool PreviewPlayer::loaded() const { return impl_->engine && impl_->engine->GetReadyState() >= MF_MEDIA_ENGINE_READY_HAVE_METADATA; }
bool PreviewPlayer::playing() const { return impl_->engine && !impl_->engine->IsPaused() && !impl_->engine->IsEnded(); }
void PreviewPlayer::toggle() {
    auto& e = impl_->engine; if(!e) return;
    if(playing()) { e->Pause(); return; }
    if(e->IsEnded()) e->SetCurrentTime(0);
    e->Play();
}
double PreviewPlayer::position() const { return impl_->engine ? std::max(0.0, impl_->engine->GetCurrentTime()) : 0; }
double PreviewPlayer::duration() const {
    double d = impl_->engine ? impl_->engine->GetDuration() : 0;
    return std::isfinite(d) && d > 0 ? d : 0;
}
void PreviewPlayer::seek(double seconds) {
    if(!impl_->engine) return;
    impl_->engine->SetCurrentTime(std::clamp(seconds, 0.0, std::max(0.0, duration())));
}
bool PreviewPlayer::muted() const { return impl_->engine && impl_->engine->GetMuted(); }
void PreviewPlayer::mute(bool on) { if(impl_->engine) impl_->engine->SetMuted(on); }
void PreviewPlayer::resize() {
    RECT r{}; GetClientRect(impl_->video, &r);
    if(r.right <= 0 || r.bottom <= 0 || !impl_->swap) return;
    if(SUCCEEDED(impl_->swap->ResizeBuffers(0, UINT(r.right), UINT(r.bottom), DXGI_FORMAT_UNKNOWN, 0))) render(true);
}
void PreviewPlayer::render(bool force) {
    auto& m = *impl_;
    if(!m.swap) return;
    LONGLONG pts = 0;
    bool fresh = m.engine && m.engine->OnVideoStreamTick(&pts) == S_OK;
    if(fresh) m.hasFrame = true;
    if(!fresh && !force) return;
    com_ptr<ID3D11Texture2D> back;
    if(FAILED(m.swap->GetBuffer(0, IID_PPV_ARGS(back.put())))) return;
    com_ptr<ID3D11RenderTargetView> target;
    if(SUCCEEDED(m.device->CreateRenderTargetView(back.get(), nullptr, target.put()))) m.context->ClearRenderTargetView(target.get(), Letterbox);
    DWORD vw = 0, vh = 0;
    if(m.engine && m.hasFrame && SUCCEEDED(m.engine->GetNativeVideoSize(&vw, &vh)) && vw && vh) {
        D3D11_TEXTURE2D_DESC desc{}; back->GetDesc(&desc);
        double s = std::min(double(desc.Width) / vw, double(desc.Height) / vh);
        LONG w = LONG(vw * s), h = LONG(vh * s);
        RECT dst{LONG(desc.Width - w) / 2, LONG(desc.Height - h) / 2, 0, 0}; dst.right = dst.left + w; dst.bottom = dst.top + h;
        MFVideoNormalizedRect src{0, 0, 1, 1};
        MFARGB border{14, 12, 12, 255}; // BGRA, matches Letterbox
        m.engine->TransferVideoFrame(back.get(), &src, &dst, &border);
    }
    m.swap->Present(0, 0);
}
bool PreviewPlayer::isError(WPARAM event) { return event == MF_MEDIA_ENGINE_EVENT_ERROR; }
bool PreviewPlayer::isSeeked(WPARAM event) { return event == MF_MEDIA_ENGINE_EVENT_SEEKED; }
}
