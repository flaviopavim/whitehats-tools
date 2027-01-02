#pragma once
// Video: capture (DXGI Desktop Duplication), H.264 (Media Foundation) and drawing (D3D11).
#include "common.h"
#include <d3d11_4.h>
#include <dxgi1_6.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <mferror.h>
#include <codecapi.h>
#include <wmcodecdsp.h>
#include <strmif.h>
#include <wrl/client.h>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mf.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "wmcodecdspuuid.lib")
#pragma comment(lib, "strmiids.lib")

using Microsoft::WRL::ComPtr;
__CRT_UUID_DECL(ICodecAPI, 0x901db4c7, 0x31ce, 0x41a2, 0x85, 0xdc, 0x8f, 0xa0, 0xbf, 0x41, 0xb8, 0xda)

// MinGW's headers lack MFTEnum2 and the adapter attribute (Windows 10 1703+), so both are declared here.
static const GUID WH_MFT_ENUM_ADAPTER_LUID = { 0x1d39518c, 0xe220, 0x4da8, { 0xa0, 0x7f, 0xba, 0x17, 0x25, 0x52, 0xd6, 0xb1 } };
typedef HRESULT(WINAPI* MFTEnum2Fn)(GUID, UINT32, const MFT_REGISTER_TYPE_INFO*, const MFT_REGISTER_TYPE_INFO*, IMFAttributes*, IMFActivate***, UINT32*);

struct Gpu {
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11VideoDevice> vdev;
    ComPtr<ID3D11VideoContext> vctx;
    ComPtr<IMFDXGIDeviceManager> manager;
    LUID luid = {};

    bool create(IDXGIAdapter* adapter) {
        UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT;
        D3D_DRIVER_TYPE type = adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE;
        if (FAILED(D3D11CreateDevice(adapter, type, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx)))
            return false;
        ComPtr<ID3D11Multithread> mt;
        if (SUCCEEDED(ctx.As(&mt))) mt->SetMultithreadProtected(TRUE);
        if (FAILED(dev.As(&vdev)) || FAILED(ctx.As(&vctx))) return false;
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IDXGIAdapter> a;
        DXGI_ADAPTER_DESC d = {};
        if (SUCCEEDED(dev.As(&dxgi)) && SUCCEEDED(dxgi->GetAdapter(&a)) && SUCCEEDED(a->GetDesc(&d))) luid = d.AdapterLuid;
        UINT token = 0;
        if (FAILED(MFCreateDXGIDeviceManager(&token, &manager))) return false;
        return SUCCEEDED(manager->ResetDevice(dev.Get(), token));
    }

    ComPtr<ID3D11Texture2D> texture(UINT w, UINT h, DXGI_FORMAT format, UINT bind,
                                    D3D11_USAGE usage = D3D11_USAGE_DEFAULT, UINT cpu = 0) {
        D3D11_TEXTURE2D_DESC d = {};
        d.Width = w;
        d.Height = h;
        d.MipLevels = d.ArraySize = 1;
        d.Format = format;
        d.SampleDesc.Count = 1;
        d.Usage = usage;
        d.BindFlags = bind;
        d.CPUAccessFlags = cpu;
        ComPtr<ID3D11Texture2D> t;
        dev->CreateTexture2D(&d, nullptr, &t);
        return t;
    }
};

// Color conversion and scaling done by the GPU.
class Converter {
    Gpu* gpu = nullptr;
    ComPtr<ID3D11VideoProcessorEnumerator> en;
    ComPtr<ID3D11VideoProcessor> vp;
    UINT inW = 0, inH = 0, outW = 0, outH = 0;
public:
    void reset() { vp.Reset(); en.Reset(); inW = 0; }

