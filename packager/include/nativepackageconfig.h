#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace PackagerCore
{
    struct PackageConfig
    {
        std::filesystem::path jarPath;
        std::filesystem::path outputPath;
        std::vector<std::wstring> jvmArgs;
        std::vector<std::wstring> programArgs;
        std::wstring javaPath;
        std::wstring jarExtractPath;
        int launchMode = 0;
        std::uint64_t javaVersion = 0;
        std::wstring mainClass;
        bool enableSplash = false;
        std::filesystem::path splashImagePath;
        bool splashShowProgress = false;
        bool splashShowProgressText = false;
        int launchTime = 0;
        std::wstring splashProgramName;
        std::wstring splashProgramVersion;
        std::filesystem::path iconPath;
        bool showConsole = false;
        bool requireAdmin = false;
        std::filesystem::path externalExePath;
        bool enableZip = false;
        std::vector<std::filesystem::path> zipPaths;
        float titlePosX = 50.0F;
        float titlePosY = 33.0F;
        float versionPosX = 50.0F;
        float versionPosY = 45.0F;
        float statusPosX = 5.0F;
        float statusPosY = 85.0F;
        float titleFontSizePercent = 15.0F;
        float versionFontSizePercent = 9.0F;
        float statusFontSizePercent = 5.5F;
    };

    [[nodiscard]] std::expected<std::string, std::wstring> toJson(const PackageConfig& config);

    [[nodiscard]] std::expected<PackageConfig, std::wstring> fromJson(std::string_view jsonText);

    [[nodiscard]] std::expected<PackageConfig, std::wstring> loadConfig(const std::filesystem::path& path);

    [[nodiscard]] std::expected<void, std::wstring> saveConfig(const std::filesystem::path& path,
                                                               const PackageConfig& config);

    [[nodiscard]] std::expected<std::string, std::wstring> toUtf8(std::wstring_view value);

    [[nodiscard]] std::expected<std::wstring, std::wstring> fromUtf8(std::string_view value);
}
