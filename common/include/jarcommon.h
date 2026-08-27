#pragma once

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "packagedexe.h"

namespace JarCommon {
    inline constexpr auto JVM_DLL_NAME = L"jvm.dll";

    inline constexpr auto JAVA_EXE_NAME = L"java.exe";

    // 自定义消息：更新进度
    // wParam: progress (0-100)
    // lParam: NA
    inline constexpr unsigned int WM_SPLASH_UPDATE = 0x0400 + 100;

    namespace SplashLayout {
        // 百分比常量
        inline constexpr float BaseMarginPercent = 0.055f;
        inline constexpr float TitleHeightPercent = 0.185f;
        inline constexpr float VersionHeightPercent = 0.11f;
        inline constexpr float ProgressHeightPercent = 0.015f;
        inline constexpr float StatusYOffsetPercent = 0.13f;
        inline constexpr float StatusHeightPercent = 0.09f;

        inline constexpr float TitleMaxFontSizePercent = 0.15f;
        inline constexpr float VersionMaxFontSizePercent = 0.09f;
        inline constexpr float StatusMaxFontSizePercent = 0.055f;
        inline constexpr float ShadowRectOffsetPercent = 0.06f;
    } // namespace SplashLayout

    extern const std::unordered_map<std::string, unsigned int> JAVA_VERSION_MAP;

    [[nodiscard]] std::vector<std::wstring> withProgramProperties(const std::vector<std::wstring> &jvmArgs,
                                                                  std::wstring_view programName,
                                                                  std::wstring_view programVersion);

    [[nodiscard]] std::wstring quoteWindowsCommandLineArgument(std::wstring_view argument);
} // namespace JarCommon