    bool run(Gpu& g, ID3D11Texture2D* src, UINT sw, UINT sh, ID3D11Texture2D* dst, UINT dw, UINT dh,
             RECT dstRect, bool toYuv, int rotation = 0) {
        if (!vp || gpu != &g || inW != sw || inH != sh || outW != dw || outH != dh) {
            gpu = &g;
            vp.Reset();
            D3D11_VIDEO_PROCESSOR_CONTENT_DESC c = {};
            c.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
            c.InputWidth = sw;
            c.InputHeight = sh;
            c.OutputWidth = dw;
            c.OutputHeight = dh;
            c.Usage = D3D11_VIDEO_USAGE_PLAYBACK_NORMAL;
            if (FAILED(g.vdev->CreateVideoProcessorEnumerator(&c, &en))) return false;
            if (FAILED(g.vdev->CreateVideoProcessor(en.Get(), 0, &vp))) return false;
            inW = sw; inH = sh; outW = dw; outH = dh;
        }
        D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC iv = {};
        iv.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
        D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC ov = {};
        ov.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
        ComPtr<ID3D11VideoProcessorInputView> in;
        ComPtr<ID3D11VideoProcessorOutputView> out;
        if (FAILED(g.vdev->CreateVideoProcessorInputView(src, en.Get(), &iv, &in))) return false;
        if (FAILED(g.vdev->CreateVideoProcessorOutputView(dst, en.Get(), &ov, &out))) return false;

        // YUV always BT.709 range 16-235; RGB always full range.
        D3D11_VIDEO_PROCESSOR_COLOR_SPACE yuv = {}, rgb = {};
        yuv.YCbCr_Matrix = 1;
        yuv.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_16_235;
        rgb.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_0_255;
        g.vctx->VideoProcessorSetStreamColorSpace(vp.Get(), 0, toYuv ? &rgb : &yuv);
        g.vctx->VideoProcessorSetOutputColorSpace(vp.Get(), toYuv ? &yuv : &rgb);

        g.vctx->VideoProcessorSetStreamRotation(vp.Get(), 0, rotation != 0, (D3D11_VIDEO_PROCESSOR_ROTATION)rotation);
        RECT srcRect = { 0, 0, (LONG)sw, (LONG)sh }, full = { 0, 0, (LONG)dw, (LONG)dh };
        g.vctx->VideoProcessorSetStreamSourceRect(vp.Get(), 0, TRUE, &srcRect);
        g.vctx->VideoProcessorSetStreamDestRect(vp.Get(), 0, TRUE, &dstRect);
        g.vctx->VideoProcessorSetOutputTargetRect(vp.Get(), TRUE, &full);
        D3D11_VIDEO_PROCESSOR_STREAM st = {};
        st.Enable = TRUE;
        st.pInputSurface = in.Get();
        return SUCCEEDED(g.vctx->VideoProcessorBlt(vp.Get(), out.Get(), 0, 1, &st));
    }
};

// Capture of one monitor (0 = primary).
class Capture {
    ComPtr<IDXGIOutputDuplication> dup;
public:
    Gpu gpu;
    ComPtr<ID3D11Texture2D> last;  // BGRA copy of the last image, without rotation
    UINT width = 0, height = 0;    // size as it appears on screen
    UINT srcW = 0, srcH = 0;       // size of the captured texture
    int rotation = 0;              // D3D11_VIDEO_PROCESSOR_ROTATION
    RECT rect = {};                // position on the desktop
    bool hasImage = false;

