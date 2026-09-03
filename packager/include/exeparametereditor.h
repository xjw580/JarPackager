#pragma once

#include <expected>
#include <filesystem>
#include <string>

#include "nativepackageconfig.h"

namespace PackagerCore
{
    class ExeParameterEditor final
    {
    public:
        ExeParameterEditor() = delete;

        [[nodiscard]] static std::expected<PackageConfig, std::wstring>
        readParameters(const std::filesystem::path& exePath);

        [[nodiscard]] static std::expected<void, std::wstring>
        rewriteParameters(const std::filesystem::path& sourcePath, const std::filesystem::path& outputPath,
                          const PackageConfig& config);

        [[nodiscard]] static std::expected<void, std::wstring>
        modifyProperties(const std::filesystem::path& exePath, const std::filesystem::path& iconPath,
                         bool showConsole, bool requireAdmin);
    };
}
