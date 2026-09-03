#include "jarpackager.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QTextStream>
#include <QtWidgets/QApplication>
#include <QtWidgets/QStyleFactory>

#include <algorithm>
#include <expected>

#ifdef Q_OS_WIN
#include <Windows.h>
#include <cstdio>
#endif

/*
 * 命令行参数说明
 *
 * 1. 不传参数
 *    JarPackager.exe
 *    启动图形界面。
 *
 * 2. 根据配置文件打包 JAR
 *    JarPackager.exe --config <配置文件.json>
 *    JarPackager.exe -c <配置文件.json>
 *    JarPackager.exe -config <配置文件.json>
 *    JarPackager.exe /config <配置文件.json>
 *    JarPackager.exe <配置文件.json>
 *    上述带名称的选项均支持“选项=值”，例如 --config=package.json。
 *
 * 3. 获取已打包 EXE 的参数
 *    JarPackager.exe --get-exe-params <源.exe>
 *    JarPackager.exe --get-exe-params <源.exe> --output <参数.json>
 *    不传 --output 时，参数 JSON 写到标准输出；传入后写入指定文件。
 *    参数 JSON 输出路径不能与源 EXE 路径相同。
 *    --get-exe-params 和 --output 均支持“选项=值”。
 *
 * 4. 使用新的参数 JSON 修改已打包 EXE
 *    JarPackager.exe --modify-exe <源.exe> --params <参数.json> --output <目标.exe>
 *    三个选项均为必填，并支持“选项=值”。目标路径不能与参数 JSON 路径相同，但可以与源路径相同；
 *    程序会先在目标目录生成临时文件，完成参数、PE 属性和回读校验后再原子替换目标文件，失败时
 *    不会用未校验文件覆盖目标。
 *
 * 5. EXE 参数 JSON
 *    建议先用 --get-exe-params 导出完整 JSON，修改后再传给 --params。修改命令使用以下字段：
 *    - launchMode：0 表示通过 java.exe 启动，1 表示 DirectJVM；DirectJVM 要求 mainClass 非空且
 *      javaVersion 非 0。
 *    - javaVersion：Java 版本编码，以字符串保存，避免 JSON 数字精度损失。
 *    - mainClass、jvmArgs、programArgs、javaPath、jarExtractPath。
 *    - splashShowProgress、splashShowProgressText、launchTime、splashProgramName、
 *      splashProgramVersion。
 *    - titlePosX、titlePosY、versionPosX、versionPosY、statusPosX、statusPosY、
 *      titleFontSizePercent、versionFontSizePercent、statusFontSizePercent。
 *    - showConsole、requireAdmin；iconPath 非空时替换图标，为空时保留原图标。
 *    jarPath、outputPath、externalExePath、enableSplash、splashImagePath、enableZip 和 zipPaths 不参与
 *    EXE 参数修改。JAR 数据、启动图数据及原始时间戳保持不变。
 *
 * 6. 通用参数与退出码
 *    - -h、--help、/?：显示命令帮助。
 *    - 0：成功。
 *    - 1：读取、解析、写入或修改失败。
 *    - 2：命令行参数缺失或冲突。
 *    - 3：JAR 已打包，但创建压缩包失败。
 */
namespace {
    void setupApplicationInfo() {
        QCoreApplication::setApplicationName("JAR Packager");
        QCoreApplication::setApplicationVersion("1.0.0");
        QCoreApplication::setOrganizationName("XiaoJiawei");
        QCoreApplication::setOrganizationDomain("xiaojiawei.club");
    }

    bool isHelpArgument(const QString &arg) {
        return arg == "-h" || arg == "--help" || arg == "/?";
    }

    struct CommandLineOption {
        bool specified = false;
        QString value;
    };

    bool isKnownOptionArgument(const QString &argument) {
        const QStringList optionNames{
            "-c", "--config", "-config", "/config", "--get-exe-params", "--modify-exe", "--params", "--output",
        };
        for (const QString &name : optionNames) {
            if (argument == name || argument.startsWith(name + "=")) {
                return true;
            }
        }
        return isHelpArgument(argument);
    }