    void close() {
        dup.Reset();
        last.Reset();
        gpu = Gpu();
        hasImage = false;
    }
    bool open(int index) {
        close();
        ComPtr<IDXGIFactory1> factory;
        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return false;
        struct Screen { ComPtr<IDXGIAdapter1> adapter; ComPtr<IDXGIOutput> output; DXGI_OUTPUT_DESC desc; };
        std::vector<Screen> screens;
        ComPtr<IDXGIAdapter1> adapter;
        for (UINT a = 0; factory->EnumAdapters1(a, &adapter) != DXGI_ERROR_NOT_FOUND; a++) {
            ComPtr<IDXGIOutput> output;
            for (UINT o = 0; adapter->EnumOutputs(o, &output) != DXGI_ERROR_NOT_FOUND; o++) {
                DXGI_OUTPUT_DESC d;
                output->GetDesc(&d);
                if (!d.AttachedToDesktop) continue;
                bool primary = !d.DesktopCoordinates.left && !d.DesktopCoordinates.top;
                screens.insert(primary ? screens.begin() : screens.end(), { adapter, output, d });
            }
        }
        if (screens.empty()) return false;
        Screen& s = screens[index % screens.size()];
        ComPtr<IDXGIOutput1> o1;
        if (!gpu.create(s.adapter.Get()) || FAILED(s.output.As(&o1))) return false;
        if (FAILED(o1->DuplicateOutput(gpu.dev.Get(), &dup))) return false;
        rect = s.desc.DesktopCoordinates;
        width = rect.right - rect.left;
        height = rect.bottom - rect.top;
        rotation = s.desc.Rotation > DXGI_MODE_ROTATION_IDENTITY ? s.desc.Rotation - 1 : 0;
        return true;
    }
    // 1 = new image, 0 = nothing changed, -1 = capture lost (open again).
    int grab(int timeoutMs) {
        if (!dup) return -1;
        DXGI_OUTDUPL_FRAME_INFO info;
        ComPtr<IDXGIResource> res;
        HRESULT hr = dup->AcquireNextFrame(timeoutMs, &info, &res);
        if (hr == DXGI_ERROR_WAIT_TIMEOUT) return 0;
        if (FAILED(hr)) return -1;
        int result = 0;
        if (info.LastPresentTime.QuadPart || !hasImage) {
            ComPtr<ID3D11Texture2D> t;
            if (SUCCEEDED(res.As(&t))) {
                D3D11_TEXTURE2D_DESC d;
                t->GetDesc(&d);
                if (!last || d.Width != srcW || d.Height != srcH) {
                    srcW = d.Width;
                    srcH = d.Height;
                    last = gpu.texture(srcW, srcH, d.Format, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
                }
                if (last) {
                    gpu.ctx->CopyResource(last.Get(), t.Get());
                    hasImage = true;
                    result = 1;
                }
            }
        }
        dup->ReleaseFrame();
        return result;
    }
};

struct EncodedFrame { Blob data; bool key = false; };

class Encoder {
    ComPtr<IMFTransform> mft;
    ComPtr<ICodecAPI> codec;
    ComPtr<IMFMediaEventGenerator> events;
    ComPtr<ID3D11Texture2D> ring[4];
    ComPtr<ID3D11Texture2D> staging;
    Converter conv;
    Gpu* gpu = nullptr;
    Blob header;  // SPS/PPS
    UINT w = 0, h = 0;
    int ringPos = 0, needInput = 0;
    LONGLONG time = 0;
    DWORD inId = 0, outId = 0;
public:
    bool hardware = false;
    UINT width() const { return w; }
    UINT height() const { return h; }

    void close() {
        if (mft) mft->ProcessMessage(MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0);
        ComPtr<IMFShutdown> sd;
        if (mft && SUCCEEDED(mft.As(&sd))) sd->Shutdown();
        codec.Reset();
        events.Reset();
        mft.Reset();
        for (auto& t : ring) t.Reset();
        staging.Reset();
        conv.reset();
        header.clear();
        needInput = 0;
        w = h = 0;
    }

