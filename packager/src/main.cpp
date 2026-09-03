#include "jarpackager.h"
#include "exeparametercli.h"

#include <QtCore/QCoreApplication>
#include <QtWidgets/QApplication>
#include <QtWidgets/QStyleFactory>

#define NOMINMAX
#include <Windows.h>
#include <shellapi.h>

#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

/*
 * JarPackager 命令行参数说明
 *
 * 可执行文件：
 *   packager.exe      不传参数时启动 Qt 图形界面；传入任意命令行参数时执行 CLI。
 *   packager-cli.exe  纯 CLI 程序，不链接 Qt，支持下列全部命令。
 *
 * 1. 根据 JSON 配置文件打包 JAR
 *    packager-cli.exe --config <配置文件.json>
 *    packager-cli.exe -c <配置文件.json>
 *    packager-cli.exe -config <配置文件.json>
 *    packager-cli.exe /config <配置文件.json>
 *    packager-cli.exe <配置文件.json>
 *
 *    以上四个选项均支持“选项=路径”形式，例如 --config=package.json。
 *    配置文件使用 UTF-8；打包过程按配置生成 EXE，配置启用压缩时继续生成 ZIP。
 *    打包期间按 Ctrl+C 或 Ctrl+Break 可请求取消，取消后会清理未完成的输出文件。
 *
 * 2. 获取已打包 EXE 的参数
 *    packager-cli.exe --get-exe-params <源.exe>
 *    packager-cli.exe --get-exe-params <源.exe> --output <参数.json>
 *
 *    未指定 --output 时，将 UTF-8 JSON 写到标准输出；指定时写入对应文件。
 *    --output 同样支持 --output=<参数.json>。
 *
 * 3. 修改已打包 EXE 的参数
 *    packager-cli.exe --modify-exe <源.exe> --params <参数.json> --output <目标.exe>
 *
 *    --params 指定新的 UTF-8 参数 JSON，--output 指定结果 EXE；目标路径可以与源 EXE 相同，
 *    此时通过同目录临时文件校验成功后原子替换。三个选项均支持“选项=值”形式。
 *
 * 4. 显示帮助
 *    packager-cli.exe -h
 *    packager-cli.exe --help
 *    packager-cli.exe /?
 *
 * 5. 退出码
 *    0：成功。
 *    1：配置、文件、EXE 修改或打包失败；用户取消打包也返回 1。
 *    2：命令行参数缺失、冲突或格式错误。
 *    3：EXE 打包成功，但后续 ZIP 创建失败。
 *
 * 示例中的 packager-cli.exe 可以替换为带参数运行的 packager.exe，两者的 CLI 行为一致。
 */
namespace
{
    void setupApplicationInfo()
    {
        QCoreApplication::setApplicationName("JAR Packager");
        QCoreApplication::setApplicationVersion("1.0.0");
        QCoreApplication::setOrganizationName("XiaoJiawei");
        QCoreApplication::setOrganizationDomain("xiaojiawei.club");
    }

    void attachParentConsole()
    {
        if (!AttachConsole(ATTACH_PARENT_PROCESS))
        {
            return;
        }
        FILE* stream = nullptr;
        freopen_s(&stream, "CONOUT$", "w", stdout);
        freopen_s(&stream, "CONOUT$", "w", stderr);
    }

    std::vector<std::wstring> commandLineArguments()
    {
        int count = 0;
        wchar_t** values = CommandLineToArgvW(GetCommandLineW(), &count);
        if (values == nullptr)
        {
            return {};
        }
        std::vector<std::wstring> arguments;
        arguments.reserve(static_cast<std::size_t>(count));
        for (int index = 0; index < count; ++index)
        {
            arguments.emplace_back(values[index]);
        }
        LocalFree(values);
        return arguments;
    }

    std::filesystem::path applicationFilePath()
    {
        std::wstring path(32768, L'\0');
        const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (length == 0 || length == path.size())
        {
            return {};
        }
        path.resize(length);
        return path;
    }

    int runCommandLine()
    {
        attachParentConsole();
        const std::vector<std::wstring> arguments = commandLineArguments();
        return PackagerCli::run(arguments, applicationFilePath());
    }
}

int main(int argc, char* argv[])
{
    if (argc > 1)
    {
        return runCommandLine();
    }

    QApplication application(argc, argv);
    setupApplicationInfo();
    QApplication::setStyle(QStyleFactory::create("Fusion"));
    QApplication::setStyle(QStyleFactory::create("windowsvista"));

    JarPackagerWindow window;
    window.show();
    return QApplication::exec();
}
