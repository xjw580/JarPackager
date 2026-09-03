#include "packagercore.h"

#define NOMINMAX
#include <Windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cwctype>
#include <fstream>
#include <limits>
#include <thread>
#include <vector>

#include "attach.h"
#include "exeparametereditor.h"
#include "jarcommon.h"
#include "packagedexe.h"
#include "wicimage.h"

namespace
{
    std::wstring trim(std::wstring value)
    {
        const auto isSpace = [](const wchar_t character) { return std::iswspace(character) != 0; };
        while (!value.empty() && isSpace(value.front()))
        {
            value.erase(value.begin());
        }
        while (!value.empty() && isSpace(value.back()))
        {
            value.pop_back();
        }
        return value;
    }

    void log(const PackagerCore::OperationContext& context, const PackagerCore::LogLevel level,
             const std::wstring_view message)
    {
        if (context.log)
        {
            context.log(level, message);
        }
    }

    bool cancelled(const PackagerCore::OperationContext& context)
    {
        return context.stopToken.stop_requested();
    }

    std::expected<void, std::wstring> writeBytes(std::ofstream& output, const std::byte* data,
                                                 const std::size_t size, const std::wstring_view error)
    {
        output.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
        if (!output)
        {
            return std::unexpected(std::wstring(error));
        }
        return {};
    }

    std::expected<std::uint64_t, std::wstring>
    appendJar(std::ofstream& output, const std::filesystem::path& jarPath,
              const PackagerCore::OperationContext& context)
    {
        std::ifstream jar(jarPath, std::ios::binary);
        if (!jar)
        {
            return std::unexpected(L"无法打开JAR文件: " + jarPath.wstring());
        }

        std::vector<char> buffer(1024 * 1024);
        std::uint64_t size = 0;
        while (jar)
        {
            if (cancelled(context))
            {
                return std::unexpected(std::wstring(PackagerCore::CancellationError));
            }
            jar.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
            const std::streamsize count = jar.gcount();
            if (count > 0)
            {
                output.write(buffer.data(), count);
                if (!output)
                {
                    return std::unexpected(L"写入JAR数据失败");
                }
                size += static_cast<std::uint64_t>(count);
            }
        }
        if (!jar.eof())
        {
            return std::unexpected(L"读取JAR文件失败: " + jarPath.wstring());
        }
        return size;
    }

    JarCommon::PackagedExeParameters packagedParameters(const PackagerCore::PackageConfig& config)
    {
        return {
            .splashShowProgress = config.splashShowProgress,
            .splashShowProgressText = config.splashShowProgressText,
            .launchTime = config.launchTime,
            .javaVersion = static_cast<std::uint32_t>(config.javaVersion),
            .mainClass = trim(config.mainClass),
            .jvmArgs = config.jvmArgs,
            .programArgs = config.programArgs,
            .javaPath = trim(config.javaPath),
            .jarExtractPath = trim(config.jarExtractPath),
            .splashProgramName = config.enableSplash ? trim(config.splashProgramName) : std::wstring{},
            .splashProgramVersion = config.enableSplash ? trim(config.splashProgramVersion) : std::wstring{},
            .launchMode = config.launchMode == static_cast<int>(JarCommon::LaunchMode::DirectJVM)
                              ? JarCommon::LaunchMode::DirectJVM
                              : JarCommon::LaunchMode::JavaExe,
            .titlePosX = config.titlePosX,
            .titlePosY = config.titlePosY,
            .versionPosX = config.versionPosX,
            .versionPosY = config.versionPosY,
            .statusPosX = config.statusPosX,
            .statusPosY = config.statusPosY,
            .titleFontSizePercent = config.titleFontSizePercent,
            .versionFontSizePercent = config.versionFontSizePercent,
            .statusFontSizePercent = config.statusFontSizePercent,
        };
    }

    std::wstring powerShellLiteral(std::wstring value)
    {
        std::size_t position = 0;
        while ((position = value.find(L'\'', position)) != std::wstring::npos)
        {
            value.insert(position, 1, L'\'');
            position += 2;
        }
        return L"'" + value + L"'";
    }

    std::expected<DWORD, std::wstring> runPowerShell(const std::wstring& script,
                                                     const PackagerCore::OperationContext& context)
    {
        std::wstring commandLine = L"powershell.exe -NoProfile -NonInteractive -Command " +
            JarCommon::quoteWindowsCommandLineArgument(script);
        STARTUPINFOW startupInfo{};
        startupInfo.cb = sizeof(startupInfo);
        PROCESS_INFORMATION processInfo{};
        if (!CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                            &startupInfo, &processInfo))
        {
            return std::unexpected(L"无法启动压缩进程，Windows错误码: " + std::to_wstring(GetLastError()));
        }
        CloseHandle(processInfo.hThread);

