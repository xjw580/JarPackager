#pragma once

#include <expected>
#include <filesystem>
#include <functional>
#include <stop_token>
#include <string>
#include <string_view>

#include "nativepackageconfig.h"

namespace PackagerCore
{
    enum class LogLevel
    {
        Information,
        Warning,
    };

    using LogSink = std::function<void(LogLevel, std::wstring_view)>;

    struct OperationContext
    {
        std::stop_token stopToken;
        LogSink log;
    };

    struct PackageResult
    {
        std::filesystem::path outputPath;
        std::wstring zipError;
    };

    inline constexpr std::wstring_view CancellationError = L"打包已取消";

    [[nodiscard]] std::expected<PackageResult, std::wstring>
    packageFromConfigFile(const std::filesystem::path& configPath,
                          const std::filesystem::path& applicationFilePath,
                          const OperationContext& context = {});

    [[nodiscard]] std::expected<PackageResult, std::wstring>
    packageFromConfig(const PackageConfig& config, const std::filesystem::path& applicationFilePath,
                      const OperationContext& context = {});

    [[nodiscard]] std::expected<PackageConfig, std::wstring>
    extractPackageInfo(const std::filesystem::path& executablePath);
}
