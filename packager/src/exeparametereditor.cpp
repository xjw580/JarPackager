#include "exeparametereditor.h"

#define NOMINMAX
#include <Windows.h>

#include <atomic>
#include <cwctype>
#include <limits>
#include <system_error>

#include "jarcommon.h"
#include "modify.h"

namespace
{
    struct ExeProperties
    {
        bool showConsole;
        bool requireAdmin;
    };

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

    std::wstring windowsErrorMessage(const DWORD errorCode)
    {
        wchar_t* buffer = nullptr;
        const DWORD size = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                          FORMAT_MESSAGE_IGNORE_INSERTS,
                                          nullptr, errorCode, 0, reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);
        if (size == 0 || buffer == nullptr)
        {
            return L"Windows错误码 " + std::to_wstring(errorCode);
        }
        std::wstring message(buffer, size);
        LocalFree(buffer);
        while (!message.empty() && (message.back() == L'\r' || message.back() == L'\n'))
        {
            message.pop_back();
        }
        return message;
    }

    std::expected<ExeProperties, std::wstring> inspectExeProperties(const std::filesystem::path& path)
    {
        PEModifier modifier(path.wstring());
        if (const auto loaded = modifier.loadFile(); !loaded)
        {
            return std::unexpected(loaded.error());
        }
        const auto subsystem = modifier.getCurrentSubsystem();
        if (!subsystem)
        {
            return std::unexpected(subsystem.error());
        }
        const auto executionLevel = modifier.getExecutionLevel();
        if (!executionLevel)
        {
            return std::unexpected(executionLevel.error());
        }
        return ExeProperties{
            .showConsole = subsystem.value() == IMAGE_SUBSYSTEM_WINDOWS_CUI,
            .requireAdmin = executionLevel.value() == ExecutionLevel::RequireAdmin,
        };
    }

    JarCommon::PackagedExeParameters packagedExeParametersFromConfig(const PackagerCore::PackageConfig& config)
    {
        return {
            .splashShowProgress = config.splashShowProgress,
            .splashShowProgressText = config.splashShowProgressText,
            .launchTime = config.launchTime,
            .javaVersion = static_cast<std::uint32_t>(config.javaVersion),
            .mainClass = config.mainClass,
            .jvmArgs = config.jvmArgs,
            .programArgs = config.programArgs,
            .javaPath = config.javaPath,
            .jarExtractPath = config.jarExtractPath,
            .splashProgramName = config.splashProgramName,
            .splashProgramVersion = config.splashProgramVersion,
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

    PackagerCore::PackageConfig packageConfigFromPackagedExe(const JarCommon::PackagedExeInfo& info,
                                                             const ExeProperties properties,
                                                             const std::filesystem::path& path)
    {
        const auto& parameters = info.parameters;
        PackagerCore::PackageConfig config;
        config.enableSplash = info.hasSplashImage();
        config.splashShowProgress = parameters.splashShowProgress;
        config.splashShowProgressText = parameters.splashShowProgressText;
        config.launchTime = parameters.launchTime;
        config.javaVersion = parameters.javaVersion;
        config.mainClass = parameters.mainClass;
        config.jvmArgs = parameters.jvmArgs;
        config.programArgs = parameters.programArgs;
        config.javaPath = parameters.javaPath;
        config.jarExtractPath = parameters.jarExtractPath;
        config.splashProgramName = parameters.splashProgramName;
        config.splashProgramVersion = parameters.splashProgramVersion;
        config.launchMode = static_cast<int>(parameters.launchMode);
        config.titlePosX = parameters.titlePosX;
        config.titlePosY = parameters.titlePosY;
        config.versionPosX = parameters.versionPosX;
        config.versionPosY = parameters.versionPosY;
        config.statusPosX = parameters.statusPosX;
        config.statusPosY = parameters.statusPosY;
        config.titleFontSizePercent = parameters.titleFontSizePercent;
        config.versionFontSizePercent = parameters.versionFontSizePercent;
        config.statusFontSizePercent = parameters.statusFontSizePercent;
        config.showConsole = properties.showConsole;
        config.requireAdmin = properties.requireAdmin;
        config.externalExePath = path;
        return config;
    }

    std::expected<std::filesystem::path, std::wstring> createTemporaryFile(const std::filesystem::path& outputPath)
    {
        static std::atomic_uint64_t sequence{};
        const std::filesystem::path directory = outputPath.parent_path().empty()
                                                    ? std::filesystem::current_path()
                                                    : outputPath.parent_path();
        for (unsigned int attempt = 0; attempt < 100; ++attempt)
        {
            const std::wstring name = L"." + outputPath.filename().wstring() + L"." +
                std::to_wstring(GetCurrentProcessId()) + L"." +
                std::to_wstring(sequence.fetch_add(1, std::memory_order_relaxed)) + L".tmp";
            const std::filesystem::path path = directory / name;
            const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                            FILE_ATTRIBUTE_TEMPORARY, nullptr);
            if (file != INVALID_HANDLE_VALUE)
            {
                CloseHandle(file);
                return path;
            }
            const DWORD error = GetLastError();
            if (error != ERROR_FILE_EXISTS && error != ERROR_ALREADY_EXISTS)
            {
                return std::unexpected(L"无法在输出目录创建临时文件: " + windowsErrorMessage(error));
            }
        }
        return std::unexpected(L"无法在输出目录创建唯一临时文件");
    }
}