    bool open(Gpu& g, UINT sw, UINT sh, UINT bitrate, bool allowHardware) {
        close();
        gpu = &g;
        w = sw & ~1u;
        h = sh & ~1u;
        for (auto& t : ring) {
            t = g.texture(w, h, DXGI_FORMAT_NV12, D3D11_BIND_RENDER_TARGET);
            if (!t) return false;
        }
        if (allowHardware) {
            MFT_REGISTER_TYPE_INFO in = { MFMediaType_Video, MFVideoFormat_NV12 };
            MFT_REGISTER_TYPE_INFO out = { MFMediaType_Video, MFVideoFormat_H264 };
            ComPtr<IMFAttributes> filter;
            MFCreateAttributes(&filter, 1);
            filter->SetBlob(WH_MFT_ENUM_ADAPTER_LUID, (const UINT8*)&g.luid, sizeof(LUID));
            IMFActivate** list = nullptr;
            UINT32 count = 0;
            static const auto mftEnum2 = (MFTEnum2Fn)(void*)GetProcAddress(LoadLibraryW(L"mfplat.dll"), "MFTEnum2");
            if (mftEnum2) mftEnum2(MFT_CATEGORY_VIDEO_ENCODER, MFT_ENUM_FLAG_HARDWARE | MFT_ENUM_FLAG_SORTANDFILTER,
                     &in, &out, filter.Get(), &list, &count);
            bool ok = false;
            for (UINT32 i = 0; i < count; i++) {
                if (!ok && SUCCEEDED(list[i]->ActivateObject(IID_PPV_ARGS(&mft)))) {
                    ok = configure(bitrate, true);
                    if (!ok) { codec.Reset(); events.Reset(); mft.Reset(); }
                }
                list[i]->Release();
            }
            CoTaskMemFree(list);
            if (ok) { hardware = true; return true; }
        }
        hardware = false;
        if (FAILED(CoCreateInstance(CLSID_CMSH264EncoderMFT, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&mft)))) return false;
        staging = g.texture(w, h, DXGI_FORMAT_NV12, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ);
        return staging && configure(bitrate, false);
    }

    void setBitrate(UINT bps) { set(CODECAPI_AVEncCommonMeanBitRate, bps); }

    // Converts the BGRA image and encodes it. Returns zero or more frames.
    bool encode(const Capture& cap, bool forceKey, std::vector<EncodedFrame>& frames) {
        ringPos = (ringPos + 1) % 4;
        RECT r = { 0, 0, (LONG)w, (LONG)h };
        if (!conv.run(*gpu, cap.last.Get(), cap.srcW, cap.srcH, ring[ringPos].Get(), w, h, r, true, cap.rotation)) return false;
        if (forceKey) set(CODECAPI_AVEncVideoForceKeyFrame, 1);

        ComPtr<IMFSample> sample;
        ComPtr<IMFMediaBuffer> buf;
        MFCreateSample(&sample);
        if (hardware) {
            if (FAILED(MFCreateDXGISurfaceBuffer(__uuidof(ID3D11Texture2D), ring[ringPos].Get(), 0, FALSE, &buf))) return false;
            buf->SetCurrentLength(w * h * 3 / 2);
        } else {
            gpu->ctx->CopyResource(staging.Get(), ring[ringPos].Get());
            D3D11_MAPPED_SUBRESOURCE m;
            if (FAILED(gpu->ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m))) return false;
            MFCreateMemoryBuffer(w * h * 3 / 2, &buf);
            BYTE* p = nullptr;
            buf->Lock(&p, nullptr, nullptr);
            for (UINT y = 0; y < h * 3 / 2; y++) memcpy(p + y * w, (BYTE*)m.pData + y * m.RowPitch, w);
            buf->Unlock();
            buf->SetCurrentLength(w * h * 3 / 2);
            gpu->ctx->Unmap(staging.Get(), 0);
        }
        sample->AddBuffer(buf.Get());
        time += 10000000 / 60;
        sample->SetSampleTime(time);
        sample->SetSampleDuration(10000000 / 60);

        if (!events) {
            if (FAILED(mft->ProcessInput(inId, sample.Get(), 0))) return false;
            while (output(frames)) {}
            return true;
        }
        double deadline = nowMs() + 200;
        while (!needInput) {
            if (!pump(frames) && nowMs() > deadline) return false;
        }
        if (FAILED(mft->ProcessInput(inId, sample.Get(), 0))) return false;
        needInput--;
        size_t before = frames.size();
        deadline = nowMs() + 40;
        while (frames.size() == before && nowMs() < deadline) pump(frames);
        return true;
    }

