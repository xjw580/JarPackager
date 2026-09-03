#include "exeparametereditor.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryFile>

#define NOMINMAX
#include <Windows.h>

#include <filesystem>
#include <system_error>
#include <utility>
#include <vector>

#include "jarcommon.h"
#include "modify.h"

namespace
{
    struct ExeProperties
    {
        bool showConsole;
        bool requireAdmin;
    };

    std::expected<ExeProperties, QString> inspectExeProperties(const QString& path)
    {
        PEModifier modifier(path.toStdWString());
        if (const auto loaded = modifier.loadFile(); !loaded)
        {
            return std::unexpected(QString::fromStdWString(loaded.error()));
        }
        const auto subsystem = modifier.getCurrentSubsystem();
        if (!subsystem)
        {
            return std::unexpected(QString::fromStdWString(subsystem.error()));
        }
        const auto executionLevel = modifier.getExecutionLevel();
        if (!executionLevel)
        {
            return std::unexpected(QString::fromStdWString(executionLevel.error()));
        }
        return ExeProperties{
            .showConsole = subsystem.value() == IMAGE_SUBSYSTEM_WINDOWS_CUI,
            .requireAdmin = executionLevel.value() == ExecutionLevel::RequireAdmin,
        };
    }

    JarCommon::PackagedExeParameters packagedExeParametersFromConfig(const PackageConfig& config)
    {
        std::vector<std::wstring> jvmArgs;
        std::vector<std::wstring> programArgs;
        jvmArgs.reserve(config.jvmArgs.size());
        programArgs.reserve(config.programArgs.size());
        for (const QString& argument : config.jvmArgs)
        {
            jvmArgs.push_back(argument.toStdWString());
        }
        for (const QString& argument : config.programArgs)
        {
            programArgs.push_back(argument.toStdWString());
        }
        return {
            .splashShowProgress = config.splashShowProgress,
            .splashShowProgressText = config.splashShowProgressText,
            .launchTime = config.launchTime,
            .javaVersion = static_cast<std::uint32_t>(config.javaVersion),
            .mainClass = config.mainClass.toStdWString(),
            .jvmArgs = std::move(jvmArgs),
            .programArgs = std::move(programArgs),
            .javaPath = config.javaPath.toStdWString(),
            .jarExtractPath = config.jarExtractPath.toStdWString(),
            .splashProgramName = config.splashProgramName.toStdWString(),
            .splashProgramVersion = config.splashProgramVersion.toStdWString(),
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

    PackageConfig packageConfigFromPackagedExe(const JarCommon::PackagedExeInfo& info,
                                               const ExeProperties& properties,
                                               const QString& path)
    {
        const auto& parameters = info.parameters;
        PackageConfig config{};
        config.enableSplash = info.hasSplashImage();
        config.splashShowProgress = parameters.splashShowProgress;
        config.splashShowProgressText = parameters.splashShowProgressText;
        config.launchTime = parameters.launchTime;
        config.javaVersion = parameters.javaVersion;
        config.mainClass = QString::fromStdWString(parameters.mainClass);
        for (const std::wstring& argument : parameters.jvmArgs)
        {
            config.jvmArgs.append(QString::fromStdWString(argument));
        }
        for (const std::wstring& argument : parameters.programArgs)
        {
            config.programArgs.append(QString::fromStdWString(argument));
        }
        config.javaPath = QString::fromStdWString(parameters.javaPath);
        config.jarExtractPath = QString::fromStdWString(parameters.jarExtractPath);
        config.splashProgramName = QString::fromStdWString(parameters.splashProgramName);
        config.splashProgramVersion = QString::fromStdWString(parameters.splashProgramVersion);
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

    QString windowsErrorMessage(const DWORD errorCode)
    {
        return QString::fromLocal8Bit(std::system_category().message(static_cast<int>(errorCode)));
    }
}

std::expected<PackageConfig, QString> ExeParameterEditor::readParameters(const QString& exePath)
{
    const QString normalizedPath = exePath.trimmed();
    if (normalizedPath.isEmpty())
    {
        return std::unexpected("EXE路径不能为空");
    }

    const auto packagedExe = JarCommon::readPackagedExe(std::filesystem::path(normalizedPath.toStdWString()));
    if (!packagedExe)
    {
        return std::unexpected(QString::fromStdWString(packagedExe.error()));
    }
    const auto properties = inspectExeProperties(normalizedPath);
    if (!properties)
    {
        return std::unexpected(properties.error());
    }
    return packageConfigFromPackagedExe(packagedExe.value(), properties.value(), normalizedPath);
}

std::expected<void, QString> ExeParameterEditor::rewriteParameters(const QString& sourcePath,
                                                                   const QString& outputPath,
                                                                   const PackageConfig& config)
{
    const QString normalizedSourcePath = sourcePath.trimmed();
    const QString normalizedOutputPath = outputPath.trimmed();
    if (normalizedSourcePath.isEmpty())
    {
        return std::unexpected("源EXE路径不能为空");
    }
    if (normalizedOutputPath.isEmpty())
    {
        return std::unexpected("输出EXE路径不能为空");
    }
    if (!QFileInfo(normalizedSourcePath).isFile())
    {
        return std::unexpected(QString("源EXE文件不存在: %1").arg(normalizedSourcePath));
    }
    if (config.launchMode == static_cast<int>(JarCommon::LaunchMode::DirectJVM) &&
        (config.mainClass.trimmed().isEmpty() || config.javaVersion == 0))
    {
        return std::unexpected("DirectJVM模式需要填写主类和Java版本");
    }

    const QFileInfo outputInfo(normalizedOutputPath);
    if (!outputInfo.dir().exists())
    {
        return std::unexpected(QString("输出目录不存在: %1").arg(outputInfo.dir().absolutePath()));
    }

    QString temporaryPath;
    {
        QTemporaryFile temporaryFile(outputInfo.dir().filePath("." + outputInfo.fileName() + ".XXXXXX.tmp"));
        temporaryFile.setAutoRemove(false);
        if (!temporaryFile.open())
        {
            return std::unexpected(QString("无法在输出目录创建临时文件: %1").arg(temporaryFile.errorString()));
        }
        temporaryPath = temporaryFile.fileName();
    }

    const auto removeTemporaryFile = [&temporaryPath](const QString& error) -> std::expected<void, QString>
    {
        QFile::remove(temporaryPath);
        return std::unexpected(error);
    };
    const auto parameters = packagedExeParametersFromConfig(config);
    if (const auto rewritten =
            JarCommon::rewritePackagedExeParameters(std::filesystem::path(normalizedSourcePath.toStdWString()),
                                                    std::filesystem::path(temporaryPath.toStdWString()), parameters);
        !rewritten)
    {
        return removeTemporaryFile(QString::fromStdWString(rewritten.error()));
    }
    if (const auto modified = modifyProperties(temporaryPath, config.iconPath, config.showConsole, config.requireAdmin);
        !modified)
    {
        return removeTemporaryFile(modified.error());
    }

    const auto verification = JarCommon::readPackagedExe(std::filesystem::path(temporaryPath.toStdWString()));
    if (!verification)
    {
        return removeTemporaryFile(QString::fromStdWString(verification.error()));
    }
    if (verification->parameters != parameters)
    {
        return removeTemporaryFile("写回后的EXE参数校验不一致");
    }
    const auto verifiedProperties = inspectExeProperties(temporaryPath);
    if (!verifiedProperties)
    {
        return removeTemporaryFile(verifiedProperties.error());
    }
    if (verifiedProperties->showConsole != config.showConsole ||
        verifiedProperties->requireAdmin != config.requireAdmin)
    {
        return removeTemporaryFile("写回后的EXE属性校验不一致");
    }

    if (!MoveFileExW(reinterpret_cast<LPCWSTR>(temporaryPath.utf16()),
                     reinterpret_cast<LPCWSTR>(normalizedOutputPath.utf16()),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        return removeTemporaryFile(QString("替换输出EXE失败: %1").arg(windowsErrorMessage(GetLastError())));
    }
    return {};
}

std::expected<void, QString> ExeParameterEditor::modifyProperties(const QString& exePath,
                                                                  const QString& iconPath,
                                                                  const bool showConsole,
                                                                  const bool requireAdmin)
{
    QFile exeFile(exePath);
    if (!exeFile.open(QIODevice::ReadWrite))
    {
        return std::unexpected(QString("无法打开EXE文件: %1").arg(exeFile.errorString()));
    }
    exeFile.close();

    PEModifier modifier(exePath.toStdWString());
    if (const auto loaded = modifier.loadFile(); !loaded)
    {
        return std::unexpected(QString::fromStdWString(loaded.error()));
    }

    const auto executionLevel = modifier.getExecutionLevel();
    if (!executionLevel)
    {
        return std::unexpected(QString::fromStdWString(executionLevel.error()));
    }
    if (requireAdmin && executionLevel.value() == ExecutionLevel::AsInvoker)
    {
        if (const auto changed = modifier.setExecutionLevel(ExecutionLevel::RequireAdmin); !changed)
        {
            return std::unexpected(QString::fromStdWString(changed.error()));
        }
    }
    else if (!requireAdmin && executionLevel.value() == ExecutionLevel::RequireAdmin)
    {
        if (const auto changed = modifier.setExecutionLevel(ExecutionLevel::AsInvoker); !changed)
        {
            return std::unexpected(QString::fromStdWString(changed.error()));
        }
    }

    if (!iconPath.isEmpty())
    {
        QFile iconFile(iconPath);
        if (!iconFile.open(QIODevice::ReadOnly))
        {
            return std::unexpected(QString("无法打开图标文件: %1").arg(iconFile.errorString()));
        }
        iconFile.close();
        if (const auto updated = modifier.setIcon(iconPath.toStdWString().c_str()); !updated)
        {
            return std::unexpected(QString("无法更新图标: %1").arg(QString::fromStdWString(updated.error())));
        }
    }

    const WORD subsystem = showConsole ? IMAGE_SUBSYSTEM_WINDOWS_CUI : IMAGE_SUBSYSTEM_WINDOWS_GUI;
    if (const auto changed = modifier.setSubsystem(subsystem); !changed)
    {
        return std::unexpected(QString::fromStdWString(changed.error()));
    }
    return {};
}