std::expected<PackagerCore::PackageConfig, std::wstring>
PackagerCore::ExeParameterEditor::readParameters(const std::filesystem::path& exePath)
{
    if (trim(exePath.wstring()).empty())
    {
        return std::unexpected(L"EXE路径不能为空");
    }
    const auto packagedExe = JarCommon::readPackagedExe(exePath);
    if (!packagedExe)
    {
        return std::unexpected(packagedExe.error());
    }
    const auto properties = inspectExeProperties(exePath);
    if (!properties)
    {
        return std::unexpected(properties.error());
    }
    return packageConfigFromPackagedExe(packagedExe.value(), properties.value(), exePath);
}

std::expected<void, std::wstring>
PackagerCore::ExeParameterEditor::rewriteParameters(const std::filesystem::path& sourcePath,
                                                    const std::filesystem::path& outputPath,
                                                    const PackageConfig& config)
{
    if (trim(sourcePath.wstring()).empty())
    {
        return std::unexpected(L"源EXE路径不能为空");
    }
    if (trim(outputPath.wstring()).empty())
    {
        return std::unexpected(L"输出EXE路径不能为空");
    }
    std::error_code error;
    if (!std::filesystem::is_regular_file(sourcePath, error))
    {
        return std::unexpected(L"源EXE文件不存在: " + sourcePath.wstring());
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

    const std::filesystem::path outputDirectory = outputPath.parent_path().empty()
                                                      ? std::filesystem::current_path()
                                                      : outputPath.parent_path();
    if (!std::filesystem::is_directory(outputDirectory, error))
    {
        return std::unexpected(L"输出目录不存在: " + outputDirectory.wstring());
    }

    auto temporaryPathResult = createTemporaryFile(outputPath);
    if (!temporaryPathResult)
    {
        return std::unexpected(temporaryPathResult.error());
    }
    const std::filesystem::path temporaryPath = std::move(temporaryPathResult.value());
    const auto fail = [&temporaryPath](std::wstring message) -> std::expected<void, std::wstring>
    {
        std::error_code ignored;
        std::filesystem::remove(temporaryPath, ignored);
        return std::unexpected(std::move(message));
    };

    const auto parameters = packagedExeParametersFromConfig(config);
    if (const auto rewritten = JarCommon::rewritePackagedExeParameters(sourcePath, temporaryPath, parameters);
        !rewritten)
    {
        return fail(rewritten.error());
    }
    if (const auto modified = modifyProperties(temporaryPath, config.iconPath, config.showConsole, config.requireAdmin);
        !modified)
    {
        return fail(modified.error());
    }

    const auto verification = JarCommon::readPackagedExe(temporaryPath);
    if (!verification)
    {
        return fail(verification.error());
    }
    if (verification->parameters != parameters)
    {
        return fail(L"写回后的EXE参数校验不一致");
    }
    const auto verifiedProperties = inspectExeProperties(temporaryPath);
    if (!verifiedProperties)
    {
        return fail(verifiedProperties.error());
    }
    if (verifiedProperties->showConsole != config.showConsole ||
        verifiedProperties->requireAdmin != config.requireAdmin)
    {
        return fail(L"写回后的EXE属性校验不一致");
    }

    if (!MoveFileExW(temporaryPath.c_str(), outputPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        return fail(L"替换输出EXE失败: " + windowsErrorMessage(GetLastError()));
    }
    return {};
}

std::expected<void, std::wstring>
PackagerCore::ExeParameterEditor::modifyProperties(const std::filesystem::path& exePath,
                                                   const std::filesystem::path& iconPath,
                                                   const bool showConsole,
                                                   const bool requireAdmin)
{
    const HANDLE file = CreateFileW(exePath.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        return std::unexpected(L"无法打开EXE文件: " + windowsErrorMessage(GetLastError()));
    }
    CloseHandle(file);

    PEModifier modifier(exePath.wstring());
    if (const auto loaded = modifier.loadFile(); !loaded)
    {
        return std::unexpected(loaded.error());
    }
    const auto executionLevel = modifier.getExecutionLevel();
    if (!executionLevel)
    {
        return std::unexpected(executionLevel.error());
    }
    if (requireAdmin && executionLevel.value() == ExecutionLevel::AsInvoker)
    {
        if (const auto changed = modifier.setExecutionLevel(ExecutionLevel::RequireAdmin); !changed)
        {
            return std::unexpected(changed.error());
        }
    }
    else if (!requireAdmin && executionLevel.value() == ExecutionLevel::RequireAdmin)
    {
        if (const auto changed = modifier.setExecutionLevel(ExecutionLevel::AsInvoker); !changed)
        {
            return std::unexpected(changed.error());
        }
    }

    if (!iconPath.empty())
    {
        std::error_code error;
        if (!std::filesystem::is_regular_file(iconPath, error))
        {
            return std::unexpected(L"无法打开图标文件: " + iconPath.wstring());
        }
        if (const auto updated = modifier.setIcon(iconPath.c_str()); !updated)
        {
            return std::unexpected(L"无法更新图标: " + updated.error());
        }
    }

    const WORD subsystem = showConsole ? IMAGE_SUBSYSTEM_WINDOWS_CUI : IMAGE_SUBSYSTEM_WINDOWS_GUI;
    if (const auto changed = modifier.setSubsystem(subsystem); !changed)
    {
        return std::unexpected(changed.error());
    }
    return {};
}
