#pragma once

#include <filesystem>
#include <span>
#include <string>
#include <string_view>

namespace PackagerCli
{
    [[nodiscard]] bool handles(std::span<const std::wstring> arguments);

    int run(std::span<const std::wstring> arguments, const std::filesystem::path& applicationFilePath);

    [[nodiscard]] std::wstring usage(std::wstring_view executableName);
}
