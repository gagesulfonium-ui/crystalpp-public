#include "platform/Png.h"

#include <windows.h>
#include <wincodec.h>

#include <algorithm>
#include <cstdint>
#include <vector>

#pragma comment(lib, "windowscodecs.lib")

namespace cx::platform {

namespace {

template <typename T>
void SafeRelease(T*& pointer) {
    if (pointer) {
        pointer->Release();
        pointer = nullptr;
    }
}

bool WriteBgraPngToStream(IWICImagingFactory* factory, IStream* stream, int width, int height,
                          const uint8_t* bgraTopDown, std::string* error) {
    IWICBitmapEncoder* encoder = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    bool ok = false;
    do {
        if (FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder))) {
            if (error) *error = "cannot create the PNG encoder";
            break;
        }
        if (FAILED(encoder->Initialize(stream, WICBitmapEncoderNoCache))) {
            if (error) *error = "cannot initialize the PNG encoder";
            break;
        }
        if (FAILED(encoder->CreateNewFrame(&frame, nullptr)) || !frame) {
            if (error) *error = "cannot create the PNG frame";
            break;
        }
        if (FAILED(frame->Initialize(nullptr))) {
            if (error) *error = "cannot initialize the PNG frame";
            break;
        }
        if (FAILED(frame->SetSize(static_cast<UINT>(width), static_cast<UINT>(height)))) {
            if (error) *error = "invalid PNG size";
            break;
        }
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        if (FAILED(frame->SetPixelFormat(&format)) ||
            !IsEqualGUID(format, GUID_WICPixelFormat32bppBGRA)) {
            if (error) *error = "unsupported PNG pixel format";
            break;
        }
        const uint64_t totalBytes = static_cast<uint64_t>(width) * static_cast<uint64_t>(height) * 4ULL;
        if (totalBytes == 0 || totalBytes > 0x7FFFFFFFULL) {
            if (error) *error = "PNG image buffer exceeds supported size";
            break;
        }
        const UINT stride = static_cast<UINT>(width) * 4;
        if (FAILED(frame->WritePixels(static_cast<UINT>(height), stride,
                                      static_cast<UINT>(totalBytes), const_cast<BYTE*>(bgraTopDown)))) {
            if (error) *error = "PNG pixel upload failed";
            break;
        }
        if (FAILED(frame->Commit())) {
            if (error) *error = "PNG frame commit failed";
            break;
        }
        if (FAILED(encoder->Commit())) {
            if (error) *error = "PNG encoder commit failed";
            break;
        }
        ok = true;
    } while (false);
    SafeRelease(frame);
    SafeRelease(encoder);
    return ok;
}

bool WritePngToStream(IWICImagingFactory* factory, IStream* stream, int width, int height,
                      const uint8_t* rgbaTopDown, std::string* error) {
    const uint64_t totalBytes = static_cast<uint64_t>(width) * static_cast<uint64_t>(height) * 4ULL;
    if (totalBytes == 0 || totalBytes > 0x7FFFFFFFULL) {
        if (error) *error = "PNG image buffer exceeds supported size";
        return false;
    }
    std::vector<uint8_t> bgra(static_cast<size_t>(totalBytes));
    for (size_t i = 0; i < bgra.size(); i += 4) {
        bgra[i + 0] = rgbaTopDown[i + 2];
        bgra[i + 1] = rgbaTopDown[i + 1];
        bgra[i + 2] = rgbaTopDown[i + 0];
        bgra[i + 3] = rgbaTopDown[i + 3];
    }
    return WriteBgraPngToStream(factory, stream, width, height, bgra.data(), error);
}

}  // namespace

bool SavePng(const std::wstring& path, int width, int height, const uint8_t* rgbaBottomUp, std::string* error) {
    if (width <= 0 || height <= 0 || !rgbaBottomUp) {
        if (error) *error = "invalid image data";
        return false;
    }

    const uint64_t totalBytes = static_cast<uint64_t>(width) * static_cast<uint64_t>(height) * 4ULL;
    if (totalBytes == 0 || totalBytes > 0x7FFFFFFFULL) {
        if (error) *error = "PNG image buffer exceeds supported size";
        return false;
    }
    // Flip bottom-up OpenGL RGBA8 directly into top-down BGRA8 in a single pass.
    std::vector<uint8_t> bgra(static_cast<size_t>(totalBytes));
    const size_t rowBytes = static_cast<size_t>(width) * 4;
    for (int y = 0; y < height; ++y) {
        const uint8_t* srcRow = rgbaBottomUp + static_cast<size_t>(height - 1 - y) * rowBytes;
        uint8_t* dstRow = bgra.data() + static_cast<size_t>(y) * rowBytes;
        for (size_t x = 0; x < rowBytes; x += 4) {
            dstRow[x + 0] = srcRow[x + 2];
            dstRow[x + 1] = srcRow[x + 1];
            dstRow[x + 2] = srcRow[x + 0];
            dstRow[x + 3] = srcRow[x + 3];
        }
    }

    IWICImagingFactory* factory = nullptr;
    IWICStream* stream = nullptr;
    bool ok = false;
    do {
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(&factory)))) {
            if (error) *error = "WIC is unavailable";
            break;
        }
        if (FAILED(factory->CreateStream(&stream))) {
            if (error) *error = "cannot create a WIC stream";
            break;
        }
        if (FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))) {
            if (error) *error = "cannot open the output file";
            break;
        }
        ok = WriteBgraPngToStream(factory, stream, width, height, bgra.data(), error);
    } while (false);
    SafeRelease(stream);
    SafeRelease(factory);
    return ok;
}

bool EncodePng(int width, int height, const uint8_t* rgbaTopDown, std::vector<uint8_t>& out, std::string* error) {
    out.clear();
    if (width <= 0 || height <= 0 || !rgbaTopDown) {
        if (error) *error = "invalid image data";
        return false;
    }
    IWICImagingFactory* factory = nullptr;
    IStream* stream = nullptr;
    bool ok = false;
    do {
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(&factory)))) {
            if (error) *error = "WIC is unavailable";
            break;
        }
        if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream))) {
            if (error) *error = "cannot create a memory stream";
            break;
        }
        if (!WritePngToStream(factory, stream, width, height, rgbaTopDown, error)) break;
        STATSTG stats{};
        if (FAILED(stream->Stat(&stats, STATFLAG_NONAME))) {
            if (error) *error = "cannot size the PNG stream";
            break;
        }
        if (stats.cbSize.QuadPart > 0x7FFFFFFFULL) {
            if (error) *error = "encoded PNG stream too large";
            break;
        }
        out.resize(static_cast<size_t>(stats.cbSize.QuadPart));
        LARGE_INTEGER zero{};
        if (FAILED(stream->Seek(zero, STREAM_SEEK_SET, nullptr))) {
            if (error) *error = "cannot seek the PNG stream";
            out.clear();
            break;
        }
        ULONG read = 0;
        if (FAILED(stream->Read(out.data(), static_cast<ULONG>(out.size()), &read)) ||
            static_cast<size_t>(read) != out.size()) {
            if (error) *error = "cannot read back the PNG stream";
            out.clear();
            break;
        }
        ok = true;
    } while (false);
    SafeRelease(stream);
    SafeRelease(factory);
    return ok;
}

}  // namespace cx::platform