private:
    void set(const GUID& key, ULONG value) {
        if (!codec) return;
        VARIANT v = {};
        v.vt = VT_UI4;
        v.ulVal = value;
        codec->SetValue(&key, &v);
    }
    void setBool(const GUID& key) {
        if (!codec) return;
        VARIANT v = {};
        v.vt = VT_BOOL;
        v.boolVal = VARIANT_TRUE;
        codec->SetValue(&key, &v);
    }

    bool configure(UINT bitrate, bool hw) {
        if (hw) {
            ComPtr<IMFAttributes> a;
            if (FAILED(mft->GetAttributes(&a))) return false;
            a->SetUINT32(MF_TRANSFORM_ASYNC_UNLOCK, TRUE);
            if (FAILED(mft->ProcessMessage(MFT_MESSAGE_SET_D3D_MANAGER, (ULONG_PTR)gpu->manager.Get()))) return false;
            if (FAILED(mft.As(&events))) return false;
        }
        if (FAILED(mft->GetStreamIDs(1, &inId, 1, &outId))) inId = outId = 0;
        mft.As(&codec);
        setBool(CODECAPI_AVLowLatencyMode);
        set(CODECAPI_AVEncCommonRateControlMode, eAVEncCommonRateControlMode_CBR);
        set(CODECAPI_AVEncCommonMeanBitRate, bitrate);
        set(CODECAPI_AVEncMPVDefaultBPictureCount, 0);
        set(CODECAPI_AVEncMPVGOPSize, 600);

        ComPtr<IMFMediaType> out;
        MFCreateMediaType(&out);
        out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        out->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        out->SetUINT32(MF_MT_AVG_BITRATE, bitrate);
        out->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        out->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_Main);
        MFSetAttributeSize(out.Get(), MF_MT_FRAME_SIZE, w, h);
        MFSetAttributeRatio(out.Get(), MF_MT_FRAME_RATE, 60, 1);
        if (FAILED(mft->SetOutputType(outId, out.Get(), 0))) return false;

        ComPtr<IMFMediaType> in;
        MFCreateMediaType(&in);
        in->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        in->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
        in->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        MFSetAttributeSize(in.Get(), MF_MT_FRAME_SIZE, w, h);
        MFSetAttributeRatio(in.Get(), MF_MT_FRAME_RATE, 60, 1);
        if (FAILED(mft->SetInputType(inId, in.Get(), 0))) return false;

        mft->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
        return SUCCEEDED(mft->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0));
    }

    bool pump(std::vector<EncodedFrame>& frames) {
        ComPtr<IMFMediaEvent> e;
        if (FAILED(events->GetEvent(MF_EVENT_FLAG_NO_WAIT, &e))) {
            Sleep(1);
            return false;
        }
        MediaEventType t = MEUnknown;
        e->GetType(&t);
        if (t == METransformNeedInput) needInput++;
        else if (t == METransformHaveOutput) output(frames);
        return true;
    }

    bool output(std::vector<EncodedFrame>& frames) {
        MFT_OUTPUT_STREAM_INFO si = {};
        mft->GetOutputStreamInfo(outId, &si);
        MFT_OUTPUT_DATA_BUFFER od = {};
        od.dwStreamID = outId;
        ComPtr<IMFSample> mine;
        if (!(si.dwFlags & (MFT_OUTPUT_STREAM_PROVIDES_SAMPLES | MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES))) {
            ComPtr<IMFMediaBuffer> b;
            MFCreateSample(&mine);
            MFCreateMemoryBuffer(std::max<DWORD>(si.cbSize, w * h * 2), &b);
            mine->AddBuffer(b.Get());
            od.pSample = mine.Get();
        }
        DWORD status = 0;
        HRESULT hr = mft->ProcessOutput(0, 1, &od, &status);
        if (od.pEvents) od.pEvents->Release();
        if (hr == MF_E_TRANSFORM_STREAM_CHANGE) {
            ComPtr<IMFMediaType> t;
            if (SUCCEEDED(mft->GetOutputAvailableType(outId, 0, &t))) mft->SetOutputType(outId, t.Get(), 0);
            return false;
        }
        ComPtr<IMFSample> s;
        if (mine) s = mine;
        else if (od.pSample) s.Attach(od.pSample);
        if (FAILED(hr) || !s) return false;

        ComPtr<IMFMediaBuffer> b;
        if (FAILED(s->ConvertToContiguousBuffer(&b))) return false;
        BYTE* p = nullptr;
        DWORD len = 0;
        b->Lock(&p, nullptr, &len);
        EncodedFrame f;
        f.data.assign(p, p + len);
        b->Unlock();
        UINT32 clean = 0;
        s->GetUINT32(MFSampleExtension_CleanPoint, &clean);
        f.key = clean != 0;
        if (f.key && !hasSps(f.data)) {
            if (header.empty()) {
                ComPtr<IMFMediaType> t;
                UINT32 n = 0;
                if (SUCCEEDED(mft->GetOutputCurrentType(outId, &t)) && SUCCEEDED(t->GetBlobSize(MF_MT_MPEG_SEQUENCE_HEADER, &n))) {
                    header.resize(n);
                    t->GetBlob(MF_MT_MPEG_SEQUENCE_HEADER, header.data(), n, nullptr);
                }
            }
            f.data.insert(f.data.begin(), header.begin(), header.end());
        }
        frames.push_back(std::move(f));
        return true;
    }

    static bool hasSps(const Blob& d) {
        for (size_t i = 0; i + 3 < d.size() && i < 128; i++)
            if (!d[i] && !d[i + 1] && d[i + 2] == 1 && (d[i + 3] & 0x1f) == 7) return true;
        return false;
    }
};

