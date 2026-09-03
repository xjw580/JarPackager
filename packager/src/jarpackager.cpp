/**************************************************************************

Author:肖嘉威

Version:1.0.0

Date:2025/9/13 9:51

Description:

**************************************************************************/

#include "jarpackager.h"

#define NOMINMAX
#include <QBuffer>
#include <QDir>
#include <QEvent>
#include <QImageReader>
#include <QJsonArray>
#include <QListWidget>
#include <QMessageBox>
#include <QProcess>
#include <QProgressDialog>
#include <QSignalBlocker>
#include <QTemporaryFile>
#include <QtCore/QDateTime>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QLoggingCategory>
#include <QtCore/QMutex>
#include <QtCore/QStandardPaths>
#include <QtCore/QThread>
#include <QtGui/QCloseEvent>
#include <ShlObj.h>
#include <Windows.h>
#include <attach.h>
#include <modify.h>

#include "jarcommon.h"
#include "ui_jarpackager.h"

import std;

// 静态实例指针初始化
JarPackagerWindow *JarPackagerWindow::instance = nullptr;
static QMutex logMutex;
static bool loggingEnabled = false;

namespace {
    struct ExeProperties {
        bool showConsole;
        bool requireAdmin;
    };

    std::expected<ExeProperties, QString> inspectExeProperties(const QString &path) {
        PEModifier modifier(path.toStdWString());
        if (const auto loaded = modifier.loadFile(); !loaded) {
            return std::unexpected(QString::fromStdWString(loaded.error()));
        }
        const auto subsystem = modifier.getCurrentSubsystem();
        if (!subsystem) {
            return std::unexpected(QString::fromStdWString(subsystem.error()));
        }
        const auto executionLevel = modifier.getExecutionLevel();
        if (!executionLevel) {
            return std::unexpected(QString::fromStdWString(executionLevel.error()));
        }
        return ExeProperties{
            .showConsole = subsystem.value() == IMAGE_SUBSYSTEM_WINDOWS_CUI,
            .requireAdmin = executionLevel.value() == ExecutionLevel::RequireAdmin,
        };
    }

