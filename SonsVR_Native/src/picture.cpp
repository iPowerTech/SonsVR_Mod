#include "picture.h"

#include "log.h"

#include <objbase.h>
#include <wincodec.h>
#include <wrl/client.h>

namespace sonsvr {

using Microsoft::WRL::ComPtr;

std::vector<uint32_t> loadPicture(const wchar_t* resource, int width, int height) {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<const wchar_t*>(&loadPicture), &self);
    HRSRC found = FindResourceW(self, resource, RT_RCDATA);
    HGLOBAL loaded = found != nullptr ? LoadResource(self, found) : nullptr;
    if (loaded == nullptr) {
        LOG_ERROR("Picture '%ls' is missing", resource);
        return {};
    }
    // The engine has usually set COM up for this thread already; then this only counts.
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::vector<uint32_t> pixels(static_cast<size_t>(width) * static_cast<size_t>(height));
    HRESULT result;
    {
        ComPtr<IWICImagingFactory> factory;
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICFormatConverter> converter;
        ComPtr<IWICBitmapScaler> scaler;
        result = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
        if (SUCCEEDED(result)) result = factory->CreateStream(&stream);
        if (SUCCEEDED(result)) {
            result = stream->InitializeFromMemory(static_cast<BYTE*>(LockResource(loaded)), SizeofResource(self, found));
        }
        if (SUCCEEDED(result)) {
            result = factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder);
        }
        if (SUCCEEDED(result)) result = decoder->GetFrame(0, &frame);
        if (SUCCEEDED(result)) result = factory->CreateFormatConverter(&converter);
        if (SUCCEEDED(result)) {
            result = converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGR, WICBitmapDitherTypeNone, nullptr, 0,
                                           WICBitmapPaletteTypeCustom);
        }
        if (SUCCEEDED(result)) result = factory->CreateBitmapScaler(&scaler);
        if (SUCCEEDED(result)) {
            result = scaler->Initialize(converter.Get(), static_cast<UINT>(width), static_cast<UINT>(height),
                                        WICBitmapInterpolationModeFant);
        }
        if (SUCCEEDED(result)) {
            result = scaler->CopyPixels(nullptr, static_cast<UINT>(width) * 4, static_cast<UINT>(pixels.size() * 4),
                                        reinterpret_cast<BYTE*>(pixels.data()));
        }
    }
    if (SUCCEEDED(com)) {
        CoUninitialize();
    }
    if (FAILED(result)) {
        LOG_ERROR("Picture '%ls' could not be read: 0x%08lX", resource, static_cast<unsigned long>(result));
        return {};
    }
    return pixels;
}

} // namespace sonsvr
