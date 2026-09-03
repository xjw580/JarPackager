#pragma once

#include <QtCore/QJsonObject>
#include <QtCore/QString>
#include <QtCore/QStringList>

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
    float titlePosX = 50.0f;
    float titlePosY = 33.0f;
    float versionPosX = 50.0f;
    float versionPosY = 45.0f;
    float statusPosX = 5.0f;
    float statusPosY = 85.0f;
    float titleFontSizePercent = 15.0f;
    float versionFontSizePercent = 9.0f;
    float statusFontSizePercent = 5.5f;

    [[nodiscard]] QJsonObject toJson() const;

    void fromJson(const QJsonObject& obj);
};
