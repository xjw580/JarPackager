#pragma once

#include <cstddef>
#include <expected>
#include <filesystem>
#include <string>
#include <vector>

namespace PackagerCore
{
    [[nodiscard]] std::expected<std::vector<std::byte>, std::wstring>
    loadSplashImageAsPng(const std::filesystem::path& path);
}