        while (WaitForSingleObject(processInfo.hProcess, 100) == WAIT_TIMEOUT)
        {
            if (cancelled(context))
            {
                TerminateProcess(processInfo.hProcess, ERROR_CANCELLED);
                WaitForSingleObject(processInfo.hProcess, INFINITE);
                CloseHandle(processInfo.hProcess);
                return std::unexpected(std::wstring(PackagerCore::CancellationError));
            }
        }
        DWORD exitCode = 0;
        if (!GetExitCodeProcess(processInfo.hProcess, &exitCode))
        {
            const DWORD error = GetLastError();
            CloseHandle(processInfo.hProcess);
            return std::unexpected(L"获取压缩进程退出码失败，Windows错误码: " + std::to_wstring(error));
        }
        CloseHandle(processInfo.hProcess);
        return exitCode;
    }

    std::expected<std::filesystem::path, std::wstring>
    createZipPackage(const PackagerCore::PackageConfig& config, const std::filesystem::path& packagedExe,
                     const PackagerCore::OperationContext& context)
    {
        if (cancelled(context))
        {
            return std::unexpected(std::wstring(PackagerCore::CancellationError));
        }

        const std::filesystem::path zipPath = packagedExe.parent_path() / (packagedExe.stem().wstring() + L".zip");
        log(context, PackagerCore::LogLevel::Information, L"开始创建压缩包: " + zipPath.wstring());

        std::vector<std::filesystem::path> files{packagedExe};
        const std::filesystem::path jarDirectory = config.jarPath.parent_path();
        for (const std::filesystem::path& configuredPath : config.zipPaths)
        {
            std::filesystem::path absolutePath = configuredPath;
            if (!absolutePath.is_absolute())
            {
                absolutePath = jarDirectory / configuredPath;
                std::error_code error;
                if (!std::filesystem::exists(absolutePath, error))
                {
                    absolutePath = packagedExe.parent_path() / configuredPath;
                }
            }
            std::error_code error;
            if (std::filesystem::exists(absolutePath, error))
            {
                files.push_back(std::filesystem::absolute(absolutePath));
                log(context, PackagerCore::LogLevel::Information, L"添加到压缩包: " + absolutePath.wstring());
            }
            else
            {
                log(context, PackagerCore::LogLevel::Warning,
                    L"路径不存在，跳过: " + configuredPath.wstring() + L"（已尝试JAR目录和输出目录）");
            }
        }

        std::error_code error;
        std::filesystem::remove(zipPath, error);
        std::wstring script = L"Compress-Archive -Path ";
        for (std::size_t index = 0; index < files.size(); ++index)
        {
            if (index > 0)
            {
                script += L",";
            }
            script += powerShellLiteral(files[index].wstring());
        }
        script += L" -DestinationPath " + powerShellLiteral(zipPath.wstring()) + L" -Force";

        const auto exitCode = runPowerShell(script, context);
        if (!exitCode)
        {
            std::filesystem::remove(zipPath, error);
            return std::unexpected(exitCode.error());
        }
        if (*exitCode != 0)
        {
            return std::unexpected(L"创建压缩包失败，PowerShell退出码: " + std::to_wstring(*exitCode));
        }

        log(context, PackagerCore::LogLevel::Information, L"压缩包创建成功: " + zipPath.wstring());
        if (!std::filesystem::remove(packagedExe, error) || error)
        {
            return std::unexpected(L"压缩成功，但删除临时EXE失败: " + packagedExe.wstring());
        }
        return zipPath;
    }
}

std::expected<PackagerCore::PackageResult, std::wstring>
PackagerCore::packageFromConfigFile(const std::filesystem::path& configPath,
                                    const std::filesystem::path& applicationFilePath,
                                    const OperationContext& context)
{
    auto config = loadConfig(configPath);
    if (!config)
    {
        return std::unexpected(config.error());
    }
    return packageFromConfig(config.value(), applicationFilePath, context);
}

