#include "wicimage.h"

#define NOMINMAX
#include <Windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <filesystem>

namespace
{
    using Microsoft::WRL::ComPtr;

    void require(const bool condition)
    {
        if (!condition)
        {
            std::abort();
        }
    }

    class TemporaryDirectory
    {
    public:
        TemporaryDirectory()
        {
            static std::atomic_uint64_t sequence{};
            path_ = std::filesystem::temp_directory_path() /
            (L"jar-packager-wic-test-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                std::to_wstring(sequence.fetch_add(1, std::memory_order_relaxed)));
            require(std::filesystem::create_directories(path_));
        }

        ~TemporaryDirectory()
        {
            std::error_code error;
            std::filesystem::remove_all(path_, error);
        }

        [[nodiscard]] const std::filesystem::path& path() const
        {
            return path_;
        }

    private:
        std::filesystem::path path_;
    };

    void writeImage(IWICImagingFactory* factory, const GUID& containerFormat,
                    const std::filesystem::path& path)
    {
        ComPtr<IWICStream> stream;
        require(SUCCEEDED(factory->CreateStream(&stream)));
        require(SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)));

        ComPtr<IWICBitmapEncoder> encoder;
        require(SUCCEEDED(factory->CreateEncoder(containerFormat, nullptr, &encoder)));
        require(SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)));

        ComPtr<IWICBitmapFrameEncode> frame;
        ComPtr<IPropertyBag2> properties;
        require(SUCCEEDED(encoder->CreateNewFrame(&frame, &properties)));
        require(SUCCEEDED(frame->Initialize(properties.Get())));
        require(SUCCEEDED(frame->SetSize(1, 1)));

        WICPixelFormatGUID pixelFormat = GUID_WICPixelFormat24bppBGR;
        require(SUCCEEDED(frame->SetPixelFormat(&pixelFormat)));
        require(IsEqualGUID(pixelFormat, GUID_WICPixelFormat24bppBGR));

        std::array<BYTE, 3> pixel{0x20, 0x80, 0xE0};
        require(SUCCEEDED(frame->WritePixels(1, static_cast<UINT>(pixel.size()),
                                             static_cast<UINT>(pixel.size()), pixel.data())));
        require(SUCCEEDED(frame->Commit()));
        require(SUCCEEDED(encoder->Commit()));
    }

    bool hasPngSignature(const std::vector<std::byte>& data)
    {
        constexpr std::array signature{
            std::byte{0x89}, std::byte{0x50}, std::byte{0x4E}, std::byte{0x47},
            std::byte{0x0D}, std::byte{0x0A}, std::byte{0x1A}, std::byte{0x0A},
        };
        return data.size() >= signature.size() &&
            std::equal(signature.begin(), signature.end(), data.begin());
    }
}

int main()
{
    const HRESULT initialization = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    require(SUCCEEDED(initialization));

    ComPtr<IWICImagingFactory> factory;
    require(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(&factory))));

    TemporaryDirectory directory;
    const std::filesystem::path pngPath = directory.path() / L"splash.png";
    const std::filesystem::path jpegPath = directory.path() / L"splash.jpeg";
    const std::filesystem::path bitmapPath = directory.path() / L"splash.bmp";
    writeImage(factory.Get(), GUID_ContainerFormatPng, pngPath);
    writeImage(factory.Get(), GUID_ContainerFormatJpeg, jpegPath);
    writeImage(factory.Get(), GUID_ContainerFormatBmp, bitmapPath);

    const auto png = PackagerCore::loadSplashImageAsPng(pngPath);
    require(png.has_value());
    require(hasPngSignature(*png));

    const auto jpeg = PackagerCore::loadSplashImageAsPng(jpegPath);
    require(jpeg.has_value());
    require(hasPngSignature(*jpeg));

    const auto bitmap = PackagerCore::loadSplashImageAsPng(bitmapPath);
    require(!bitmap.has_value());
    require(bitmap.error().find(L"仅支持PNG、JPG或JPEG") != std::wstring::npos);

    factory.Reset();
    CoUninitialize();
}
