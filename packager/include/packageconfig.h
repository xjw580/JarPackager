#pragma once

#include <QtCore/QJsonObject>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include "nativepackageconfig.h"

class PackageConfig
{
public:
    QString jarPath{};
    QString outputPath{};
    QStringList jvmArgs{};
    QStringList programArgs{};
    QString javaPath{};
    QString jarExtractPath{};
    int launchMode = 0;
    qint64 javaVersion = 0;
    QString mainClass{};
    bool enableSplash = false;
    QString splashImagePath{};
    bool splashShowProgress = false;
    bool splashShowProgressText = false;
    int launchTime = 0;
    QString splashProgramName{};
    QString splashProgramVersion{};
    QString iconPath{};
    bool showConsole = false;
    bool requireAdmin = false;
    QString externalExePath{};
    bool enableZip = false;
    QStringList zipPaths{};
    float titlePosX = 50.0F;
    float titlePosY = 33.0F;
    float versionPosX = 50.0F;
    float versionPosY = 45.0F;
    float statusPosX = 5.0F;
    float statusPosY = 85.0F;
    float titleFontSizePercent = 15.0F;
    float versionFontSizePercent = 9.0F;
    float statusFontSizePercent = 5.5F;

    [[nodiscard]] QJsonObject toJson() const;

    void fromJson(const QJsonObject& object);

    [[nodiscard]] PackagerCore::PackageConfig toNative() const;

    [[nodiscard]] static PackageConfig fromNative(const PackagerCore::PackageConfig& config);
};