// Decodes H.264 and draws in the window.
class Display {
    Gpu gpu;
    ComPtr<IMFTransform> mft;
    ComPtr<IDXGISwapChain1> swap;
    ComPtr<ID3D11Texture2D> frame;  // last NV12 image
    Converter conv;
    HWND hwnd = nullptr;
    UINT vw = 0, vh = 0, frameW = 0, frameH = 0, swapW = 0, swapH = 0;
    LONGLONG time = 0;
public:
    UINT decoded = 0;

    bool init(HWND window) {
        hwnd = window;
        return gpu.create(nullptr);
    }
    UINT videoWidth() const { return vw; }
    UINT videoHeight() const { return vh; }

    void resetDecoder() { mft.Reset(); }

    // Returns false when the decoder failed (ask for a new key frame).
    bool decode(const Blob& au, UINT w, UINT h) {
        if (!mft || w != vw || h != vh) {
            vw = w;
            vh = h;
            if (!openDecoder()) { mft.Reset(); return false; }
        }
        ComPtr<IMFSample> s;
        ComPtr<IMFMediaBuffer> b;
        MFCreateSample(&s);
        MFCreateMemoryBuffer((DWORD)au.size(), &b);
        BYTE* p = nullptr;
        b->Lock(&p, nullptr, nullptr);
        memcpy(p, au.data(), au.size());
        b->Unlock();
        b->SetCurrentLength((DWORD)au.size());
        s->AddBuffer(b.Get());
        time += 10000000 / 60;
        s->SetSampleTime(time);
        HRESULT hr = mft->ProcessInput(0, s.Get(), 0);
        if (hr == MF_E_NOTACCEPTING) {
            drain();
            hr = mft->ProcessInput(0, s.Get(), 0);
        }
        if (FAILED(hr)) { mft.Reset(); return false; }
        drain();
        return true;
    }

