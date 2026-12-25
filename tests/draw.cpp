// Draws the window's contents into PNG files: docs/window-light.png and window-dark.png come from here.
#include "picture.h"
#include <d2d1helper.h>
#include <wincodec.h>
#include <cmath>
#include <iostream>
#include <string>

using Microsoft::WRL::ComPtr;

int wmain(int argc, wchar_t** argv) {
    const std::wstring folder = argc > 1 ? argv[1] : L".";
    ComPtr<IWICImagingFactory> images;
    ComPtr<ID2D1Factory> draw;
    ComPtr<IDWriteFactory> write;
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) || FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&images))) ||
        FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, draw.GetAddressOf())) ||
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(write.GetAddressOf())))) return 1;
    Picture picture(*write.Get());
    const auto make = [&](const Computer& computer, View view, const wchar_t* name) {
        const float scale = 2;
        const UINT w = static_cast<UINT>(view.size.width * scale), h = static_cast<UINT>(view.size.height * scale);
        ComPtr<IWICBitmap> bitmap;
        ComPtr<ID2D1RenderTarget> target;
        images->CreateBitmap(w, h, GUID_WICPixelFormat32bppBGR, WICBitmapCacheOnLoad, &bitmap);
        draw->CreateWicBitmapRenderTarget(bitmap.Get(), D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_IGNORE), 96 * scale, 96 * scale), &target);
        if (!target) return -1.f;
        target->BeginDraw();
        const float height = picture.draw(*target.Get(), computer, view);
        const bool ok = SUCCEEDED(target->EndDraw());
        if (name) {
            ComPtr<IWICStream> stream;
            ComPtr<IWICBitmapEncoder> encoder;
            ComPtr<IWICBitmapFrameEncode> frame;
            WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
            images->CreateStream(&stream);
            stream->InitializeFromFilename((folder + L"\\" + name).c_str(), GENERIC_WRITE);
            images->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
            encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache);
            encoder->CreateNewFrame(&frame, nullptr);
            frame->Initialize(nullptr);
            frame->SetSize(w, h);
            frame->SetPixelFormat(&format);
            frame->WriteSource(bitmap.Get(), nullptr);
            if (FAILED(frame->Commit()) || FAILED(encoder->Commit())) return -1.f;
        }
        return ok ? height : -1.f;
    };
    const Computer demo = demoComputer();
    const float height = make(demo, {{620, 10}, 0, false, false, false}, nullptr);
    bool fine = height > 300;
    for (const bool dark : {false, true}) fine &= make(demo, {{620, height}, 0, dark, dark, false}, dark ? L"window-dark.png" : L"window-light.png") == height;
    // Less room makes it taller, never wider. An empty computer is no problem either.
    fine &= make(demo, {{460, 400}, 0, false, false, false}, nullptr) > height;
    fine &= make({}, {{620, 400}, 0, false, false, true}, nullptr) > 0;
    std::cout << (fine ? "drawn, " : "FAILED, ") << std::lround(height) << " high\n";
    return fine ? 0 : 1;
}
