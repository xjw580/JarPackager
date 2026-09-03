#include "packageconfig.h"

#include <QtCore/QJsonArray>

QJsonObject PackageConfig::toJson() const
{
    QJsonObject object;
    object["jarPath"] = jarPath;
    object["outputPath"] = outputPath;
    object["jvmArgs"] = QJsonArray::fromStringList(jvmArgs);
    object["programArgs"] = QJsonArray::fromStringList(programArgs);
    object["javaPath"] = javaPath;
    object["jarExtractPath"] = jarExtractPath;
    object["launchMode"] = launchMode;
    object["javaVersion"] = QString::number(javaVersion);
    object["mainClass"] = mainClass;
    object["enableSplash"] = enableSplash;
    object["splashImagePath"] = splashImagePath;
    object["splashShowProgress"] = splashShowProgress;
    object["splashShowProgressText"] = splashShowProgressText;
    object["launchTime"] = QString::number(launchTime);
    object["splashProgramName"] = splashProgramName;
    object["splashProgramVersion"] = splashProgramVersion;
    object["iconPath"] = iconPath;
    object["showConsole"] = showConsole;
    object["requireAdmin"] = requireAdmin;
    object["externalExePath"] = externalExePath;
    object["enableZip"] = enableZip;
    object["zipPaths"] = QJsonArray::fromStringList(zipPaths);
    object["titlePosX"] = static_cast<double>(titlePosX);
    object["titlePosY"] = static_cast<double>(titlePosY);
    object["versionPosX"] = static_cast<double>(versionPosX);
    object["versionPosY"] = static_cast<double>(versionPosY);
    object["statusPosX"] = static_cast<double>(statusPosX);
    object["statusPosY"] = static_cast<double>(statusPosY);
    object["titleFontSizePercent"] = static_cast<double>(titleFontSizePercent);
    object["versionFontSizePercent"] = static_cast<double>(versionFontSizePercent);
    object["statusFontSizePercent"] = static_cast<double>(statusFontSizePercent);
    return object;
}

void PackageConfig::fromJson(const QJsonObject& object)
{
    jarPath = object.value("jarPath").toString();
    outputPath = object.value("outputPath").toString();
    jvmArgs.clear();
    for (const auto& value : object.value("jvmArgs").toArray())
    {
        jvmArgs.append(value.toString());
    }
    programArgs.clear();
    for (const auto& value : object.value("programArgs").toArray())
    {
        programArgs.append(value.toString());
    }
    javaPath = object.value("javaPath").toString();
    jarExtractPath = object.value("jarExtractPath").toString();
    launchMode = object.value("launchMode").toInt(0);
    javaVersion = object.value("javaVersion").toString().toLongLong();
    mainClass = object.value("mainClass").toString();
    enableSplash = object.value("enableSplash").toBool(false);
    splashImagePath = object.value("splashImagePath").toString();
    splashShowProgress = object.value("splashShowProgress").toBool(false);
    splashShowProgressText = object.value("splashShowProgressText").toBool(false);
    launchTime = object.value("launchTime").toString().toInt();
    splashProgramName = object.value("splashProgramName").toString();
    splashProgramVersion = object.value("splashProgramVersion").toString();
    iconPath = object.value("iconPath").toString();
    showConsole = object.value("showConsole").toBool(false);
    requireAdmin = object.value("requireAdmin").toBool(false);
    externalExePath = object.value("externalExePath").toString();
    enableZip = object.value("enableZip").toBool(false);
    zipPaths.clear();
    for (const auto& value : object.value("zipPaths").toArray())
    {
        zipPaths.append(value.toString());
    }
    titlePosX = static_cast<float>(object.value("titlePosX").toDouble(50.0));
    titlePosY = static_cast<float>(object.value("titlePosY").toDouble(33.0));
    versionPosX = static_cast<float>(object.value("versionPosX").toDouble(50.0));
    versionPosY = static_cast<float>(object.value("versionPosY").toDouble(45.0));
    statusPosX = static_cast<float>(object.value("statusPosX").toDouble(5.0));
    statusPosY = static_cast<float>(object.value("statusPosY").toDouble(85.0));
    titleFontSizePercent = static_cast<float>(object.value("titleFontSizePercent").toDouble(15.0));
    versionFontSizePercent = static_cast<float>(object.value("versionFontSizePercent").toDouble(9.0));
    statusFontSizePercent = static_cast<float>(object.value("statusFontSizePercent").toDouble(5.5));
}

