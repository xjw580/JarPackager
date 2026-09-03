#include "packageconfig.h"

#include <QtCore/QJsonArray>

QJsonObject PackageConfig::toJson() const
{
    QJsonObject obj;
    obj["jarPath"] = jarPath;
    obj["outputPath"] = outputPath;
    obj["jvmArgs"] = QJsonArray::fromStringList(jvmArgs);
    obj["programArgs"] = QJsonArray::fromStringList(programArgs);
    obj["javaPath"] = javaPath;
    obj["jarExtractPath"] = jarExtractPath;
    obj["launchMode"] = launchMode;
    obj["javaVersion"] = QString::number(javaVersion);
    obj["mainClass"] = mainClass;
    obj["enableSplash"] = enableSplash;
    obj["splashImagePath"] = splashImagePath;
    obj["splashShowProgress"] = splashShowProgress;
    obj["splashShowProgressText"] = splashShowProgressText;
    obj["launchTime"] = QString::number(launchTime);
    obj["splashProgramName"] = splashProgramName;
    obj["splashProgramVersion"] = splashProgramVersion;
    obj["iconPath"] = iconPath;
    obj["showConsole"] = showConsole;
    obj["requireAdmin"] = requireAdmin;
    obj["externalExePath"] = externalExePath;
    obj["enableZip"] = enableZip;
    obj["zipPaths"] = QJsonArray::fromStringList(zipPaths);
    obj["titlePosX"] = static_cast<double>(titlePosX);
    obj["titlePosY"] = static_cast<double>(titlePosY);
    obj["versionPosX"] = static_cast<double>(versionPosX);
    obj["versionPosY"] = static_cast<double>(versionPosY);
    obj["statusPosX"] = static_cast<double>(statusPosX);
    obj["statusPosY"] = static_cast<double>(statusPosY);
    obj["titleFontSizePercent"] = static_cast<double>(titleFontSizePercent);
    obj["versionFontSizePercent"] = static_cast<double>(versionFontSizePercent);
    obj["statusFontSizePercent"] = static_cast<double>(statusFontSizePercent);
    return obj;
}

void PackageConfig::fromJson(const QJsonObject& obj)
{
    jarPath = obj.value("jarPath").toString();
    outputPath = obj.value("outputPath").toString();
    jvmArgs.clear();
    for (const auto& value : obj.value("jvmArgs").toArray())
    {
        jvmArgs.append(value.toString());
    }
    programArgs.clear();
    for (const auto& value : obj.value("programArgs").toArray())
    {
        programArgs.append(value.toString());
    }
    javaPath = obj.value("javaPath").toString();
    jarExtractPath = obj.value("jarExtractPath").toString();
    launchMode = obj.value("launchMode").toInt(0);
    javaVersion = obj.value("javaVersion").toString().toLongLong();
    mainClass = obj.value("mainClass").toString();
    enableSplash = obj.value("enableSplash").toBool(false);
    splashImagePath = obj.value("splashImagePath").toString();
    splashShowProgress = obj.value("splashShowProgress").toBool(false);
    splashShowProgressText = obj.value("splashShowProgressText").toBool(false);
    launchTime = obj.value("launchTime").toString().toInt();
    splashProgramName = obj.value("splashProgramName").toString();
    splashProgramVersion = obj.value("splashProgramVersion").toString();
    iconPath = obj.value("iconPath").toString();
    showConsole = obj.value("showConsole").toBool(false);
    requireAdmin = obj.value("requireAdmin").toBool(false);
    externalExePath = obj.value("externalExePath").toString();
    enableZip = obj.value("enableZip").toBool(false);
    zipPaths.clear();
    for (const auto& value : obj.value("zipPaths").toArray())
    {
        zipPaths.append(value.toString());
    }
    titlePosX = static_cast<float>(obj.value("titlePosX").toDouble(50.0));
    titlePosY = static_cast<float>(obj.value("titlePosY").toDouble(33.0));
    versionPosX = static_cast<float>(obj.value("versionPosX").toDouble(50.0));
    versionPosY = static_cast<float>(obj.value("versionPosY").toDouble(45.0));
    statusPosX = static_cast<float>(obj.value("statusPosX").toDouble(5.0));
    statusPosY = static_cast<float>(obj.value("statusPosY").toDouble(85.0));
    titleFontSizePercent = static_cast<float>(obj.value("titleFontSizePercent").toDouble(15.0));
    versionFontSizePercent = static_cast<float>(obj.value("versionFontSizePercent").toDouble(9.0));
    statusFontSizePercent = static_cast<float>(obj.value("statusFontSizePercent").toDouble(5.5));
}