    CommandLineOption commandLineOption(const QStringList &args, const QStringList &names) {
        for (int index = 1; index < args.size(); ++index) {
            const QString &argument = args.at(index);
            for (const QString &name : names) {
                if (argument == name) {
                    if (index + 1 >= args.size() || isKnownOptionArgument(args.at(index + 1))) {
                        return {true, {}};
                    }
                    return {true, args.at(index + 1)};
                }
                const QString prefix = name + "=";
                if (argument.startsWith(prefix)) {
                    return {true, argument.mid(prefix.size())};
                }
            }
        }
        return {};
    }

    bool isSamePath(const QString &left, const QString &right) {
        const QString normalizedLeft = QDir::cleanPath(QFileInfo(left).absoluteFilePath());
        const QString normalizedRight = QDir::cleanPath(QFileInfo(right).absoluteFilePath());
        return normalizedLeft.compare(normalizedRight, Qt::CaseInsensitive) == 0;
    }

    QString commandLineConfigPath(const QStringList &args) {
        if (const auto option = commandLineOption(args, {"-c", "--config", "-config", "/config"});
            option.specified) {
            return option.value;
        }
        if (args.size() == 2) {
            return args.at(1);
        }
        return {};
    }

    bool shouldRunCommandLine(const int argc) {
        return argc > 1;
    }

#ifdef Q_OS_WIN
    void attachParentConsole() {
        if (!AttachConsole(ATTACH_PARENT_PROCESS)) {
            return;
        }

        FILE *stream = nullptr;
        freopen_s(&stream, "CONOUT$", "w", stdout);
        freopen_s(&stream, "CONOUT$", "w", stderr);
    }
#else
    void attachParentConsole() {
    }
#endif

    void commandLineMessageHandler(QtMsgType type, const QMessageLogContext &, const QString &msg) {
        QTextStream stream(type == QtInfoMsg || type == QtDebugMsg ? stdout : stderr);
        stream << msg << Qt::endl;
    }

