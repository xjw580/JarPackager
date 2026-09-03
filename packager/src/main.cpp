#include "jarpackager.h"
#include "exeparametercli.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QTextStream>
#include <QtWidgets/QApplication>
#include <QtWidgets/QStyleFactory>

#include <algorithm>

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
 *    独立纯 CLI 程序 packager-cli.exe 只支持第 3、4 节命令，参数格式和退出码完全相同；该程序仅
 *    动态依赖 Qt6Core.dll，不依赖 Qt6Gui.dll、Qt6Widgets.dll 或 Qt 平台插件。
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

    int runCommandLine(int argc, char *argv[]) {
        attachParentConsole();
        QCoreApplication app(argc, argv);
        setupApplicationInfo();
        qInstallMessageHandler(commandLineMessageHandler);

        const QStringList args = QCoreApplication::arguments();
        const bool showHelp = std::any_of(args.begin(), args.end(), isHelpArgument);
        if (showHelp) {
            QTextStream stream(stdout);
            stream << "用法:\n"
                   << "  JarPackager.exe --config <配置文件.json>\n"
                   << "  JarPackager.exe <配置文件.json>\n";
            ExeParameterCli::printUsage(stream, "JarPackager.exe");
            return 0;
        }

        if (ExeParameterCli::handles(args)) {
            return ExeParameterCli::run(args);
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