    void present() {
        if (!hwnd || !frame) return;
        RECT rc;
        GetClientRect(hwnd, &rc);
        UINT cw = rc.right, ch = rc.bottom;
        if (!cw || !ch) return;
        if (!swap) {
            ComPtr<IDXGIDevice> dxgi;
            ComPtr<IDXGIAdapter> a;
            ComPtr<IDXGIFactory2> f;
            if (FAILED(gpu.dev.As(&dxgi)) || FAILED(dxgi->GetAdapter(&a)) || FAILED(a->GetParent(IID_PPV_ARGS(&f)))) return;
            DXGI_SWAP_CHAIN_DESC1 d = {};
            d.Width = cw;
            d.Height = ch;
            d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            d.SampleDesc.Count = 1;
            d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            d.BufferCount = 2;
            d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
            if (FAILED(f->CreateSwapChainForHwnd(gpu.dev.Get(), hwnd, &d, nullptr, nullptr, &swap))) return;
            swapW = cw;
            swapH = ch;
        } else if (cw != swapW || ch != swapH) {
            conv.reset();
            if (FAILED(swap->ResizeBuffers(0, cw, ch, DXGI_FORMAT_UNKNOWN, 0))) { swap.Reset(); return; }
            swapW = cw;
            swapH = ch;
        }
        ComPtr<ID3D11Texture2D> back;
        if (FAILED(swap->GetBuffer(0, IID_PPV_ARGS(&back)))) return;
        conv.run(gpu, frame.Get(), frameW, frameH, back.Get(), cw, ch, videoRect(cw, ch, frameW, frameH), false);
        swap->Present(0, 0);
    }

    // Saves the last image received as BMP (used by the test mode).
    bool snapshot(const std::wstring& path) {
        if (!frame) return false;
        auto rgb = gpu.texture(frameW, frameH, DXGI_FORMAT_B8G8R8A8_UNORM, D3D11_BIND_RENDER_TARGET);
        auto cpu = gpu.texture(frameW, frameH, DXGI_FORMAT_B8G8R8A8_UNORM, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ);
        RECT all = { 0, 0, (LONG)frameW, (LONG)frameH };
        Converter c;
        if (!rgb || !cpu || !c.run(gpu, frame.Get(), frameW, frameH, rgb.Get(), frameW, frameH, all, false)) return false;
        gpu.ctx->CopyResource(cpu.Get(), rgb.Get());
        D3D11_MAPPED_SUBRESOURCE m;
        if (FAILED(gpu.ctx->Map(cpu.Get(), 0, D3D11_MAP_READ, 0, &m))) return false;
        BITMAPFILEHEADER fh = { 0x4D42, 54 + frameW * frameH * 4, 0, 0, 54 };
        BITMAPINFOHEADER ih = { 40, (LONG)frameW, -(LONG)frameH, 1, 32 };
        FILE* f = nullptr;
        if (!_wfopen_s(&f, path.c_str(), L"wb")) {
            fwrite(&fh, sizeof(fh), 1, f);
            fwrite(&ih, sizeof(ih), 1, f);
            for (UINT y = 0; y < frameH; y++) fwrite((BYTE*)m.pData + y * m.RowPitch, 4, frameW, f);
            fclose(f);
        }
        gpu.ctx->Unmap(cpu.Get(), 0);
        return f != nullptr;
    }