    std::expected<QJsonObject, QString> readJsonObject(const QString &path) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            return std::unexpected(QString("无法打开参数文件: %1").arg(file.errorString()));
        }

        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
        if (parseError.error != QJsonParseError::NoError) {
            return std::unexpected(QString("解析参数文件失败: %1").arg(parseError.errorString()));
        }
        if (!document.isObject()) {
            return std::unexpected("参数文件根节点必须是JSON对象");
        }
        return document.object();
    }

    std::expected<void, QString> writeJsonObject(const QString &path, const QJsonObject &object) {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            return std::unexpected(QString("无法创建参数文件: %1").arg(file.errorString()));
        }
        const QByteArray data = QJsonDocument(object).toJson(QJsonDocument::Indented);
        if (file.write(data) != data.size()) {
            return std::unexpected(QString("写入参数文件失败: %1").arg(file.errorString()));
        }
        return {};
    }

    int getExeParameters(const QString &exePath, const QString &outputPath) {
        if (!outputPath.isEmpty() && isSamePath(exePath, outputPath)) {
            QTextStream(stderr) << "参数JSON输出路径不能与源EXE相同" << Qt::endl;
            return 2;
        }
        const auto config = Packager::readExeParameters(exePath);
        if (!config) {
            QTextStream(stderr) << "读取EXE参数失败: " << config.error() << Qt::endl;
            return 1;
        }

        const QJsonObject parameters = config->toJson();
        if (outputPath.isEmpty()) {
            QTextStream(stdout) << QString::fromUtf8(QJsonDocument(parameters).toJson(QJsonDocument::Indented));
            return 0;
        }
        if (const auto written = writeJsonObject(outputPath, parameters); !written) {
            QTextStream(stderr) << written.error() << Qt::endl;
            return 1;
        }
        QTextStream(stdout) << "EXE参数已写入: " << QFileInfo(outputPath).absoluteFilePath() << Qt::endl;
        return 0;
    }

    int modifyExeParameters(const QString &exePath, const QString &parametersPath, const QString &outputPath) {
        if (isSamePath(parametersPath, outputPath)) {
            QTextStream(stderr) << "目标EXE路径不能与参数JSON相同" << Qt::endl;
            return 2;
        }
        const auto parameters = readJsonObject(parametersPath);
        if (!parameters) {
            QTextStream(stderr) << parameters.error() << Qt::endl;
            return 1;
        }

        PackageConfig config;
        config.fromJson(parameters.value());
        if (const auto rewritten = Packager::rewriteExeParameters(exePath, outputPath, config); !rewritten) {
            QTextStream(stderr) << "修改EXE参数失败: " << rewritten.error() << Qt::endl;
            return 1;
        }
        QTextStream(stdout) << "EXE参数修改完成: " << QFileInfo(outputPath).absoluteFilePath() << Qt::endl;
        return 0;
    }

    int runCommandLine(int argc, char *argv[]) {
        attachParentConsole();
        QCoreApplication app(argc, argv);
        setupApplicationInfo();
        qInstallMessageHandler(commandLineMessageHandler);

        const QStringList args = QCoreApplication::arguments();
        const bool showHelp = std::any_of(args.begin(), args.end(), isHelpArgument);
        if (showHelp) {
            QTextStream(stdout) << "用法:\n"
                    << "  JarPackager.exe --config <配置文件.json>\n"
                    << "  JarPackager.exe <配置文件.json>\n"
                    << "  JarPackager.exe --get-exe-params <源.exe> [--output <参数.json>]\n"
                    << "  JarPackager.exe --modify-exe <源.exe> --params <参数.json> --output <目标.exe>\n";
            return 0;
        }

        const CommandLineOption getParametersOption = commandLineOption(args, {"--get-exe-params"});
        const CommandLineOption modifyExeOption = commandLineOption(args, {"--modify-exe"});
        const CommandLineOption parametersOption = commandLineOption(args, {"--params"});
        const CommandLineOption outputOption = commandLineOption(args, {"--output"});
        if (getParametersOption.specified && modifyExeOption.specified) {
            QTextStream(stderr) << "--get-exe-params 与 --modify-exe 不能同时使用" << Qt::endl;
            return 2;
        }
        if (getParametersOption.specified) {
            if (getParametersOption.value.isEmpty()) {
                QTextStream(stderr) << "--get-exe-params 缺少源EXE路径" << Qt::endl;
                return 2;
            }
            if (outputOption.specified && outputOption.value.isEmpty()) {
                QTextStream(stderr) << "--output 缺少参数JSON输出路径" << Qt::endl;
                return 2;
            }
            return getExeParameters(getParametersOption.value, outputOption.value);
        }
        if (modifyExeOption.specified) {
            if (modifyExeOption.value.isEmpty()) {
                QTextStream(stderr) << "--modify-exe 缺少源EXE路径" << Qt::endl;
                return 2;
            }
            if (!parametersOption.specified || parametersOption.value.isEmpty()) {
                QTextStream(stderr) << "缺少 --params <参数.json>" << Qt::endl;
                return 2;
            }
            if (!outputOption.specified || outputOption.value.isEmpty()) {
                QTextStream(stderr) << "缺少 --output <目标.exe>" << Qt::endl;
                return 2;
            }
            return modifyExeParameters(modifyExeOption.value, parametersOption.value, outputOption.value);
        }

        const QString configPath = commandLineConfigPath(args);
        if (configPath.isEmpty()) {
            QTextStream(stderr) << "缺少配置文件路径，请使用 --config <配置文件>" << Qt::endl;
            return 2;
        }

        const auto res = Packager::packageFromConfigFile(configPath, QCoreApplication::applicationFilePath());
        if (!res) {
            QTextStream(stderr) << "打包失败: " << res.error() << Qt::endl;
            return 1;
        }

        QTextStream(stdout) << "打包完成: " << res->outputPath << Qt::endl;
        if (!res->zipError.isEmpty()) {
            QTextStream(stderr) << "压缩包创建失败: " << res->zipError << Qt::endl;
            return 3;
        }
        return 0;
    }
}

int main(int argc, char *argv[]) {
    if (shouldRunCommandLine(argc)) {
        const auto res = runCommandLine(argc, argv);
        exit(res);
    }

    QApplication app(argc, argv);
    setupApplicationInfo();

    // 设置应用程序图标（如果有的话）
    // app.setWindowIcon(QIcon(":/icons/app.ico"));

    // 设置样式
    QApplication::setStyle(QStyleFactory::create("Fusion"));

    QApplication::setStyle(QStyleFactory::create("windowsvista"));

    JarPackagerWindow window;
    window.show();

    return QApplication::exec();
}
