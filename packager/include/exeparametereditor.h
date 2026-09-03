#pragma once

#include <QtCore/QString>

#include <expected>

#include "packageconfig.h"

class ExeParameterEditor final
{
public:
    ExeParameterEditor() = delete;

    [[nodiscard]] static std::expected<PackageConfig, QString> readParameters(const QString& exePath);

    [[nodiscard]] static std::expected<void, QString> rewriteParameters(const QString& sourcePath,
                                                                        const QString& outputPath,
                                                                        const PackageConfig& config);

    [[nodiscard]] static std::expected<void, QString> modifyProperties(const QString& exePath,
                                                                       const QString& iconPath,
                                                                       bool showConsole,
                                                                       bool requireAdmin);
};
