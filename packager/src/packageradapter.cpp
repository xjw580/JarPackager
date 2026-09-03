#include "jarpackager.h"

#include <QtCore/QDebug>

#include "packagercore.h"

namespace
{
    PackagerCore::OperationContext operationContext(const std::stop_token stopToken)
    {
        return {
            .stopToken = stopToken,
            .log = [](const PackagerCore::LogLevel level, const std::wstring_view message)
            {
                const QString text = QString::fromStdWString(std::wstring(message));
                if (level == PackagerCore::LogLevel::Warning)
                {
                    qWarning().noquote() << text;
                }
                else
                {
                    qInfo().noquote() << text;
                }
            },
        };
    }

    std::expected<Packager::PackageResult, QString>
    qtResult(std::expected<PackagerCore::PackageResult, std::wstring> result)
    {
        if (!result)
        {
            return std::unexpected(QString::fromStdWString(result.error()));
        }
        return Packager::PackageResult{
            .outputPath = QString::fromStdWString(result->outputPath.wstring()),
            .zipError = QString::fromStdWString(result->zipError),
        };
    }
}

std::expected<Packager::PackageResult, QString>
Packager::packageFromConfigFile(const QString& configPath, const QString& applicationFilePath,
                                const std::stop_token stopToken)
{
    return qtResult(PackagerCore::packageFromConfigFile(configPath.toStdWString(), applicationFilePath.toStdWString(),
                                                        operationContext(stopToken)));
}

std::expected<Packager::PackageResult, QString>
Packager::packageFromConfig(const PackageConfig& config, const QString& applicationFilePath,
                            const std::stop_token stopToken)
{
    return qtResult(PackagerCore::packageFromConfig(config.toNative(), applicationFilePath.toStdWString(),
                                                    operationContext(stopToken)));
}

std::expected<bool, QString> Packager::extractJarInfo(const QString& executablePath, PackageConfig& packageInfo)
{
    const auto result = PackagerCore::extractPackageInfo(executablePath.toStdWString());
    if (!result)
    {
        return std::unexpected(QString::fromStdWString(result.error()));
    }
    packageInfo = PackageConfig::fromNative(*result);
    return true;
}