std::expected<PackagerCore::PackageResult, std::wstring>
PackagerCore::packageFromConfig(const PackageConfig& config, const std::filesystem::path& applicationFilePath,
                                const OperationContext& context)
{
    if (cancelled(context))
    {
        return std::unexpected(std::wstring(CancellationError));
    }
    if (config.jarPath.empty() || config.outputPath.empty())
    {
        return std::unexpected(L"请填写必要的路径信息（JAR路径、输出路径）");
    }
    if (config.launchMode == static_cast<int>(JarCommon::LaunchMode::DirectJVM) &&
        (trim(config.mainClass).empty() || config.javaVersion == 0))
    {
        return std::unexpected(L"DirectJVM模式需要填写主类和Java版本");
    }
    if (config.javaVersion > std::numeric_limits<std::uint32_t>::max())
    {
        return std::unexpected(L"Java版本编码超出EXE可存储范围");
    }

    std::error_code error;
    if (!std::filesystem::is_regular_file(config.jarPath, error))
    {
        return std::unexpected(L"JAR文件不存在: " + config.jarPath.wstring());
    }
    const std::filesystem::path outputDirectory = config.outputPath.parent_path().empty()
                                                      ? std::filesystem::current_path()
                                                      : config.outputPath.parent_path();
    if (!std::filesystem::is_directory(outputDirectory, error))
    {
        return std::unexpected(L"输出目录不存在: " + outputDirectory.wstring());
    }

    std::vector<std::byte> splashImage;
    if (config.enableSplash && !config.splashImagePath.empty())
    {
        auto image = loadSplashImageAsPng(config.splashImagePath);
        if (!image)
        {
            return std::unexpected(image.error());
        }
        splashImage = std::move(image.value());
    }

    log(context, LogLevel::Information, L"开始读取内置启动器...");
    const auto launcher = Attach::readAttachedExe(applicationFilePath);
    if (!launcher)
    {
        return std::unexpected(L"获取当前程序的附加EXE失败: " + launcher.error());
    }

    const auto fail = [&config](std::wstring message) -> std::expected<PackageResult, std::wstring>
    {
        std::error_code ignored;
        std::filesystem::remove(config.outputPath, ignored);
        return std::unexpected(std::move(message));
    };

    log(context, LogLevel::Information, L"开始打包...");
    {
        std::ofstream output(config.outputPath, std::ios::binary | std::ios::trunc);
        if (!output)
        {
            return std::unexpected(L"无法创建输出文件: " + config.outputPath.wstring());
        }
        if (const auto written = writeBytes(output, launcher->data(), launcher->size(), L"写入EXE数据失败"); !written)
        {
            return fail(written.error());
        }
    }
    if (cancelled(context))
    {
        return fail(std::wstring(CancellationError));
    }
    if (const auto modified = ExeParameterEditor::modifyProperties(config.outputPath, config.iconPath,
                                                                   config.showConsole, config.requireAdmin);
        !modified)
    {
        return fail(L"修改EXE失败: " + modified.error());
    }
    if (cancelled(context))
    {
        return fail(std::wstring(CancellationError));
    }

    const std::uintmax_t modifiedExeSize = std::filesystem::file_size(config.outputPath, error);
    if (error)
    {
        return fail(L"无法获取修改后EXE大小: " + config.outputPath.wstring());
    }
    const std::uint64_t exeSize = static_cast<std::uint64_t>(modifiedExeSize);

    std::ofstream output(config.outputPath, std::ios::binary | std::ios::app);
    if (!output)
    {
        return fail(L"无法追加输出文件: " + config.outputPath.wstring());
    }
    const auto failOutput = [&output, &fail](std::wstring message) -> std::expected<PackageResult, std::wstring>
    {
        output.close();
        return fail(std::move(message));
    };
    const auto jarSize = appendJar(output, config.jarPath, context);
    if (!jarSize)
    {
        return failOutput(jarSize.error());
    }
    if (cancelled(context))
    {
        return failOutput(std::wstring(CancellationError));
    }
    if (const auto written = writeBytes(output, splashImage.data(), splashImage.size(), L"写入启动页图片失败");
        !written)
    {
        return failOutput(written.error());
    }

    const auto timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch())
        .count();
    const JarCommon::PackagedExeLayout layout{
        .jarOffset = exeSize,
        .jarSize = *jarSize,
        .splashImageSize = static_cast<std::uint64_t>(splashImage.size()),
        .timestamp = static_cast<std::uint64_t>(timestamp),
    };
    const auto trailer = JarCommon::encodePackagedExeTrailer(layout, packagedParameters(config));
    if (!trailer)
    {
        return failOutput(trailer.error());
    }
    if (const auto written = writeBytes(output, trailer->data(), trailer->size(), L"写入EXE参数失败"); !written)
    {
        return failOutput(written.error());
    }
    output.flush();
    if (!output)
    {
        return failOutput(L"刷新输出文件失败");
    }
    output.close();

    PackageResult result{config.outputPath, {}};
    if (config.enableZip)
    {
        auto zipResult = createZipPackage(config, config.outputPath, context);
        if (zipResult)
        {
            result.outputPath = std::move(zipResult.value());
        }
        else if (zipResult.error() == CancellationError)
        {
            std::filesystem::remove(config.outputPath, error);
            return std::unexpected(std::wstring(CancellationError));
        }
        else
        {
            result.zipError = zipResult.error();
            log(context, LogLevel::Warning, result.zipError);
        }
    }
    if (cancelled(context))
    {
        std::filesystem::remove(result.outputPath, error);
        return std::unexpected(std::wstring(CancellationError));
    }
    return result;
}

std::expected<PackagerCore::PackageConfig, std::wstring>
PackagerCore::extractPackageInfo(const std::filesystem::path& executablePath)
{
    return ExeParameterEditor::readParameters(executablePath);
}
