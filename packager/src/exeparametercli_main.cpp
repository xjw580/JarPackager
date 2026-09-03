#include "exeparametercli.h"

#define NOMINMAX
#include <Windows.h>

#include <filesystem>
#include <string>
#include <vector>

namespace
{
    std::filesystem::path applicationFilePath()
    {
        std::wstring buffer(32768, L'\0');
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0 || length == buffer.size())
        {
            return {};
        }
        buffer.resize(length);
        return buffer;
    }
}

int wmain(const int argc, wchar_t* argv[])
{
    std::vector<std::wstring> arguments;
    arguments.reserve(static_cast<std::size_t>(argc));
    for (int index = 0; index < argc; ++index)
    {
        arguments.emplace_back(argv[index]);
    }
    return PackagerCli::run(arguments, applicationFilePath());
}