PackagerCore::PackageConfig PackageConfig::toNative() const
{
    PackagerCore::PackageConfig config;
    config.jarPath = jarPath.toStdWString();
    config.outputPath = outputPath.toStdWString();
    config.jvmArgs.reserve(jvmArgs.size());
    config.programArgs.reserve(programArgs.size());
    for (const QString& value : jvmArgs)
    {
        config.jvmArgs.push_back(value.toStdWString());
    }
    for (const QString& value : programArgs)
    {
        config.programArgs.push_back(value.toStdWString());
    }
    config.javaPath = javaPath.toStdWString();
    config.jarExtractPath = jarExtractPath.toStdWString();
    config.launchMode = launchMode;
    config.javaVersion = static_cast<std::uint64_t>(javaVersion);
    config.mainClass = mainClass.toStdWString();
    config.enableSplash = enableSplash;
    config.splashImagePath = splashImagePath.toStdWString();
    config.splashShowProgress = splashShowProgress;
    config.splashShowProgressText = splashShowProgressText;
    config.launchTime = launchTime;
    config.splashProgramName = splashProgramName.toStdWString();
    config.splashProgramVersion = splashProgramVersion.toStdWString();
    config.iconPath = iconPath.toStdWString();
    config.showConsole = showConsole;
    config.requireAdmin = requireAdmin;
    config.externalExePath = externalExePath.toStdWString();
    config.enableZip = enableZip;
    config.zipPaths.reserve(zipPaths.size());
    for (const QString& value : zipPaths)
    {
        config.zipPaths.emplace_back(value.toStdWString());
    }
    config.titlePosX = titlePosX;
    config.titlePosY = titlePosY;
    config.versionPosX = versionPosX;
    config.versionPosY = versionPosY;
    config.statusPosX = statusPosX;
    config.statusPosY = statusPosY;
    config.titleFontSizePercent = titleFontSizePercent;
    config.versionFontSizePercent = versionFontSizePercent;
    config.statusFontSizePercent = statusFontSizePercent;
    return config;
}

PackageConfig PackageConfig::fromNative(const PackagerCore::PackageConfig& config)
{
    PackageConfig result;
    result.jarPath = QString::fromStdWString(config.jarPath.wstring());
    result.outputPath = QString::fromStdWString(config.outputPath.wstring());
    for (const std::wstring& value : config.jvmArgs)
    {
        result.jvmArgs.append(QString::fromStdWString(value));
    }
    for (const std::wstring& value : config.programArgs)
    {
        result.programArgs.append(QString::fromStdWString(value));
    }
    result.javaPath = QString::fromStdWString(config.javaPath);
    result.jarExtractPath = QString::fromStdWString(config.jarExtractPath);
    result.launchMode = config.launchMode;
    result.javaVersion = static_cast<qint64>(config.javaVersion);
    result.mainClass = QString::fromStdWString(config.mainClass);
    result.enableSplash = config.enableSplash;
    result.splashImagePath = QString::fromStdWString(config.splashImagePath.wstring());
    result.splashShowProgress = config.splashShowProgress;
    result.splashShowProgressText = config.splashShowProgressText;
    result.launchTime = config.launchTime;
    result.splashProgramName = QString::fromStdWString(config.splashProgramName);
    result.splashProgramVersion = QString::fromStdWString(config.splashProgramVersion);
    result.iconPath = QString::fromStdWString(config.iconPath.wstring());
    result.showConsole = config.showConsole;
    result.requireAdmin = config.requireAdmin;
    result.externalExePath = QString::fromStdWString(config.externalExePath.wstring());
    result.enableZip = config.enableZip;
    for (const std::filesystem::path& value : config.zipPaths)
    {
        result.zipPaths.append(QString::fromStdWString(value.wstring()));
    }
    result.titlePosX = config.titlePosX;
    result.titlePosY = config.titlePosY;
    result.versionPosX = config.versionPosX;
    result.versionPosY = config.versionPosY;
    result.statusPosX = config.statusPosX;
    result.statusPosY = config.statusPosY;
    result.titleFontSizePercent = config.titleFontSizePercent;
    result.versionFontSizePercent = config.versionFontSizePercent;
    result.statusFontSizePercent = config.statusFontSizePercent;
    return result;
}
