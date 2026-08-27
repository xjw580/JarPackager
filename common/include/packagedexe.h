#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <vector>

namespace JarCommon {
    enum class LaunchMode { JavaExe = 0, DirectJVM = 1 };

    inline constexpr unsigned int JAR_MAGIC = 0x4A415246; // "JARF"

#pragma pack(push, 1)
    struct JarFooter {
        unsigned int magic;
        unsigned long long jarOffset;
        unsigned long long jarSize;
        unsigned long long splashImageSize;
        bool splashShowProgress;
        bool splashShowProgressText;
        int launchTime;
        unsigned long long timestamp;
        unsigned int javaVersion;
        unsigned int mainClassLength;
        unsigned int jvmArgsLength;
        unsigned int programArgsLength;
        unsigned int javaPathLength;
        unsigned int jarExtractPathLength;
        unsigned int splashProgramNameLength;
        unsigned int splashProgramVersionLength;
        LaunchMode launchMode;
        float titlePosX;
        float titlePosY;
        float versionPosX;
        float versionPosY;
        float statusPosX;
        float statusPosY;
        float titleFontSizePercent;
        float versionFontSizePercent;
        float statusFontSizePercent;
    };
#pragma pack(pop)

    struct PackagedExeLayout {
        std::uint64_t jarOffset;
        std::uint64_t jarSize;
        std::uint64_t splashImageSize;
        std::uint64_t timestamp;
    };

    struct PackagedExeParameters {
        bool splashShowProgress = false;
        bool splashShowProgressText = false;
        int launchTime = 0;
        std::uint32_t javaVersion = 0;
        std::wstring mainClass;
        std::vector<std::wstring> jvmArgs;
        std::vector<std::wstring> programArgs;
        std::wstring javaPath;
        std::wstring jarExtractPath;
        std::wstring splashProgramName;
        std::wstring splashProgramVersion;
        LaunchMode launchMode = LaunchMode::JavaExe;
        float titlePosX = 50.0f;
        float titlePosY = 33.0f;
        float versionPosX = 50.0f;
        float versionPosY = 45.0f;
        float statusPosX = 5.0f;
        float statusPosY = 85.0f;
        float titleFontSizePercent = 15.0f;
        float versionFontSizePercent = 9.0f;
        float statusFontSizePercent = 5.5f;

        bool operator==(const PackagedExeParameters &) const = default;
    };

    struct PackagedExeInfo {
        PackagedExeLayout layout;
        PackagedExeParameters parameters;

        [[nodiscard]] bool hasSplashImage() const { return layout.splashImageSize > 0; }
    };

    using ByteArray = std::vector<std::byte>;

    [[nodiscard]] std::expected<PackagedExeInfo, std::wstring> readPackagedExe(const std::filesystem::path &path);

    [[nodiscard]] std::expected<ByteArray, std::wstring>
    encodePackagedExeTrailer(const PackagedExeLayout &layout, const PackagedExeParameters &parameters);

    [[nodiscard]] std::expected<void, std::wstring>
    rewritePackagedExeParameters(const std::filesystem::path &sourcePath, const std::filesystem::path &outputPath,
                                 const PackagedExeParameters &parameters);
} // namespace JarCommon
