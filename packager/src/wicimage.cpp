#include "wicimage.h"

#define NOMINMAX
#include <Windows.h>
#include <Shlwapi.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <limits>

namespace
{
    using Microsoft::WRL::ComPtr;

    std::wstring hresultMessage(const HRESULT result)
    {
        wchar_t* buffer = nullptr;
        const DWORD length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                            FORMAT_MESSAGE_IGNORE_INSERTS,
                                            nullptr, static_cast<DWORD>(result), 0,
                                            reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);
        if (length == 0 || buffer == nullptr)
        {
            return L"HRESULT=" + std::to_wstring(static_cast<unsigned long>(result));
        }
        std::wstring message(buffer, length);
        LocalFree(buffer);
        while (!message.empty() && (message.back() == L'\r' || message.back() == L'\n'))
        {
            message.pop_back();
        }
        return message;
    }

    std::expected<std::vector<std::byte>, std::wstring> readFile(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
        {
            return std::unexpected(L"无法打开启动图: " + path.wstring());
        }
        file.seekg(0, std::ios::end);
        const std::streamoff size = file.tellg();
        if (size < 0)
        {
            return std::unexpected(L"无法获取启动图大小: " + path.wstring());
        }
        file.seekg(0, std::ios::beg);
        std::vector<std::byte> data(static_cast<std::size_t>(size));
        file.read(reinterpret_cast<char*>(data.data()), size);
        if (file.gcount() != size)
        {
            return std::unexpected(L"读取启动图失败: " + path.wstring());
        }
        return data;
    }

    std::expected<std::vector<std::byte>, std::wstring> encodeFrameAsPng(IWICImagingFactory* factory,
                                                                         IWICBitmapFrameDecode* frame)
    {
        ComPtr<IStream> memoryStream;
        HRESULT result = CreateStreamOnHGlobal(nullptr, TRUE, &memoryStream);
        if (FAILED(result))
        {
            return std::unexpected(L"创建PNG内存流失败: " + hresultMessage(result));
        }

        ComPtr<IWICStream> wicStream;
        result = factory->CreateStream(&wicStream);
        if (FAILED(result) || FAILED(result = wicStream->InitializeFromIStream(memoryStream.Get())))
        {
            return std::unexpected(L"初始化PNG输出流失败: " + hresultMessage(result));
        }

        ComPtr<IWICBitmapEncoder> encoder;
        result = factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
        if (FAILED(result) || FAILED(result = encoder->Initialize(wicStream.Get(), WICBitmapEncoderNoCache)))
        {
            return std::unexpected(L"初始化PNG编码器失败: " + hresultMessage(result));
        }

        ComPtr<IWICBitmapFrameEncode> outputFrame;
        ComPtr<IPropertyBag2> properties;
        result = encoder->CreateNewFrame(&outputFrame, &properties);
        if (FAILED(result) || FAILED(result = outputFrame->Initialize(properties.Get())))
        {
            return std::unexpected(L"创建PNG帧失败: " + hresultMessage(result));
        }

        UINT width = 0;
        UINT height = 0;
        result = frame->GetSize(&width, &height);
        if (FAILED(result) || FAILED(result = outputFrame->SetSize(width, height)))
        {
            return std::unexpected(L"设置PNG尺寸失败: " + hresultMessage(result));
        }

        ComPtr<IWICFormatConverter> converter;
        result = factory->CreateFormatConverter(&converter);
        if (FAILED(result) ||
            FAILED(result = converter->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone,
                                                  nullptr, 0.0, WICBitmapPaletteTypeCustom)))
        {
            return std::unexpected(L"转换JPG像素格式失败: " + hresultMessage(result));
        }

        WICPixelFormatGUID pixelFormat = GUID_WICPixelFormat32bppBGRA;
        if (FAILED(result = outputFrame->SetPixelFormat(&pixelFormat)) ||
            FAILED(result = outputFrame->WriteSource(converter.Get(), nullptr)) ||
            FAILED(result = outputFrame->Commit()) || FAILED(result = encoder->Commit()))
        {
            return std::unexpected(L"编码PNG失败: " + hresultMessage(result));
        }

        STATSTG statistics{};
        if (FAILED(result = memoryStream->Stat(&statistics, STATFLAG_NONAME)) ||
            statistics.cbSize.QuadPart > std::numeric_limits<std::size_t>::max())
        {
            return std::unexpected(L"获取PNG数据大小失败: " + hresultMessage(result));
        }
        LARGE_INTEGER beginning{};
        if (FAILED(result = memoryStream->Seek(beginning, STREAM_SEEK_SET, nullptr)))
        {
            return std::unexpected(L"定位PNG数据失败: " + hresultMessage(result));
        }

        std::vector<std::byte> data(static_cast<std::size_t>(statistics.cbSize.QuadPart));
        std::size_t offset = 0;
        while (offset < data.size())
        {
            const ULONG chunk = static_cast<ULONG>(
                std::min<std::size_t>(data.size() - offset, std::numeric_limits<ULONG>::max()));
            ULONG bytesRead = 0;
            result = memoryStream->Read(data.data() + offset, chunk, &bytesRead);
            if (FAILED(result) || bytesRead == 0)
            {
                return std::unexpected(L"读取PNG数据失败: " + hresultMessage(result));
            }
            offset += bytesRead;
        }
        return data;
    }
}

std::expected<std::vector<std::byte>, std::wstring>
PackagerCore::loadSplashImageAsPng(const std::filesystem::path& path)
{
    const HRESULT initialization = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool uninitialize = SUCCEEDED(initialization);
    if (FAILED(initialization) && initialization != RPC_E_CHANGED_MODE)
    {
        return std::unexpected(L"初始化Windows图像组件失败: " + hresultMessage(initialization));
    }

    struct ComUninitializer
    {
        bool active;

        ~ComUninitializer()
        {
            if (active)
            {
                CoUninitialize();
            }
        }
    } uninitializer{uninitialize};

    ComPtr<IWICImagingFactory> factory;
    HRESULT result = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(&factory));
    if (FAILED(result))
    {
        return std::unexpected(L"创建Windows图像组件失败: " + hresultMessage(result));
    }

    ComPtr<IWICBitmapDecoder> decoder;
    result = factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad,
                                                &decoder);
    if (FAILED(result))
    {
        return std::unexpected(L"无法读取启动图: " + path.wstring() + L"，" + hresultMessage(result));
    }

    GUID containerFormat{};
    result = decoder->GetContainerFormat(&containerFormat);
    if (FAILED(result))
    {
        return std::unexpected(L"无法识别启动图格式: " + hresultMessage(result));
    }
    if (IsEqualGUID(containerFormat, GUID_ContainerFormatPng))
    {
        return readFile(path);
    }
    if (!IsEqualGUID(containerFormat, GUID_ContainerFormatJpeg))
    {
        return std::unexpected(L"启动图仅支持PNG、JPG或JPEG格式");
    }

    ComPtr<IWICBitmapFrameDecode> frame;
    result = decoder->GetFrame(0, &frame);
    if (FAILED(result))
    {
        return std::unexpected(L"读取JPG图像帧失败: " + hresultMessage(result));
    }
    return encodeFrameAsPng(factory.Get(), frame.Get());
}
