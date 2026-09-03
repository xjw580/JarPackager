#include "exeparametercli.h"

#define NOMINMAX
#include <Windows.h>

#include <array>
#include <atomic>
#include <expected>
#include <filesystem>
#include <stop_token>
#include <string>
#include <vector>

#include "exeparametereditor.h"
#include "nativepackageconfig.h"
#include "packagercore.h"

namespace
{
    struct CommandLineOption
    {
        bool specified = false;
        std::wstring value;
    };

    std::atomic<std::stop_source*> activeStopSource = nullptr;

    BOOL WINAPI consoleControlHandler(const DWORD controlType)
    {
        if (controlType != CTRL_C_EVENT && controlType != CTRL_BREAK_EVENT)
        {
            return FALSE;
        }
        if (std::stop_source* source = activeStopSource.load(std::memory_order_acquire))
        {
            source->request_stop();
            return TRUE;
        }
        return FALSE;
    }

    void writeHandle(const DWORD handleId, const std::wstring_view text)
    {
        const HANDLE handle = GetStdHandle(handleId);
        if (handle == nullptr || handle == INVALID_HANDLE_VALUE)
        {
            return;
        }
        DWORD mode = 0;
        if (GetConsoleMode(handle, &mode))
        {
            DWORD written = 0;
            WriteConsoleW(handle, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
            return;
        }
        const auto utf8 = PackagerCore::toUtf8(text);
        if (!utf8)
        {
            return;
        }
        DWORD written = 0;
        WriteFile(handle, utf8->data(), static_cast<DWORD>(utf8->size()), &written, nullptr);
    }

    void writeOutput(const std::wstring_view text)
    {
        writeHandle(STD_OUTPUT_HANDLE, text);
    }

    void writeError(const std::wstring_view text)
    {
        writeHandle(STD_ERROR_HANDLE, text);
    }

    bool isHelpArgument(const std::wstring_view argument)
    {
        return argument == L"-h" || argument == L"--help" || argument == L"/?";
    }

    bool isOption(const std::wstring_view argument, const std::wstring_view name)
    {
        return argument == name ||
            (argument.size() > name.size() && argument.starts_with(name) && argument[name.size()] == L'=');
    }

    bool isConfigOption(const std::wstring_view argument)
    {
        return isOption(argument, L"-c") || isOption(argument, L"--config") ||
            isOption(argument, L"-config") || isOption(argument, L"/config");
    }

    bool isKnownOption(const std::wstring_view argument)
    {
        return isConfigOption(argument) || isOption(argument, L"--get-exe-params") ||
            isOption(argument, L"--modify-exe") || isOption(argument, L"--params") ||
            isOption(argument, L"--output") || isHelpArgument(argument);
    }

    CommandLineOption commandLineOption(const std::span<const std::wstring> arguments,
                                        const std::span<const std::wstring_view> names)
    {
        for (std::size_t index = 1; index < arguments.size(); ++index)
        {
            for (const std::wstring_view name : names)
            {
                const std::wstring_view argument = arguments[index];
                if (argument == name)
                {
                    if (index + 1 >= arguments.size() || isKnownOption(arguments[index + 1]))
                    {
                        return {true, {}};
                    }
                    return {true, arguments[index + 1]};
                }
                if (argument.size() > name.size() && argument.starts_with(name) && argument[name.size()] == L'=')
                {
                    return {true, std::wstring(argument.substr(name.size() + 1))};
                }
            }
        }
        return {};
    }

    CommandLineOption commandLineOption(const std::span<const std::wstring> arguments,
                                        const std::wstring_view name)
    {
        const std::array names{name};
        return commandLineOption(arguments, names);
    }

    std::filesystem::path absolutePath(const std::filesystem::path& path)
    {
        std::error_code error;
        const std::filesystem::path absolute = std::filesystem::absolute(path, error);
        return error ? path : absolute.lexically_normal();
    }

    bool samePath(const std::filesystem::path& left, const std::filesystem::path& right)
    {
        const std::wstring leftPath = absolutePath(left).wstring();
        const std::wstring rightPath = absolutePath(right).wstring();
        return CompareStringOrdinal(leftPath.data(), static_cast<int>(leftPath.size()), rightPath.data(),
                                    static_cast<int>(rightPath.size()), TRUE) == CSTR_EQUAL;
    }

    int getExeParameters(const std::filesystem::path& exePath, const std::filesystem::path& outputPath)
    {
        if (!outputPath.empty() && samePath(exePath, outputPath))
        {
            writeError(L"参数JSON输出路径不能与源EXE相同\n");
            return 2;
        }
        const auto config = PackagerCore::ExeParameterEditor::readParameters(exePath);
        if (!config)
        {
            writeError(L"读取EXE参数失败: " + config.error() + L"\n");
            return 1;
        }

        if (outputPath.empty())
        {
            const auto json = PackagerCore::toJson(*config);
            if (!json)
            {
                writeError(L"生成参数JSON失败: " + json.error() + L"\n");
                return 1;
            }
            const auto text = PackagerCore::fromUtf8(*json);
            if (!text)
            {
                writeError(L"生成参数JSON失败: " + text.error() + L"\n");
                return 1;
            }
            writeOutput(*text);
            return 0;
        }
        if (const auto saved = PackagerCore::saveConfig(outputPath, *config); !saved)
        {
            writeError(saved.error() + L"\n");
            return 1;
        }
        writeOutput(L"EXE参数已写入: " + absolutePath(outputPath).wstring() + L"\n");
        return 0;
    }

    int modifyExeParameters(const std::filesystem::path& exePath, const std::filesystem::path& parametersPath,
                            const std::filesystem::path& outputPath)
    {
        if (samePath(parametersPath, outputPath))
        {
            writeError(L"目标EXE路径不能与参数JSON相同\n");
            return 2;
        }
        const auto config = PackagerCore::loadConfig(parametersPath);
        if (!config)
        {
            writeError(L"读取参数文件失败: " + config.error() + L"\n");
            return 1;
        }
        if (const auto rewritten =
                PackagerCore::ExeParameterEditor::rewriteParameters(exePath, outputPath, *config);
            !rewritten)
        {
            writeError(L"修改EXE参数失败: " + rewritten.error() + L"\n");
            return 1;
        }
        writeOutput(L"EXE参数修改完成: " + absolutePath(outputPath).wstring() + L"\n");
        return 0;
    }

    std::wstring executableName(const std::span<const std::wstring> arguments)
    {
        return arguments.empty() ? L"packager-cli.exe" : std::filesystem::path(arguments.front()).filename().wstring();
    }
}

bool PackagerCli::handles(const std::span<const std::wstring> arguments)
{
    for (std::size_t index = 1; index < arguments.size(); ++index)
    {
        if (isConfigOption(arguments[index]) || isOption(arguments[index], L"--get-exe-params") ||
            isOption(arguments[index], L"--modify-exe"))
        {
            return true;
        }
    }
    return arguments.size() == 2 && !isHelpArgument(arguments[1]);
}

int PackagerCli::run(const std::span<const std::wstring> arguments,
                     const std::filesystem::path& applicationFilePath)
{
    const std::wstring name = executableName(arguments);
    for (std::size_t index = 1; index < arguments.size(); ++index)
    {
        if (isHelpArgument(arguments[index]))
        {
            writeOutput(L"用法:\n" + usage(name));
            return 0;
        }
    }

    constexpr std::array configNames{
        std::wstring_view(L"-c"), std::wstring_view(L"--config"),
        std::wstring_view(L"-config"), std::wstring_view(L"/config")
    };
    const CommandLineOption configOption = commandLineOption(arguments, configNames);
    const CommandLineOption getParametersOption = commandLineOption(arguments, L"--get-exe-params");
    const CommandLineOption modifyExeOption = commandLineOption(arguments, L"--modify-exe");
    const CommandLineOption parametersOption = commandLineOption(arguments, L"--params");
    const CommandLineOption outputOption = commandLineOption(arguments, L"--output");

    if ((getParametersOption.specified && modifyExeOption.specified) ||
        (configOption.specified && (getParametersOption.specified || modifyExeOption.specified)))
    {
        writeError(L"--config、--get-exe-params 与 --modify-exe 不能同时使用\n");
        return 2;
    }
    if (getParametersOption.specified)
    {
        if (getParametersOption.value.empty())
        {
            writeError(L"--get-exe-params 缺少源EXE路径\n");
            return 2;
        }
        if (outputOption.specified && outputOption.value.empty())
        {
            writeError(L"--output 缺少参数JSON输出路径\n");
            return 2;
        }
        return getExeParameters(getParametersOption.value, outputOption.value);
    }
    if (modifyExeOption.specified)
    {
        if (modifyExeOption.value.empty())
        {
            writeError(L"--modify-exe 缺少源EXE路径\n");
            return 2;
        }
        if (!parametersOption.specified || parametersOption.value.empty())
        {
            writeError(L"缺少 --params <参数.json>\n");
            return 2;
        }
        if (!outputOption.specified || outputOption.value.empty())
        {
            writeError(L"缺少 --output <目标.exe>\n");
            return 2;
        }
        return modifyExeParameters(modifyExeOption.value, parametersOption.value, outputOption.value);
    }

    std::filesystem::path configPath;
    if (configOption.specified)
    {
        if (configOption.value.empty())
        {
            writeError(L"--config 缺少配置文件路径\n");
            return 2;
        }
        configPath = configOption.value;
    }
    else if (arguments.size() == 2 && !isKnownOption(arguments[1]))
    {
        configPath = arguments[1];
    }
    else
    {
        writeError(L"缺少命令或配置文件路径\n用法:\n" + usage(name));
        return 2;
    }

    std::stop_source stopSource;
    activeStopSource.store(&stopSource, std::memory_order_release);
    SetConsoleCtrlHandler(consoleControlHandler, TRUE);
    struct HandlerGuard
    {
        ~HandlerGuard()
        {
            SetConsoleCtrlHandler(consoleControlHandler, FALSE);
            activeStopSource.store(nullptr, std::memory_order_release);
        }
    } guard;

    const PackagerCore::OperationContext context{
        .stopToken = stopSource.get_token(),
        .log = [](const PackagerCore::LogLevel level, const std::wstring_view message)
        {
            (level == PackagerCore::LogLevel::Warning ? writeError : writeOutput)(std::wstring(message) + L"\n");
        },
    };
    const auto result = PackagerCore::packageFromConfigFile(configPath, applicationFilePath, context);
    if (!result)
    {
        writeError(L"打包失败: " + result.error() + L"\n");
        return 1;
    }
    writeOutput(L"打包完成: " + result->outputPath.wstring() + L"\n");
    if (!result->zipError.empty())
    {
        writeError(L"压缩包创建失败: " + result->zipError + L"\n");
        return 3;
    }
    return 0;
}

std::wstring PackagerCli::usage(const std::wstring_view executableName)
{
    const std::wstring prefix = L"  " + std::wstring(executableName);
    return prefix + L" --config <配置文件.json>\n" +
        prefix + L" <配置文件.json>\n" +
        prefix + L" --get-exe-params <源.exe> [--output <参数.json>]\n" +
        prefix + L" --modify-exe <源.exe> --params <参数.json> --output <目标.exe>\n";
}