    JarCommon::PackagedExeParameters packagedExeParametersFromConfig(const PackageConfig &config) {
        std::vector<std::wstring> jvmArgs;
        std::vector<std::wstring> programArgs;
        jvmArgs.reserve(config.jvmArgs.size());
        programArgs.reserve(config.programArgs.size());
        for (const QString &argument : config.jvmArgs) {
            jvmArgs.push_back(argument.toStdWString());
        }
        for (const QString &argument : config.programArgs) {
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

    PackageConfig packageConfigFromPackagedExe(const JarCommon::PackagedExeInfo &info, const ExeProperties &properties,
                                               const QString &path) {
        const auto &parameters = info.parameters;
        PackageConfig config{};
        config.enableSplash = info.hasSplashImage();
        config.splashShowProgress = parameters.splashShowProgress;
        config.splashShowProgressText = parameters.splashShowProgressText;
        config.launchTime = parameters.launchTime;
        config.javaVersion = parameters.javaVersion;
        config.mainClass = QString::fromStdWString(parameters.mainClass);
        for (const std::wstring &argument : parameters.jvmArgs) {
            config.jvmArgs.append(QString::fromStdWString(argument));
        }
        for (const std::wstring &argument : parameters.programArgs) {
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

    QString windowsErrorMessage(const DWORD errorCode) {
        return QString::fromLocal8Bit(std::system_category().message(static_cast<int>(errorCode)));
    }

    std::expected<PackageConfig, QString> loadPackageConfigFile(const QString &configPath) {
        QFile file(configPath);
        if (!file.open(QIODevice::ReadOnly)) {
            return std::unexpected(QString("无法打开打包配置文件: %1").arg(file.errorString()));
        }

        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
        file.close();

        if (parseError.error != QJsonParseError::NoError) {
            return std::unexpected(QString("解析打包配置文件失败: %1").arg(parseError.errorString()));
        }
        if (!doc.isObject()) {
            return std::unexpected("打包配置文件根节点必须是 JSON 对象");
        }

        PackageConfig config{};
        config.fromJson(doc.object());
        return config;
    }

    std::expected<QString, QString> createZipPackage(const Packager::Config &config, const QStringList &zipPaths,
                                                     const std::stop_token stopToken) {
        if (stopToken.stop_requested()) {
            return std::unexpected(Packager::CancellationError);
        }

        const QFileInfo exeInfo(config.outputPath);
        const QString zipPath = exeInfo.absolutePath() + "/" + exeInfo.completeBaseName() + ".zip";
        const QString jarDir = QFileInfo(config.jarPath).absolutePath();

        qInfo() << "开始创建压缩包: " << zipPath;

        QStringList filesToZip;
        filesToZip.append(config.outputPath);

        for (const QString &path : zipPaths) {
            QString absolutePath;
            if (QDir::isAbsolutePath(path)) {
                absolutePath = path;
            } else {
                absolutePath = QDir(jarDir).absoluteFilePath(path);
                if (!QFileInfo::exists(absolutePath)) {
                    absolutePath = QDir(exeInfo.absolutePath()).absoluteFilePath(path);
                }
            }

            if (QFileInfo::exists(absolutePath)) {
                filesToZip.append(absolutePath);
                qInfo() << "添加到压缩包: " << absolutePath;
            } else {
                qWarning() << "路径不存在，跳过: " << path << " (已尝试JAR目录和输出目录)";
            }
        }

        if (QFile::exists(zipPath)) {
            QFile::remove(zipPath);
        }

        QStringList pathsEscaped;
        for (const QString &path : filesToZip) {
            QString escaped = path;
            escaped.replace("'", "''");
            pathsEscaped.append("'" + escaped + "'");
        }

        QString zipPathEscaped = zipPath;
        zipPathEscaped.replace("'", "''");
        const QString psCommand = QString("Compress-Archive -Path %1 -DestinationPath '%2' -Force")
                                      .arg(pathsEscaped.join(","), zipPathEscaped);

        QProcess psProcess;
        psProcess.start("powershell", QStringList() << "-NoProfile" << "-Command" << psCommand);
        if (!psProcess.waitForStarted()) {
            return std::unexpected(QString("无法启动压缩进程: %1").arg(psProcess.errorString()));
        }
        while (!psProcess.waitForFinished(100)) {
            if (stopToken.stop_requested()) {
                psProcess.kill();
                psProcess.waitForFinished();
                QFile::remove(zipPath);
                return std::unexpected(Packager::CancellationError);
            }
        }

        if (psProcess.exitCode() != 0) {
            return std::unexpected(
                QString("创建压缩包失败: %1").arg(QString::fromLocal8Bit(psProcess.readAllStandardError())));
        }

        qInfo() << "压缩包创建成功: " << zipPath;
        QFile::remove(config.outputPath);
        qInfo() << "已删除临时exe文件: " << config.outputPath;
        return zipPath;
    }
} // namespace

QJsonObject PackageConfig::toJson() const {
    QJsonObject obj;
    obj["jarPath"] = jarPath;
    obj["outputPath"] = outputPath;
    obj["jvmArgs"] = QJsonArray::fromStringList(jvmArgs);
    obj["programArgs"] = QJsonArray::fromStringList(programArgs);
    obj["javaPath"] = javaPath;
    obj["jarExtractPath"] = jarExtractPath;
    obj["launchMode"] = launchMode;
    obj["javaVersion"] = QString::number(javaVersion); // 防止 JS 数字溢出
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
    // 文本位置百分比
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

void PackageConfig::fromJson(const QJsonObject &obj) {
    jarPath = obj.value("jarPath").toString();
    outputPath = obj.value("outputPath").toString();
    QJsonArray jvmArray = obj["jvmArgs"].toArray();
    jvmArgs.clear();
    for (const auto &value : jvmArray) {
        jvmArgs.append(value.toString());
    }
    QJsonArray progArray = obj["programArgs"].toArray();
    programArgs.clear();
    for (const auto &value : progArray) {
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
    QJsonArray zipArray = obj["zipPaths"].toArray();
    zipPaths.clear();
    for (const auto &value : zipArray) {
        zipPaths.append(value.toString());
    }
    // 文本位置百分比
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

QJsonObject SoftConfig::toJson() const {
    QJsonObject obj;
    obj["lastSoftConfigPath"] = lastSoftConfigPath;
    obj["windowX"] = windowX;
    obj["windowY"] = windowY;
    obj["windowWidth"] = windowWidth;
    obj["windowHeight"] = windowHeight;
    obj["lastTabIndex"] = lastTabIndex;
    return obj;
}

void SoftConfig::fromJson(const QJsonObject &obj) {
    lastSoftConfigPath = obj["lastSoftConfigPath"].toString();
    windowX = obj["windowX"].toInt(-1);
    windowY = obj["windowY"].toInt(-1);
    windowWidth = obj["windowWidth"].toInt(-1);
    windowHeight = obj["windowHeight"].toInt(-1);
    lastTabIndex = obj["lastTabIndex"].toInt(0);
}

// Packager 实现
std::expected<Packager::PackageResult, QString> Packager::packageFromConfigFile(const QString &configPath,
                                                                                const QString &applicationFilePath,
                                                                                const std::stop_token stopToken) {
    auto config = loadPackageConfigFile(configPath);
    if (!config) {
        return std::unexpected(config.error());
    }
    return packageFromConfig(config.value(), applicationFilePath, stopToken);
}

std::expected<Packager::PackageResult, QString> Packager::packageFromConfig(const PackageConfig &config,
                                                                            const QString &applicationFilePath,
                                                                            const std::stop_token stopToken) {
    if (stopToken.stop_requested()) {
        return std::unexpected(CancellationError);
    }

    const QString jarPath = config.jarPath.trimmed();
    const QString outputPath = config.outputPath.trimmed();
    const JarCommon::LaunchMode launchMode = config.launchMode == static_cast<int>(JarCommon::LaunchMode::DirectJVM)
                                                 ? JarCommon::LaunchMode::DirectJVM
                                                 : JarCommon::LaunchMode::JavaExe;

    qInfo() << "开始验证打包参数...";

    if (jarPath.isEmpty() || outputPath.isEmpty()) {
        return std::unexpected("请填写必要的路径信息（JAR路径、输出路径）");
    }

    if (launchMode == JarCommon::LaunchMode::DirectJVM &&
        (config.mainClass.trimmed().isEmpty() || config.javaVersion == 0)) {
        return std::unexpected("DirectJVM模式需要填写主类和Java版本");
    }

    const QString splashImagePath = config.enableSplash ? config.splashImagePath.trimmed() : QString();
    if (config.enableSplash && !splashImagePath.isEmpty() && !QFile::exists(splashImagePath)) {
        return std::unexpected(QString("启动页图片不存在: %1").arg(splashImagePath));
    }

    if (!QFile::exists(jarPath)) {
        return std::unexpected(QString("JAR文件不存在: %1").arg(jarPath));
    }

    const auto readAttachRes = Attach::readAttachedExe(applicationFilePath.toStdWString());
    if (!readAttachRes) {
        return std::unexpected(
            QString("获取当前程序的附加exe失败: %1").arg(QString::fromStdWString(readAttachRes.error())));
    }

    const auto &exeBytes = readAttachRes.value();
    const Config packagerConfig{
        QByteArray(reinterpret_cast<const char *>(exeBytes.data()), static_cast<int>(exeBytes.size())),
        jarPath,
        splashImagePath,
        config.splashShowProgress,
        config.splashShowProgressText,
        config.launchTime,
        static_cast<unsigned int>(config.javaVersion),
        outputPath,
        config.mainClass.trimmed(),
        config.jvmArgs,
        config.programArgs,
        config.javaPath.trimmed(),
        config.jarExtractPath.trimmed(),
        config.enableSplash ? config.splashProgramName.trimmed() : QString(),
        config.enableSplash ? config.splashProgramVersion.trimmed() : QString(),
        launchMode,
        config.iconPath.trimmed(),
        config.showConsole,
        config.titlePosX,
        config.titlePosY,
        config.versionPosX,
        config.versionPosY,
        config.statusPosX,
        config.statusPosY,
        config.titleFontSizePercent,
        config.versionFontSizePercent,
        config.statusFontSizePercent,
        config.requireAdmin,
    };

    qInfo() << "开始打包...";
    if (auto packageRes = packageJar(packagerConfig, stopToken); !packageRes) {
        return std::unexpected(packageRes.error());
    }

    PackageResult result{packagerConfig.outputPath, {}};
    if (config.enableZip) {
        if (auto zipRes = createZipPackage(packagerConfig, config.zipPaths, stopToken); zipRes) {
            result.outputPath = zipRes.value();
        } else if (zipRes.error() == CancellationError) {
            QFile::remove(packagerConfig.outputPath);
            return std::unexpected(CancellationError);
        } else {
            result.zipError = zipRes.error();
            qWarning() << result.zipError;
        }
    }
    if (stopToken.stop_requested()) {
        QFile::remove(result.outputPath);
        return std::unexpected(CancellationError);
    }

    return result;
}

std::expected<bool, QString> Packager::packageJar(const Config &config, const std::stop_token stopToken) {
    if (stopToken.stop_requested()) {
        return std::unexpected(CancellationError);
    }

    // 读取JAR文件
    QFile jarFile(config.jarPath);
    if (!jarFile.open(QIODevice::ReadOnly)) {
        return std::unexpected(QString("无法打开JAR文件: %1").arg(jarFile.errorString()));
    }
    // 写入输出文件
    QFile outFile(config.outputPath);
    if (!outFile.open(QIODevice::WriteOnly)) {
        return std::unexpected(QString("无法创建输出文件: %1").arg(outFile.errorString()));
    }

    // 写入EXE数据
    const auto fail = [&](QString error) -> std::expected<bool, QString> {
        outFile.close();
        jarFile.close();
        QFile::remove(config.outputPath);
        return std::unexpected(std::move(error));
    };
    if (outFile.write(config.exeData) != config.exeData.size()) {
        return fail(QString("写入EXE数据失败: %1").arg(outFile.errorString()));
    }
    outFile.close();
    if (stopToken.stop_requested()) {
        return fail(CancellationError);
    }
    if (auto modifyRes = modifyExe(config.outputPath, config.iconPath, config.showConsole, config.requireAdmin);
        !modifyRes) {
        return fail(QString("修改exe失败: %1").arg(modifyRes.error()));
    }
    if (stopToken.stop_requested()) {
        return fail(CancellationError);
    }
    if (!outFile.open(QIODevice::WriteOnly | QIODevice::Append)) {
        return fail(QString("无法追加输出文件: %1").arg(outFile.errorString()));
    }
    const qint64 exeSize = outFile.size();
    outFile.seek(exeSize);

    // 写入JAR数据
    constexpr qsizetype chunkSize = 1024 * 1024;
    QByteArray chunk(chunkSize, '\0');
    qint64 jarSize = 0;
    while (!jarFile.atEnd()) {
        if (stopToken.stop_requested()) {
            return fail(CancellationError);
        }
        const qint64 bytesRead = jarFile.read(chunk.data(), chunk.size());
        if (bytesRead < 0) {
            return fail(QString("读取JAR文件失败: %1").arg(jarFile.errorString()));
        }
        if (outFile.write(chunk.constData(), bytesRead) != bytesRead) {
            return fail(QString("写入JAR数据失败: %1").arg(outFile.errorString()));
        }
        jarSize += bytesRead;
    }
    jarFile.close();

    QByteArray pngData;
    if (!config.splashImagePath.isEmpty()) {
        // 读取图片
        const QImage image(config.splashImagePath);
        if (image.isNull()) {
            return std::unexpected(QString("无法打开图片: %1").arg(config.splashImagePath));
        }
        QBuffer buffer(&pngData);
        if (!buffer.open(QIODevice::WriteOnly)) {
            return std::unexpected(QString("无法打开缓冲区进行写入"));
        }
        if (!image.save(&buffer, "PNG")) {
            return std::unexpected(QString("图片转码失败: %1").arg(config.splashImagePath));
        }
        buffer.close();
    }
    if (stopToken.stop_requested()) {
        return fail(CancellationError);
    }
    // 写入图片数据
    if (outFile.write(pngData) != pngData.size()) {
        return fail(QString("写入启动页图片失败: %1").arg(outFile.errorString()));
    }
    const auto now = std::chrono::system_clock::now();
    const auto duration = now.time_since_epoch();
    const auto timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(duration).count();

    std::vector<std::wstring> jvmArgs;
    std::vector<std::wstring> programArgs;
    jvmArgs.reserve(config.jvmArgs.size());
    programArgs.reserve(config.programArgs.size());
    for (const QString &argument : config.jvmArgs) {
        jvmArgs.push_back(argument.toStdWString());
    }
    for (const QString &argument : config.programArgs) {
        programArgs.push_back(argument.toStdWString());
    }
    const JarCommon::PackagedExeLayout layout{
        .jarOffset = static_cast<std::uint64_t>(exeSize),
        .jarSize = static_cast<std::uint64_t>(jarSize),
        .splashImageSize = static_cast<std::uint64_t>(pngData.size()),
        .timestamp = static_cast<std::uint64_t>(timestamp),
    };
    const JarCommon::PackagedExeParameters parameters{
        .splashShowProgress = config.splashShowProgress,
        .splashShowProgressText = config.splashShowProgressText,
        .launchTime = config.launchTime,
        .javaVersion = config.javaVersion,
        .mainClass = config.mainClass.toStdWString(),
        .jvmArgs = std::move(jvmArgs),
        .programArgs = std::move(programArgs),
        .javaPath = config.javaPath.toStdWString(),
        .jarExtractPath = config.jarExtractPath.toStdWString(),
        .splashProgramName = config.splashProgramName.toStdWString(),
        .splashProgramVersion = config.splashProgramVersion.toStdWString(),
        .launchMode = config.launchMode,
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
    const auto trailer = JarCommon::encodePackagedExeTrailer(layout, parameters);
    if (!trailer) {
        return fail(QString::fromStdWString(trailer.error()));
    }
    if (stopToken.stop_requested()) {
        return fail(CancellationError);
    }
    if (outFile.write(reinterpret_cast<const char *>(trailer->data()), static_cast<qint64>(trailer->size())) !=
        static_cast<qint64>(trailer->size())) {
        return fail(QString("写入 EXE 参数失败: %1").arg(outFile.errorString()));
    }

    outFile.close();
    return true;
}

std::expected<bool, QString> Packager::extractJarInfo(const QString &jarPath, PackageConfig &jarInfo) {
    const auto result = JarCommon::readPackagedExe(jarPath.toStdWString());
    if (!result) {
        return std::unexpected(QString::fromStdWString(result.error()));
    }
    const auto &parameters = result->parameters;
    jarInfo.enableSplash = result->hasSplashImage();
    jarInfo.splashShowProgress = parameters.splashShowProgress;
    jarInfo.splashShowProgressText = parameters.splashShowProgressText;
    jarInfo.launchTime = parameters.launchTime;
    jarInfo.javaVersion = parameters.javaVersion;
    jarInfo.mainClass = QString::fromStdWString(parameters.mainClass);
    jarInfo.jvmArgs.clear();
    jarInfo.programArgs.clear();
    for (const std::wstring &argument : parameters.jvmArgs) {
        jarInfo.jvmArgs.append(QString::fromStdWString(argument));
    }
    for (const std::wstring &argument : parameters.programArgs) {
        jarInfo.programArgs.append(QString::fromStdWString(argument));
    }
    jarInfo.javaPath = QString::fromStdWString(parameters.javaPath);
    jarInfo.jarExtractPath = QString::fromStdWString(parameters.jarExtractPath);
    jarInfo.splashProgramName = QString::fromStdWString(parameters.splashProgramName);
    jarInfo.splashProgramVersion = QString::fromStdWString(parameters.splashProgramVersion);
    jarInfo.launchMode = static_cast<int>(parameters.launchMode);
    jarInfo.titlePosX = parameters.titlePosX;
    jarInfo.titlePosY = parameters.titlePosY;
    jarInfo.versionPosX = parameters.versionPosX;
    jarInfo.versionPosY = parameters.versionPosY;
    jarInfo.statusPosX = parameters.statusPosX;
    jarInfo.statusPosY = parameters.statusPosY;
    jarInfo.titleFontSizePercent = parameters.titleFontSizePercent;
    jarInfo.versionFontSizePercent = parameters.versionFontSizePercent;
    jarInfo.statusFontSizePercent = parameters.statusFontSizePercent;

    return true;
}

std::expected<PackageConfig, QString> Packager::readExeParameters(const QString &exePath) {
    const QString normalizedPath = exePath.trimmed();
    if (normalizedPath.isEmpty()) {
        return std::unexpected("EXE路径不能为空");
    }

    const auto packagedExe = JarCommon::readPackagedExe(std::filesystem::path(normalizedPath.toStdWString()));
    if (!packagedExe) {
        return std::unexpected(QString::fromStdWString(packagedExe.error()));
    }
    const auto properties = inspectExeProperties(normalizedPath);
    if (!properties) {
        return std::unexpected(properties.error());
    }
    return packageConfigFromPackagedExe(packagedExe.value(), properties.value(), normalizedPath);
}

std::expected<void, QString> Packager::rewriteExeParameters(const QString &sourcePath, const QString &outputPath,
                                                            const PackageConfig &config) {
    const QString normalizedSourcePath = sourcePath.trimmed();
    const QString normalizedOutputPath = outputPath.trimmed();
    if (normalizedSourcePath.isEmpty()) {
        return std::unexpected("源EXE路径不能为空");
    }
    if (normalizedOutputPath.isEmpty()) {
        return std::unexpected("输出EXE路径不能为空");
    }
    if (!QFileInfo(normalizedSourcePath).isFile()) {
        return std::unexpected(QString("源EXE文件不存在: %1").arg(normalizedSourcePath));
    }
    if (config.launchMode == static_cast<int>(JarCommon::LaunchMode::DirectJVM) &&
        (config.mainClass.trimmed().isEmpty() || config.javaVersion == 0)) {
        return std::unexpected("DirectJVM模式需要填写主类和Java版本");
    }

    const QFileInfo outputInfo(normalizedOutputPath);
    if (!outputInfo.dir().exists()) {
        return std::unexpected(QString("输出目录不存在: %1").arg(outputInfo.dir().absolutePath()));
    }

    QString temporaryPath;
    {
        QTemporaryFile temporaryFile(outputInfo.dir().filePath("." + outputInfo.fileName() + ".XXXXXX.tmp"));
        temporaryFile.setAutoRemove(false);
        if (!temporaryFile.open()) {
            return std::unexpected(QString("无法在输出目录创建临时文件: %1").arg(temporaryFile.errorString()));
        }
        temporaryPath = temporaryFile.fileName();
    }

    const auto removeTemporaryFile = [&temporaryPath](const QString &error) -> std::expected<void, QString> {
        QFile::remove(temporaryPath);
        return std::unexpected(error);
    };
    const auto parameters = packagedExeParametersFromConfig(config);
    if (const auto rewritten =
            JarCommon::rewritePackagedExeParameters(std::filesystem::path(normalizedSourcePath.toStdWString()),
                                                    std::filesystem::path(temporaryPath.toStdWString()), parameters);
        !rewritten) {
        return removeTemporaryFile(QString::fromStdWString(rewritten.error()));
    }
    if (const auto modified = modifyExe(temporaryPath, config.iconPath, config.showConsole, config.requireAdmin);
        !modified) {
        return removeTemporaryFile(modified.error());
    }

    const auto verification = JarCommon::readPackagedExe(std::filesystem::path(temporaryPath.toStdWString()));
    if (!verification) {
        return removeTemporaryFile(QString::fromStdWString(verification.error()));
    }
    if (verification->parameters != parameters) {
        return removeTemporaryFile("写回后的EXE参数校验不一致");
    }
    const auto verifiedProperties = inspectExeProperties(temporaryPath);
    if (!verifiedProperties) {
        return removeTemporaryFile(verifiedProperties.error());
    }
    if (verifiedProperties->showConsole != config.showConsole ||
        verifiedProperties->requireAdmin != config.requireAdmin) {
        return removeTemporaryFile("写回后的EXE属性校验不一致");
    }

    if (!MoveFileExW(reinterpret_cast<LPCWSTR>(temporaryPath.utf16()),
                     reinterpret_cast<LPCWSTR>(normalizedOutputPath.utf16()),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return removeTemporaryFile(QString("替换输出EXE失败: %1").arg(windowsErrorMessage(GetLastError())));
    }
    return {};
}

std::expected<bool, QString> Packager::modifyExe(const QString &exePath, const QString &iconPath,
                                                 const bool showConsole, const bool requireAdmin) {
    QFile exeFile(exePath);
    if (!exeFile.open(QIODevice::ReadWrite)) {
        return std::unexpected(QString("无法打开EXE文件: %1").arg(exeFile.errorString()));
    }
    exeFile.close();

    const auto exePathW = exePath.toStdWString();
    PEModifier modifier(exePathW);
    if (const auto loaded = modifier.loadFile(); !loaded) {
        return std::unexpected{QString::fromStdWString(loaded.error())};
    }

    if (const auto &res = modifier.getExecutionLevel(); res) {
        if (requireAdmin && res.value() == ExecutionLevel::AsInvoker) {
            if (auto setRes = modifier.setExecutionLevel(ExecutionLevel::RequireAdmin); !setRes) {
                return std::unexpected{QString::fromStdWString(setRes.error())};
            }
        } else if (!requireAdmin && res.value() == ExecutionLevel::RequireAdmin) {
            if (auto setRes = modifier.setExecutionLevel(ExecutionLevel::AsInvoker); !setRes) {
                return std::unexpected{QString::fromStdWString(setRes.error())};
            }
        }
    } else {
        return std::unexpected{QString::fromStdWString(res.error())};
    }

    if (!iconPath.isEmpty()) {
        QFile iconFile(iconPath);
        if (!iconFile.open(QIODevice::ReadOnly)) {
            return std::unexpected(QString("无法打开图标文件: %1").arg(iconFile.errorString()));
        }
        iconFile.close();
        if (auto updateIcoRes = modifier.setIcon(iconPath.toStdWString().c_str()); !updateIcoRes) {
            return std::unexpected(QString("无法更新图标: %1").arg(QString::fromStdWString(updateIcoRes.error())));
        }
    }

    if (showConsole) {
        if (auto res = modifier.setSubsystem(IMAGE_SUBSYSTEM_WINDOWS_CUI); !res) {
            return std::unexpected{QString::fromStdWString(res.error())};
        }
    } else {
        if (auto res = modifier.setSubsystem(IMAGE_SUBSYSTEM_WINDOWS_GUI); !res) {
            return std::unexpected{QString::fromStdWString(res.error())};
        }
    }

    return true;
}

// JarPackagerWindow 实现
JarPackagerWindow::JarPackagerWindow(QWidget *parent) : QMainWindow(parent), ui(new Ui::JarPackagerWindow) {
    ui->setupUi(this);

    // 设置静态实例指针
    instance = this;

    // 设置日志系统
    setupLogging();

    // 初始化状态栏
    updateStatus("就绪");

    // 初始化启动模式
    modeMap[0] = ui->modeJava;
    modeMap[1] = ui->modeJvm;
    ui->modeButtonGroup->setId(modeMap[0], 0);
    ui->modeButtonGroup->setId(modeMap[1], 1);
    constexpr int mode_index = 0;
    const auto &radio_button = modeMap[mode_index];
    radio_button->setChecked(true);
    on_modeButtonGroup_idToggled(mode_index, radio_button->isChecked());

    // 初始化java版本
    const auto &versionMap = JarCommon::JAVA_VERSION_MAP;
    QStringList keys;
    for (const auto &key : versionMap | std::views::keys) {
        keys.append(QString::fromStdString(key));
    }

    std::ranges::sort(keys, [&](const QString &a, const QString &b) {
        return versionMap.at(a.toStdString()) < versionMap.at(b.toStdString());
    });
    ui->javaVersionComboBox->addItems(keys);
    ui->javaVersionComboBox->setCurrentText(keys.last());

    // 连接信号用于实时预览
    connect(ui->splashImageEdit, &QLineEdit::textChanged, this, &JarPackagerWindow::updateSplashPreview);
    connect(ui->splashNameEdit, &QLineEdit::textChanged, this, &JarPackagerWindow::updateSplashPreview);
    connect(ui->splashVersionEdit, &QLineEdit::textChanged, this, &JarPackagerWindow::updateSplashPreview);
    connect(ui->titlePosXSpinBox, &QDoubleSpinBox::valueChanged, this, &JarPackagerWindow::updateSplashPreview);
    connect(ui->titlePosYSpinBox, &QDoubleSpinBox::valueChanged, this, &JarPackagerWindow::updateSplashPreview);
    connect(ui->versionPosXSpinBox, &QDoubleSpinBox::valueChanged, this, &JarPackagerWindow::updateSplashPreview);
    connect(ui->versionPosYSpinBox, &QDoubleSpinBox::valueChanged, this, &JarPackagerWindow::updateSplashPreview);
    connect(ui->statusPosXSpinBox, &QDoubleSpinBox::valueChanged, this, &JarPackagerWindow::updateSplashPreview);
    connect(ui->statusPosYSpinBox, &QDoubleSpinBox::valueChanged, this, &JarPackagerWindow::updateSplashPreview);
    connect(ui->titleFontSizeSpinBox, &QDoubleSpinBox::valueChanged, this, &JarPackagerWindow::updateSplashPreview);
    connect(ui->versionFontSizeSpinBox, &QDoubleSpinBox::valueChanged, this, &JarPackagerWindow::updateSplashPreview);
    connect(ui->statusFontSizeSpinBox, &QDoubleSpinBox::valueChanged, this, &JarPackagerWindow::updateSplashPreview);
    connect(ui->enablSplashCheckBox, &QCheckBox::stateChanged, this, &JarPackagerWindow::updateSplashPreview);

    // 初始化启动页配置
    on_enablSplashCheckBox_stateChanged(ui->enablSplashCheckBox->isChecked() ? Qt::Checked : Qt::Unchecked);
    ui->launchTimeEdit->setValidator(new QIntValidator(0, 999999, ui->launchTimeEdit));

    // 为菜单动作添加快捷键
    ui->actionLoadConfig->setShortcut(QKeySequence::Open);
    ui->actionSaveConfig->setShortcut(QKeySequence::Save);
    ui->actionSaveConfigAs->setShortcut(QKeySequence::SaveAs);
    ui->actionExit->setShortcut(QKeySequence::Quit);

    // 初始化预览场景
    splashScene = new QGraphicsScene(this);
    ui->splashView->setScene(splashScene);
    ui->splashView->installEventFilter(this);

    // 连接文本改变信号，用于标记配置已改变
    // 基本设置
    connect(ui->jarEdit, &QLineEdit::textChanged, [this]() { configChanged = true; });
    connect(ui->outEdit, &QLineEdit::textChanged, [this]() { configChanged = true; });
    // 运行设置
    connect(ui->jvmArgsEdit, &QLineEdit::textChanged, [this]() { configChanged = true; });
    connect(ui->progArgsEdit, &QLineEdit::textChanged, [this]() { configChanged = true; });
    connect(ui->javaPathEdit, &QLineEdit::textChanged, [this]() { configChanged = true; });
    connect(ui->jarExtractPathEdit, &QLineEdit::textChanged, [this]() { configChanged = true; });
    connect(ui->modeJava, &QRadioButton::toggled, [this]() { configChanged = true; });
    connect(ui->javaVersionComboBox, &QComboBox::currentTextChanged, [this]() { configChanged = true; });
    connect(ui->mainClassEdit, &QLineEdit::textChanged, [this]() { configChanged = true; });
    // 启动页设置
    connect(ui->enablSplashCheckBox, &QCheckBox::checkStateChanged, [this]() { configChanged = true; });
    connect(ui->splashImageEdit, &QLineEdit::textChanged, [this]() { configChanged = true; });
    connect(ui->splashNameEdit, &QLineEdit::textChanged, [this]() { configChanged = true; });
    connect(ui->splashVersionEdit, &QLineEdit::textChanged, [this]() { configChanged = true; });
    connect(ui->splashShowProgressCheckBox, &QCheckBox::checkStateChanged, [this]() {
        configChanged = true;
        updateSplashPreview();
    });
    connect(ui->splashShowProgresstTextCheckBox, &QCheckBox::checkStateChanged, [this]() {
        configChanged = true;
        updateSplashPreview();
    });
    connect(ui->launchTimeEdit, &QLineEdit::textChanged, [this]() { configChanged = true; });
    // exe设置
    connect(ui->iconPathEdit, &QLineEdit::textChanged, [this]() {
        configChanged = true;
        updateProgramIco();
    });
    connect(ui->showConsoleCheckBox, &QCheckBox::checkStateChanged, [this]() { configChanged = true; });
    connect(ui->requireAdminCheckBox, &QCheckBox::checkStateChanged, [this]() { configChanged = true; });
    // 压缩包设置
    connect(ui->enableZipCheckBox, &QCheckBox::checkStateChanged, [this]() { configChanged = true; });
    connect(ui->zipPathsListWidget->model(), &QAbstractItemModel::rowsInserted, [this]() { configChanged = true; });
    connect(ui->zipPathsListWidget->model(), &QAbstractItemModel::rowsRemoved, [this]() { configChanged = true; });

    // 初始化压缩包设置
    on_enableZipCheckBox_stateChanged(ui->enableZipCheckBox->isChecked() ? Qt::Checked : Qt::Unchecked);

    if (const auto &args = QCoreApplication::arguments(); args.size() > 1) {
        ui->jarEdit->setText(args.at(1));
    }
    const auto softConfigPath = QDir::current().filePath(softConfigName);
    if (QFile(softConfigPath).exists()) {
        loadSoftConfig(softConfigPath);
        if (QFile(currentConfigPath).exists()) {
            loadPackageConfig(currentConfigPath);
        }
    }
}

JarPackagerWindow::~JarPackagerWindow() {
    packageThread.request_stop();
    if (packageThread.joinable()) {
        packageThread.join();
    }

    // 重置消息处理器
    loggingEnabled = false;
    qInstallMessageHandler(nullptr);
    instance = nullptr;
    delete ui;
}

void JarPackagerWindow::setupLogging() const {
    // 安装自定义消息处理器
    qInstallMessageHandler(messageHandler);
    loggingEnabled = true;

    // 设置infoBox的初始内容
    ui->infoBox->setPlainText("");
}

void JarPackagerWindow::messageHandler(QtMsgType type, const QMessageLogContext &context, const QString &msg) {
    // 使用线程本地变量防止递归调用（每个线程独立）
    thread_local bool inHandler = false;
    if (inHandler) {
        std::cout << msg.toStdString() << std::endl;
        return;
    }

    QMutexLocker locker(&logMutex);

    if (!loggingEnabled || !instance || !instance->ui || !instance->ui->infoBox) {
        // 如果日志被禁用或实例不存在，输出到控制台
        std::cout << msg.toStdString() << std::endl;
        return;
    }

    QString typeStr;
    switch (type) {
    case QtDebugMsg:
        typeStr = "[DEBUG]";
        break;
    case QtInfoMsg:
        typeStr = "[INFO]";
        break;
    case QtWarningMsg:
        typeStr = "[WARN]";
        break;
    case QtCriticalMsg:
        typeStr = "[ERROR]";
        break;
    case QtFatalMsg:
        typeStr = "[FATAL]";
        break;
    }

    QString timestamp = QDateTime::currentDateTime().toString("hh:mm:ss");
    QString formattedMsg = QString("%1 %2 %3").arg(timestamp, typeStr, msg);

    // 直接在主线程中更新（如果在主线程）或使用队列调用
    if (QThread::currentThread() == QCoreApplication::instance()->thread()) {
        inHandler = true;
        instance->appendLogMessage(formattedMsg);
        inHandler = false;
    } else {
        QMetaObject::invokeMethod(instance, "appendLogMessage", Qt::QueuedConnection, Q_ARG(QString, formattedMsg));
    }
}

void JarPackagerWindow::appendLogMessage(const QString &message) {
    // 在主线程中安全地更新UI（递归保护已在messageHandler中通过thread_local处理）
    ui->infoBox->append(message);

    // 自动滚动到底部
    QTextCursor cursor = ui->infoBox->textCursor();
    cursor.movePosition(QTextCursor::End);
    ui->infoBox->setTextCursor(cursor);

    // 限制日志行数
    static int lineCount = 0;
    lineCount++;
    if (lineCount > 500) {
        QString allText = ui->infoBox->toPlainText();
        QStringList lines = allText.split('\n');
        if (lines.size() > 300) {
            lines = lines.mid(lines.size() - 300);
            ui->infoBox->setPlainText(lines.join('\n'));
            lineCount = 300;
        }
    }
}

bool JarPackagerWindow::openAndSelectFile(const QString &path) {
    QString native = QDir::toNativeSeparators(path);
    std::wstring wpath = native.toStdWString();

    PIDLIST_ABSOLUTE pidl = nullptr;
    HRESULT hr = SHParseDisplayName(wpath.c_str(), nullptr, &pidl, 0, nullptr);
    if (FAILED(hr))
        return false;

    // 选中 1 个文件
    hr = SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0);

    CoTaskMemFree(pidl);
    return SUCCEEDED(hr);
}

void JarPackagerWindow::on_enablSplashCheckBox_stateChanged(const int state) {
    const auto disable = state != Qt::Checked;
    for (auto *child : ui->splashImageContentWidget->findChildren<QWidget *>()) {
        child->setDisabled(disable);
    }
}

void JarPackagerWindow::on_jarBtn_clicked() {
    QString fileName = QFileDialog::getOpenFileName(this, "选择JAR文件", "", "JAR文件 (*.jar)");
    if (!fileName.isEmpty()) {
        ui->jarEdit->setText(fileName);
    }
}

void JarPackagerWindow::on_outBtn_clicked() {
    const QString &out_file =
        QFileDialog::getSaveFileName(this, "选择输出文件", "", "可执行文件 (*.exe);;可执行文件 (*.exe)");
    if (!out_file.isEmpty()) {
        ui->outEdit->setText(out_file);
    }
}

void JarPackagerWindow::on_javaPathBtn_clicked() {
    if (const QString dir = QFileDialog::getExistingDirectory(this, ""); !dir.isEmpty()) {
        auto java_dir = QDir(dir);
        auto java_path = java_dir.absolutePath();
        if (java_path.endsWith(QDir::separator())) {
            java_path.chop(1);
        }
        if (const auto bin_name = "bin"; !java_path.endsWith(bin_name, Qt::CaseInsensitive)) {
            java_path = QDir(java_path).filePath(bin_name);
        }
        java_dir = QDir(java_path);
        if (const auto &java_exe_path = java_dir.filePath(QString("%1").arg(JarCommon::JAVA_EXE_NAME));
            !QFile::exists(java_exe_path)) {
            qWarning() << QString("%1不存在").arg(java_exe_path);
        }
        bool existJVMDll = true;

        if (const auto &jvm_dll_path = java_dir.filePath(QString("server/%1").arg(JarCommon::JVM_DLL_NAME));
            !QFile::exists(jvm_dll_path)) {
            qWarning() << QString("%1不存在").arg(jvm_dll_path);
            existJVMDll = false;
        }
        if (const auto &jvm_dll_path = java_dir.filePath(QString("client/%1").arg(JarCommon::JVM_DLL_NAME));
            !existJVMDll && !QFile::exists(jvm_dll_path)) {
            qWarning() << QString("%1不存在").arg(jvm_dll_path);
            existJVMDll = false;
        }
        if (!existJVMDll) {
            qWarning() << "未找到jvm.dll";
        }
        ui->javaPathEdit->setText(java_path);
    }
}

void JarPackagerWindow::on_loadConfigBtn_clicked() { on_actionLoadConfig_triggered(); }

void JarPackagerWindow::on_saveConfigBtn_clicked() { on_actionSaveConfig_triggered(); }

void JarPackagerWindow::on_saveConfigAsBtn_clicked() { on_actionSaveConfigAs_triggered(); }

void JarPackagerWindow::on_packageBtn_clicked() {
    PackageConfig config = packageConfigFromUi();

    updateStatus("正在打包...");
    auto configP = std::make_shared<PackageConfig>(std::move(config));
    const QString applicationFilePath = QCoreApplication::applicationFilePath();

    ui->packageBtn->setEnabled(false);
    auto *dialog = new QProgressDialog("打包中...", "取消", 0, 0, this);
    dialog->setWindowModality(Qt::WindowModal);
    dialog->show();

    connect(dialog, &QProgressDialog::canceled, this, [this] {
        updateStatus("正在取消打包...");
        packageThread.request_stop();
    });

    packageThread = std::jthread([=, this](const std::stop_token stopToken) {
        const auto res = Packager::packageFromConfig(*configP, applicationFilePath, stopToken);
        if (stopToken.stop_requested() && res) {
            QFile::remove(res->outputPath);
        }

        QMetaObject::invokeMethod(
            this,
            [=, this] {
                {
                    const QSignalBlocker blocker(dialog);
                    dialog->close();
                }
                dialog->deleteLater();
                ui->packageBtn->setEnabled(true);

                if (stopToken.stop_requested() || (!res && res.error() == Packager::CancellationError)) {
                    qInfo() << "打包已取消";
                    updateStatus("打包已取消");
                } else if (res) {
                    const Packager::PackageResult result = res.value();
                    if (!result.zipError.isEmpty()) {
                        qWarning() << QString("✗ exe打包成功，但压缩包创建失败: %1").arg(result.zipError);
                        updateStatus("打包完成，压缩失败");
                        QMessageBox::warning(this, "部分成功",
                                             QString("exe打包成功，但压缩包创建失败:\n%1").arg(result.zipError));
                        if (QMessageBox::question(this, "打包完成", "是否打开输出目录？",
                                                  QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes) {
                            openAndSelectFile(configP->outputPath);
                        }
                    } else {
                        qInfo() << "✓ 打包完成!";
                        qInfo() << QString("输出文件: %1").arg(result.outputPath);
                        updateStatus("打包完成");

                        if (QMessageBox::question(this, "打包完成", "是否打开输出目录？",
                                                  QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes) {
                            openAndSelectFile(result.outputPath);
                        }
                    }
                } else {
                    qWarning() << QString("✗ 打包失败: %1").arg(res.error());
                    updateStatus("打包失败");
                    QMessageBox::critical(this, "打包失败", res.error());
                }
            },
            Qt::QueuedConnection);
    });
}

void JarPackagerWindow::on_loadExeBtn_clicked() {
    const QString exePath = QFileDialog::getOpenFileName(
        this, "选择EXE文件", QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation), "可执行文件 (*.exe)");
    if (exePath.isEmpty()) {
        return;
    }

    const auto config = Packager::readExeParameters(exePath);
    if (!config) {
        const QString error = config.error();
        qWarning() << "读取EXE参数失败," << error;
        QMessageBox::critical(this, "读取EXE参数失败", error);
        return;
    }

    if (!exeParameterEditMode) {
        suspendedPackageConfig = packageConfigFromUi();
        suspendedConfigPath = currentConfigPath;
        suspendedConfigChanged = configChanged;
    }

    applyPackageConfigToUi(config.value(), false);
    setExeParameterEditMode(true);
    updateStatus(QString("已加载EXE参数: %1").arg(QFileInfo(exePath).fileName()));
    qInfo() << "已加载EXE参数," << exePath;
}

void JarPackagerWindow::on_modifyExeBtn_clicked() {
    const QString externalExePath = ui->externalExePathEdit->text().trimmed();
    if (externalExePath.isEmpty()) {
        QMessageBox::warning(this, "未选择EXE", "请先选择需要修改的EXE文件");
        return;
    }

    const PackageConfig config = packageConfigFromUi();
    if (!exeParameterEditMode) {
        if (auto res = Packager::modifyExe(externalExePath, config.iconPath, config.showConsole, config.requireAdmin);
            res) {
            qInfo() << "修改exe成功";
            const int ret =
                QMessageBox::question(this, "修改exe成功", "是否打开目录？", QMessageBox::Yes | QMessageBox::No);
            if (ret == QMessageBox::Yes) {
                openAndSelectFile(externalExePath);
            }
        } else {
            qWarning() << "修改exe失败," << res.error();
            QMessageBox::critical(this, "修改exe失败", res.error());
        }
        return;
    }

    if (config.launchMode == static_cast<int>(JarCommon::LaunchMode::DirectJVM) &&
        (config.mainClass.isEmpty() || config.javaVersion == 0)) {
        QMessageBox::warning(this, "参数不完整", "DirectJVM模式需要填写主类和Java版本");
        return;
    }

    const QFileInfo sourceInfo(externalExePath);
    const QString suggestedPath = sourceInfo.dir().filePath(sourceInfo.completeBaseName() + "_modified.exe");
    QString destinationPath =
        QFileDialog::getSaveFileName(this, "保存修改后的EXE", suggestedPath, "可执行文件 (*.exe)");
    if (destinationPath.isEmpty()) {
        return;
    }
    if (QFileInfo(destinationPath).suffix().isEmpty()) {
        destinationPath += ".exe";
    }

    const QFileInfo destinationInfo(destinationPath);
    if (const auto rewritten = Packager::rewriteExeParameters(externalExePath, destinationPath, config); !rewritten) {
        qWarning() << "保存EXE参数失败," << rewritten.error();
        QMessageBox::critical(this, "保存EXE参数失败", rewritten.error());
        return;
    }

    ui->externalExePathEdit->setText(destinationPath);
    updateStatus(QString("已保存EXE参数: %1").arg(destinationInfo.fileName()));
    qInfo() << "EXE参数保存成功," << destinationPath;
    const int ret =
        QMessageBox::question(this, "保存EXE参数成功", "是否打开目录？", QMessageBox::Yes | QMessageBox::No);
    if (ret == QMessageBox::Yes) {
        openAndSelectFile(destinationPath);
    }
}

void JarPackagerWindow::on_exitExeEditBtn_clicked() {
    if (!exeParameterEditMode) {
        return;
    }

    setExeParameterEditMode(false);
    if (suspendedPackageConfig) {
        applyPackageConfigToUi(suspendedPackageConfig.value(), true);
    }
    currentConfigPath = suspendedConfigPath;
    configChanged = suspendedConfigChanged;
    suspendedPackageConfig.reset();
    suspendedConfigPath.clear();
    updateStatus("已退出EXE参数编辑");
}

void JarPackagerWindow::on_attachExeAction_triggered() {
    const auto currentExePath = QCoreApplication::applicationFilePath().toStdWString();
    if (const auto readRes = Attach::readAttachedExe(currentExePath, true); readRes) {
        const int ret = QMessageBox::warning(
            this, "警告", "当前程序已经包含了一个附加的EXE。\n继续操作将覆盖原有附加程序。\n是否继续？",
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (ret == QMessageBox::No) {
            return;
        }
    }
    if (const QString attachExePath = QFileDialog::getOpenFileName(this, "选择EXE文件", "", "可执行文件 (*.exe)");
        !attachExePath.isEmpty()) {
        if (const auto res = Attach::attachExeToCurrent(std::filesystem::path(attachExePath.toStdWString())); res) {
            const auto outPath = QString::fromStdWString(res.value());
            qInfo() << "完成生成附加 EXE:" << outPath;

            const int ret =
                QMessageBox::question(this, "附加完成", "是否重启为新的exe？", QMessageBox::Yes | QMessageBox::No);
            if (ret == QMessageBox::Yes) {
                QProcess::startDetached(outPath);
                close();
            }
        } else {
            const auto error = QString::fromStdWString(res.error());
            qWarning() << QString("附加失败, %1").arg(error);
            QMessageBox::critical(this, "附加失败", error);
        }
    }
}

void JarPackagerWindow::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    if (splashScene)
        ui->splashView->fitInView(splashScene->sceneRect(), Qt::KeepAspectRatio);
}

void JarPackagerWindow::on_splashImageBtn_clicked() {
    QStringList formats;
    for (const QByteArray &fmt : QImageReader::supportedImageFormats())
        formats << "*." + QString(fmt);

    const QString filter = "图片文件 (" + formats.join(" ") + ")";
    const QString imageFilePath = QFileDialog::getOpenFileName(
        this, "选择启动页图片", QStandardPaths::writableLocation(QStandardPaths::PicturesLocation), filter);
    if (!imageFilePath.isEmpty()) {
        ui->splashImageEdit->setText(imageFilePath);
        updateSplashPreview();
    }
}

void JarPackagerWindow::on_iconBtn_clicked() {
    const QString iconFilePath = QFileDialog::getOpenFileName(
        this, "选择图标文件", QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
        "图标文件 (*.icon *.ico)");
    if (!iconFilePath.isEmpty()) {
        ui->iconPathEdit->setText(iconFilePath);
        updateProgramIco();
    }
}

void JarPackagerWindow::on_modeButtonGroup_idToggled(const int id, const bool checked) {
    if (!checked)
        return;
    const bool enable = modeMap[id] == ui->modeJvm;
    ui->mainClassLabel->setEnabled(enable);
    ui->mainClassEdit->setEnabled(enable);
    ui->javaVersionLabel->setEnabled(enable);
    ui->javaVersionComboBox->setEnabled(enable);
}

void JarPackagerWindow::on_enableZipCheckBox_stateChanged(const int state) {
    const auto disable = state != Qt::Checked;
    for (auto *child : ui->zipContentWidget->findChildren<QWidget *>()) {
        child->setDisabled(disable);
    }
}

void JarPackagerWindow::on_zipAddPathBtn_clicked() {
    const QString path = ui->zipPathEdit->text().trimmed();
    if (!path.isEmpty()) {
        // 检查是否已存在
        for (int i = 0; i < ui->zipPathsListWidget->count(); ++i) {
            if (ui->zipPathsListWidget->item(i)->text() == path) {
                qWarning() << "路径已存在: " << path;
                return;
            }
        }
        ui->zipPathsListWidget->addItem(path);
        ui->zipPathEdit->clear();
        qInfo() << "添加路径: " << path;
    }
}

void JarPackagerWindow::on_zipRemovePathBtn_clicked() {
    const auto selectedItems = ui->zipPathsListWidget->selectedItems();
    for (auto *item : selectedItems) {
        qInfo() << "删除路径: " << item->text();
        delete item;
    }
}

void JarPackagerWindow::on_zipClearPathsBtn_clicked() {
    ui->zipPathsListWidget->clear();
    qInfo() << "清空路径列表";
}

void JarPackagerWindow::on_zipBrowseFileBtn_clicked() {
    const QString jarPath = ui->jarEdit->text().trimmed();
    QString startDir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (!jarPath.isEmpty()) {
        startDir = QFileInfo(jarPath).absolutePath();
    }
    const QString filePath = QFileDialog::getOpenFileName(this, "选择文件", startDir, "所有文件 (*.*)");
    if (!filePath.isEmpty()) {
        ui->zipPathEdit->setText(filePath);
    }
}

void JarPackagerWindow::on_zipBrowseDirBtn_clicked() {
    const QString jarPath = ui->jarEdit->text().trimmed();
    QString startDir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (!jarPath.isEmpty()) {
        startDir = QFileInfo(jarPath).absolutePath();
    }
    const QString dirPath = QFileDialog::getExistingDirectory(this, "选择目录", startDir);
    if (!dirPath.isEmpty()) {
        ui->zipPathEdit->setText(dirPath);
    }
}

void JarPackagerWindow::on_actionLoadConfig_triggered() {
    const QString fileName = QFileDialog::getOpenFileName(
        this, "选择配置文件", QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation), "JSON配置 (*.json)");
    if (!fileName.isEmpty()) {
        loadPackageConfig(fileName);
        saveSoftConfig(QDir::current().filePath(softConfigName));
    }
}

void JarPackagerWindow::on_actionSaveConfig_triggered() {
    QString fileName;
    if (currentConfigPath.isEmpty()) {
        fileName = QFileDialog::getSaveFileName(this, "保存配置文件",
                                                QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) +
                                                    "/jarpackager_config.json",
                                                "JSON配置 (*.json)");
    } else {
        fileName = currentConfigPath;
    }

    if (!fileName.isEmpty()) {
        savePackageConfig(fileName);
        saveSoftConfig(QDir::current().filePath(softConfigName));
    }
}

void JarPackagerWindow::on_actionSaveConfigAs_triggered() {
    QString fileName = QFileDialog::getSaveFileName(
        this, "另存为配置文件",
        currentConfigPath.isEmpty()
            ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/jarpackager_config.json"
            : currentConfigPath,
        "JSON配置 (*.json)");

    if (!fileName.isEmpty()) {
        savePackageConfig(fileName);
        saveSoftConfig(QDir::current().filePath(softConfigName));
    }
}

void JarPackagerWindow::on_actionExit_triggered() {
    qInfo() << "用户请求退出程序";
    close();
}

void JarPackagerWindow::on_actionAbout_triggered() {
    QMessageBox::about(this, "关于 JAR Packager",
                       "<h3>JAR Packager v1.0</h3>"
                       "<p>一个用于将JAR文件打包到EXE文件中的工具</p>"
                       "<p>基于 Qt6 C++ 开发</p>"
                       "<p><b>功能特点:</b></p>"
                       "<ul>"
                       "<li>将JAR文件嵌入到EXE中</li>"
                       "<li>支持配置主类和启动参数</li>"
                       "<li>支持两种启动模式</li>"
                       "<li>配置文件保存和加载</li>"
                       "<li>实时日志输出</li>"
                       "</ul>"
                       "<p>© 2024 JAR Packager Team</p>");
}

void JarPackagerWindow::on_settingsTab_currentChanged(int index) const {
    updateSplashPreview();
    updateProgramIco();
}

void JarPackagerWindow::closeEvent(QCloseEvent *event) {
    saveSoftConfig(QDir::current().filePath(softConfigName));
    if (configChanged && !currentConfigPath.isEmpty()) {
        if (const int ret = QMessageBox::question(this, "保存配置", "配置已修改，是否保存？",
                                                  QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
            ret == QMessageBox::Save) {
            savePackageConfig(currentConfigPath);
            event->accept();
        } else if (ret == QMessageBox::Discard) {
            qInfo() << "用户选择不保存配置，直接退出";
            event->accept();
        } else {
            event->ignore();
        }
    } else {
        event->accept();
    }
}

void JarPackagerWindow::showEvent(QShowEvent *event) {
    QMainWindow::showEvent(event);
    updateSplashPreview();
    updateProgramIco();
}

void JarPackagerWindow::updateStatus(const QString &message) const { ui->statusbar->showMessage(message); }

PackageConfig JarPackagerWindow::packageConfigFromUi() const {
    PackageConfig config{};
    config.jarPath = ui->jarEdit->text().trimmed();
    config.outputPath = ui->outEdit->text().trimmed();
    config.jvmArgs = ui->jvmArgsEdit->text().split(";", Qt::SkipEmptyParts);
    config.programArgs = ui->progArgsEdit->text().split(";", Qt::SkipEmptyParts);
    for (QString &argument : config.jvmArgs) {
        argument = argument.trimmed();
    }
    for (QString &argument : config.programArgs) {
        argument = argument.trimmed();
    }
    config.javaPath = ui->javaPathEdit->text().trimmed();
    config.jarExtractPath = ui->jarExtractPathEdit->text().trimmed();
    config.launchMode =
        static_cast<int>(ui->modeJvm->isChecked() ? JarCommon::LaunchMode::DirectJVM : JarCommon::LaunchMode::JavaExe);
    if (const std::string version = ui->javaVersionComboBox->currentText().toStdString();
        JarCommon::JAVA_VERSION_MAP.contains(version)) {
        config.javaVersion = JarCommon::JAVA_VERSION_MAP.at(version);
    }
    config.mainClass = ui->mainClassEdit->text().trimmed();
    config.enableSplash = ui->enablSplashCheckBox->isChecked();
    config.splashImagePath = ui->splashImageEdit->text().trimmed();
    config.splashShowProgress = ui->splashShowProgressCheckBox->isChecked();
    config.splashShowProgressText = ui->splashShowProgresstTextCheckBox->isChecked();
    config.launchTime = ui->launchTimeEdit->text().trimmed().toInt();
    config.splashProgramName = ui->splashNameEdit->text().trimmed();
    config.splashProgramVersion = ui->splashVersionEdit->text().trimmed();
    config.iconPath = ui->iconPathEdit->text().trimmed();
    config.showConsole = ui->showConsoleCheckBox->isChecked();
    config.requireAdmin = ui->requireAdminCheckBox->isChecked();
    config.externalExePath = ui->externalExePathEdit->text().trimmed();
    config.enableZip = ui->enableZipCheckBox->isChecked();
    for (int index = 0; index < ui->zipPathsListWidget->count(); ++index) {
        config.zipPaths.append(ui->zipPathsListWidget->item(index)->text());
    }
    config.titlePosX = static_cast<float>(ui->titlePosXSpinBox->value());
    config.titlePosY = static_cast<float>(ui->titlePosYSpinBox->value());
    config.versionPosX = static_cast<float>(ui->versionPosXSpinBox->value());
    config.versionPosY = static_cast<float>(ui->versionPosYSpinBox->value());
    config.statusPosX = static_cast<float>(ui->statusPosXSpinBox->value());
    config.statusPosY = static_cast<float>(ui->statusPosYSpinBox->value());
    config.titleFontSizePercent = static_cast<float>(ui->titleFontSizeSpinBox->value());
    config.versionFontSizePercent = static_cast<float>(ui->versionFontSizeSpinBox->value());
    config.statusFontSizePercent = static_cast<float>(ui->statusFontSizeSpinBox->value());
    return config;
}

void JarPackagerWindow::applyPackageConfigToUi(const PackageConfig &config, const bool includeFileFields) const {
    if (includeFileFields) {
        ui->jarEdit->setText(config.jarPath);
        ui->outEdit->setText(config.outputPath);
        ui->splashImageEdit->setText(config.splashImagePath);
        ui->iconPathEdit->setText(config.iconPath);
        ui->enableZipCheckBox->setChecked(config.enableZip);
        ui->zipPathsListWidget->clear();
        for (const QString &path : config.zipPaths) {
            ui->zipPathsListWidget->addItem(path);
        }
    }
    ui->jvmArgsEdit->setText(config.jvmArgs.join(";"));
    ui->progArgsEdit->setText(config.programArgs.join(";"));
    ui->javaPathEdit->setText(config.javaPath);
    ui->jarExtractPathEdit->setText(config.jarExtractPath);
    if (config.launchMode == static_cast<int>(JarCommon::LaunchMode::DirectJVM)) {
        ui->modeJvm->setChecked(true);
    } else {
        ui->modeJava->setChecked(true);
    }
    ui->javaVersionComboBox->setCurrentIndex(-1);
    for (const auto &[version, code] : JarCommon::JAVA_VERSION_MAP) {
        if (code == config.javaVersion) {
            ui->javaVersionComboBox->setCurrentText(QString::fromStdString(version));
            break;
        }
    }
    ui->mainClassEdit->setText(config.mainClass);
    ui->enablSplashCheckBox->setChecked(config.enableSplash);
    ui->splashShowProgressCheckBox->setChecked(config.splashShowProgress);
    ui->splashShowProgresstTextCheckBox->setChecked(config.splashShowProgressText);
    ui->launchTimeEdit->setText(QString::number(config.launchTime));
    ui->splashNameEdit->setText(config.splashProgramName);
    ui->splashVersionEdit->setText(config.splashProgramVersion);
    ui->showConsoleCheckBox->setChecked(config.showConsole);
    ui->requireAdminCheckBox->setChecked(config.requireAdmin);
    ui->externalExePathEdit->setText(config.externalExePath);
    ui->titlePosXSpinBox->setValue(config.titlePosX);
    ui->titlePosYSpinBox->setValue(config.titlePosY);
    ui->versionPosXSpinBox->setValue(config.versionPosX);
    ui->versionPosYSpinBox->setValue(config.versionPosY);
    ui->statusPosXSpinBox->setValue(config.statusPosX);
    ui->statusPosYSpinBox->setValue(config.statusPosY);
    ui->titleFontSizeSpinBox->setValue(config.titleFontSizePercent);
    ui->versionFontSizeSpinBox->setValue(config.versionFontSizePercent);
    ui->statusFontSizeSpinBox->setValue(config.statusFontSizePercent);
}

void JarPackagerWindow::setExeParameterEditMode(const bool enabled) {
    exeParameterEditMode = enabled;
    ui->jarWidget->setEnabled(!enabled);
    ui->outputWidget->setEnabled(!enabled);
    ui->enablSplashCheckBox->setEnabled(!enabled);
    ui->splashImageEdit->setEnabled(!enabled);
    ui->splashImageBtn->setEnabled(!enabled);
    ui->iconWidget->setEnabled(!enabled);
    ui->zipSettings->setEnabled(!enabled);
    ui->loadConfigBtn->setEnabled(!enabled);
    ui->saveConfigBtn->setEnabled(!enabled);
    ui->saveConfigAsBtn->setEnabled(!enabled);
    ui->packageBtn->setEnabled(!enabled);
    ui->actionLoadConfig->setEnabled(!enabled);
    ui->actionSaveConfig->setEnabled(!enabled);
    ui->actionSaveConfigAs->setEnabled(!enabled);
    ui->externalExePathEdit->setReadOnly(enabled);
    ui->exitExeEditBtn->setVisible(enabled);
    ui->modifyExeBtn->setText(enabled ? "保存 EXE 参数" : "修改 EXE");
    ui->groupBox->setTitle(enabled ? "修改本应用生成的 EXE 参数" : "修改外部 exe");
}

void JarPackagerWindow::loadPackageConfig(const QString &filePath) {
    qInfo() << QString("开始加载打包配置文件: %1").arg(filePath);

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        const QString errorMsg = QString("无法打开打包配置文件: %1").arg(file.errorString());
        qWarning() << errorMsg;
        QMessageBox::critical(this, "错误", errorMsg);
        return;
    }

    QJsonParseError parseError;
    QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    file.close();

    if (parseError.error != QJsonParseError::NoError) {
        const QString errorMsg = QString("解析打包配置文件失败: %1").arg(parseError.errorString());
        qWarning() << errorMsg;
        QMessageBox::critical(this, "错误", errorMsg);
        return;
    }

    PackageConfig config{};
    config.fromJson(doc.object());

    applyPackageConfigToUi(config, true);

    currentConfigPath = filePath;
    configChanged = false;
    updateStatus(QString("已加载打包配置: %1").arg(QFileInfo(filePath).baseName()));
    qInfo() << "已加载打包配置, " << filePath;
}

void JarPackagerWindow::savePackageConfig(const QString &filePath) {
    const PackageConfig config = packageConfigFromUi();

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        const QString errorMsg = QString("无法创建打包配置文件: %1").arg(file.errorString());
        qWarning() << errorMsg;
        QMessageBox::critical(this, "错误", errorMsg);
        return;
    }

    const QJsonDocument doc(config.toJson());
    file.write(doc.toJson());
    file.close();

    currentConfigPath = filePath;
    configChanged = false;
    updateStatus(QString("已保存打包配置: %1").arg(QFileInfo(filePath).baseName()));
    qInfo() << "✓ 打包配置文件保存成功, " << filePath;
}

void JarPackagerWindow::loadSoftConfig(const QString &filePath) {
    qInfo() << QString("开始加载软件配置文件: %1").arg(filePath);

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        const QString errorMsg = QString("无法打开软件配置文件: %1").arg(file.errorString());
        qWarning() << errorMsg;
        QMessageBox::critical(this, "错误", errorMsg);
        return;
    }

    QJsonParseError parseError;
    QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    file.close();

    if (parseError.error != QJsonParseError::NoError) {
        const QString errorMsg = QString("解析软件配置文件失败: %1").arg(parseError.errorString());
        qWarning() << errorMsg;
        QMessageBox::critical(this, "错误", errorMsg);
        return;
    }

    SoftConfig config{};
    config.fromJson(doc.object());
    currentConfigPath = config.lastSoftConfigPath;
    ui->outEdit->setText(config.lastSoftConfigPath); // 仅恢复显示，不自动加载（逻辑在构造函数已处理）

    // 恢复窗口状态
    if (config.windowWidth > 0 && config.windowHeight > 0) {
        resize(config.windowWidth, config.windowHeight);
    }
    if (config.windowX != -1 && config.windowY != -1) {
        move(config.windowX, config.windowY);
    }
    if (config.lastTabIndex >= 0 && config.lastTabIndex < ui->settingsTab->count()) {
        ui->settingsTab->setCurrentIndex(config.lastTabIndex);
    }
}

void JarPackagerWindow::saveSoftConfig(const QString &filePath) {
    SoftConfig config{};

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        const QString errorMsg = QString("无法创建软件配置文件: %1").arg(file.errorString());
        qWarning() << errorMsg;
        QMessageBox::critical(this, "错误", errorMsg);
        return;
    }

    config.lastSoftConfigPath = currentConfigPath;
    config.lastTabIndex = ui->settingsTab->currentIndex();
    config.windowWidth = width();
    config.windowHeight = height();
    const QPoint pos = frameGeometry().topLeft();
    config.windowX = pos.x();
    config.windowY = pos.y();

    const QJsonDocument doc(config.toJson());
    file.write(doc.toJson());
    file.close();

    updateStatus(QString("已保存软件配置: %1").arg(QFileInfo(filePath).baseName()));
    qInfo() << "✓ 软件配置文件保存成功, " << filePath;
}

static float CalculateOptimalFontSize(const QString &text, const QRectF &targetRect, float maxFontSize, bool bold) {
    float fontSize = maxFontSize;
    const float minFontSize = 8.0f;
    const float step = 2.0f;

    QFont font("Microsoft YaHei");
    font.setBold(bold);

    while (fontSize > minFontSize) {
        font.setPixelSize(static_cast<int>(fontSize));
        QFontMetricsF fm(font);

        if (fm.horizontalAdvance(text) <= targetRect.width() && fm.height() <= targetRect.height()) {
            break;
        }
        fontSize -= step;
    }
    return std::max(fontSize, minFontSize);
}

void JarPackagerWindow::updateSplashPreview() const {
    if (ui->settingsTab->currentWidget() != ui->splashSettings)
        return;

    splashScene->clear();
    if (!ui->enablSplashCheckBox->isChecked()) {
        ui->splashView->setVisible(false);
        return;
    }
    ui->splashView->setVisible(true);

    const QString imagePath = ui->splashImageEdit->text().trimmed();
    const QFileInfo fileInfo(imagePath);
    QPixmap pixmap;

    if (fileInfo.isFile()) {
        pixmap.load(imagePath);
        if (pixmap.isNull()) {
            qWarning() << "启动页图片无效, " << imagePath;
        } else {
            QPainter painter(&pixmap);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setRenderHint(QPainter::TextAntialiasing);

            // 获取位置百分比
            float titleXPer = static_cast<float>(ui->titlePosXSpinBox->value()) / 100.0f;
            float titleYPer = static_cast<float>(ui->titlePosYSpinBox->value()) / 100.0f;
            float verXPer = static_cast<float>(ui->versionPosXSpinBox->value()) / 100.0f;
            float verYPer = static_cast<float>(ui->versionPosYSpinBox->value()) / 100.0f;

            int width = pixmap.width();
            int height = pixmap.height();

            // 缩放因子：基于270px高度（1080p屏幕的1/4）
            float scale = static_cast<float>(height) / 270.0f;

            // 绘制标题
            QString title = ui->splashNameEdit->text();
            if (!title.isEmpty()) {
                float textHeight = height * JarCommon::SplashLayout::TitleHeightPercent;
                float margin = height * JarCommon::SplashLayout::BaseMarginPercent;

                float titleCenterX = width * titleXPer;
                float titleCenterY = height * titleYPer;
                float titleWidth = width - 2 * margin; // 保持原有宽度逻辑

                QRectF titleRect(titleCenterX - titleWidth / 2.0f, titleCenterY - textHeight / 2.0f, titleWidth,
                                 textHeight);

                // 动态计算字体大小
                float fontSizePercent = static_cast<float>(ui->titleFontSizeSpinBox->value()) / 100.0f;
                float fontSize = CalculateOptimalFontSize(title, titleRect, height * fontSizePercent, true);

                QFont font("Microsoft YaHei");
                font.setPixelSize(static_cast<int>(fontSize));
                font.setBold(true);
                painter.setFont(font);

                // 阴影
                painter.setPen(QColor(0, 0, 0, 128));
                float shadowOffset = fontSize * JarCommon::SplashLayout::ShadowRectOffsetPercent;
                QRectF shadowRect = titleRect.translated(shadowOffset, shadowOffset);
                painter.drawText(shadowRect, Qt::AlignCenter, title);

                // 正文
                painter.setPen(Qt::white);
                painter.drawText(titleRect, Qt::AlignCenter, title);
            }

            // 绘制版本
            QString version = ui->splashVersionEdit->text();
            if (!version.isEmpty()) {
                float versionHeight = height * JarCommon::SplashLayout::VersionHeightPercent;
                float margin = height * JarCommon::SplashLayout::BaseMarginPercent;

                float verCenterX = width * verXPer;
                float verCenterY = height * verYPer;
                float verWidth = width - 2 * margin;

                QRectF versionRect(verCenterX - verWidth / 2.0f, verCenterY - versionHeight / 2.0f, verWidth,
                                   versionHeight);

                float fontSizePercent = static_cast<float>(ui->versionFontSizeSpinBox->value()) / 100.0f;
                float fontSize = CalculateOptimalFontSize(version, versionRect, height * fontSizePercent, false);

                QFont font("Microsoft YaHei");
                font.setPixelSize(static_cast<int>(fontSize));
                painter.setFont(font);

                painter.setPen(QColor(200, 200, 200));
                painter.drawText(versionRect, Qt::AlignCenter, version);
            }

            // 绘制进度条
            if (ui->splashShowProgressCheckBox->isChecked()) {
                int progressHeight = static_cast<int>(height * JarCommon::SplashLayout::ProgressHeightPercent);
                QRectF progressRect(0, height - progressHeight, width, progressHeight);

                // 绘制进度条 (50% 模拟进度)
                float progress = 50.0f;
                float barWidth = width * progress / 100.0f;

                painter.fillRect(QRectF(0, progressRect.y(), barWidth, progressRect.height()),
                                 QColor(0, 117, 255)); // 蓝色
            }
            // 绘制状态文本
            if (ui->splashShowProgresstTextCheckBox->isChecked()) {
                float statusXPer = static_cast<float>(ui->statusPosXSpinBox->value()) / 100.0f;
                float statusYPer = static_cast<float>(ui->statusPosYSpinBox->value()) / 100.0f;
                float margin = height * JarCommon::SplashLayout::BaseMarginPercent;
                // Status Center X, Center Y
                float statusCenterX = width * statusXPer;
                float statusCenterY = height * statusYPer;
                float statusHeight = height * JarCommon::SplashLayout::StatusHeightPercent;
                float statusWidth = width - 2 * margin;

                QRectF statusRect(statusCenterX - statusWidth / 2.0f, statusCenterY - statusHeight / 2.0f, statusWidth,
                                  statusHeight);

                QString statusText = "正在加载...  50.00%";
                float fontSizePercent = static_cast<float>(ui->statusFontSizeSpinBox->value()) / 100.0f;
                float fontSize = CalculateOptimalFontSize(statusText, statusRect, height * fontSizePercent, false);

                QFont font("Microsoft YaHei");
                font.setPixelSize(static_cast<int>(fontSize));
                painter.setFont(font);

                painter.setPen(QColor(180, 180, 180));
                painter.drawText(statusRect, Qt::AlignCenter, statusText);
            }
        }
    } else {
        // 如果没有图片，创建一个灰色背景
        pixmap = QPixmap(200, 100);
        pixmap.fill(QColor(240, 240, 240));
        QPainter p(&pixmap);
        p.setPen(Qt::black);
        p.drawText(pixmap.rect(), Qt::AlignCenter, "无图片预览");
    }

    splashScene->addPixmap(pixmap);
    splashScene->setSceneRect(pixmap.rect());
    ui->splashView->fitInView(splashScene->sceneRect(), Qt::KeepAspectRatio);
}

void JarPackagerWindow::updateProgramIco() const {
    if (ui->settingsTab->currentWidget() != ui->exeSettings)
        return;
    ui->iconView->clear();
    const QString icoPath = ui->iconPathEdit->text().trimmed();
    if (const QFileInfo info(icoPath); info.isFile()) {
        const QPixmap pixmap(icoPath);
        if (pixmap.isNull()) {
            qWarning() << "图标无效, " << icoPath;
            return;
        }
        ui->iconView->setPixmap(pixmap.scaled(ui->iconView->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
}

bool JarPackagerWindow::eventFilter(QObject *watched, QEvent *event) {
    if (watched == ui->splashView && event->type() == QEvent::Resize) {
        if (splashScene) {
            ui->splashView->fitInView(splashScene->sceneRect(), Qt::KeepAspectRatio);
        }
    }
    return QMainWindow::eventFilter(watched, event);
}