    // Area of the window taken by the image, keeping the ratio.
    static RECT videoRect(UINT cw, UINT ch, UINT vw, UINT vh) {
        double s = std::min((double)cw / vw, (double)ch / vh);
        LONG w = (LONG)(vw * s), h = (LONG)(vh * s);
        RECT r = { (LONG)(cw - w) / 2, (LONG)(ch - h) / 2, 0, 0 };
        r.right = r.left + w;
        r.bottom = r.top + h;
        return r;
    }

private:
    bool openDecoder() {
        mft.Reset();
        if (FAILED(CoCreateInstance(CLSID_CMSH264DecoderMFT, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&mft)))) return false;
        ComPtr<IMFAttributes> a;
        if (SUCCEEDED(mft->GetAttributes(&a))) a->SetUINT32(CODECAPI_AVLowLatencyMode, TRUE);
        mft->ProcessMessage(MFT_MESSAGE_SET_D3D_MANAGER, (ULONG_PTR)gpu.manager.Get());
        ComPtr<IMFMediaType> in;
        MFCreateMediaType(&in);
        in->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        in->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        MFSetAttributeSize(in.Get(), MF_MT_FRAME_SIZE, vw, vh);
        if (FAILED(mft->SetInputType(0, in.Get(), 0))) return false;
        if (!chooseOutput()) return false;
        mft->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
        mft->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
        return true;
    }

    bool chooseOutput() {
        ComPtr<IMFMediaType> t;
        for (DWORD i = 0; SUCCEEDED(mft->GetOutputAvailableType(0, i, &t)); i++) {
            GUID sub = {};
            t->GetGUID(MF_MT_SUBTYPE, &sub);
            if (sub == MFVideoFormat_NV12) return SUCCEEDED(mft->SetOutputType(0, t.Get(), 0));
            t.Reset();
        }
        return false;
    }

    void drain() {
        for (int guard = 0; guard < 16; guard++) {
            MFT_OUTPUT_STREAM_INFO si = {};
            mft->GetOutputStreamInfo(0, &si);
            MFT_OUTPUT_DATA_BUFFER od = {};
            ComPtr<IMFSample> mine;
            if (!(si.dwFlags & (MFT_OUTPUT_STREAM_PROVIDES_SAMPLES | MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES))) {
                ComPtr<IMFMediaBuffer> b;
                MFCreateSample(&mine);
                MFCreateMemoryBuffer(si.cbSize, &b);
                mine->AddBuffer(b.Get());
                od.pSample = mine.Get();
            }
            DWORD status = 0;
            HRESULT hr = mft->ProcessOutput(0, 1, &od, &status);
            if (od.pEvents) od.pEvents->Release();
            ComPtr<IMFSample> s;
            if (mine) s = mine;
            else if (od.pSample) s.Attach(od.pSample);
            if (hr == MF_E_TRANSFORM_STREAM_CHANGE) {
                if (!chooseOutput()) return;
                continue;
            }
            if (FAILED(hr) || !s) return;
            keep(s.Get());
        }
    }

    void keep(IMFSample* s) {
        ComPtr<IMFMediaBuffer> b;
        if (FAILED(s->GetBufferByIndex(0, &b))) return;
        ComPtr<IMFDXGIBuffer> dx;
        ComPtr<ID3D11Texture2D> src;
        UINT index = 0, tw = vw, th = vh;
        if (SUCCEEDED(b.As(&dx)) && SUCCEEDED(dx->GetResource(IID_PPV_ARGS(&src)))) {
            dx->GetSubresourceIndex(&index);
            D3D11_TEXTURE2D_DESC d;
            src->GetDesc(&d);
            tw = d.Width;
            th = d.Height;
        }
        D3D11_TEXTURE2D_DESC cur = {};
        if (frame) frame->GetDesc(&cur);
        if (!src) th = (vh + 15) & ~15u;
        if (cur.Width != tw || cur.Height != th)
            frame = gpu.texture(tw, th, DXGI_FORMAT_NV12, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
        if (!frame) return;
        if (src) {
            gpu.ctx->CopySubresourceRegion(frame.Get(), 0, 0, 0, 0, src.Get(), index, nullptr);
        } else {
            // software decoder: NV12 in memory
            ComPtr<IMFMediaBuffer> c;
            BYTE* p = nullptr;
            DWORD len = 0;
            if (FAILED(s->ConvertToContiguousBuffer(&c)) || FAILED(c->Lock(&p, nullptr, &len))) return;
            if (len >= tw * th * 3 / 2) gpu.ctx->UpdateSubresource(frame.Get(), 0, nullptr, p, tw, 0);
            c->Unlock();
        }
        frameW = vw;
        frameH = vh;
        decoded++;
    }
};
