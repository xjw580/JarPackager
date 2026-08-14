#include "jarcommon.h"

#include <cstdlib>
#include <string>
#include <vector>

namespace {
    void require(const bool condition) {
        if (!condition) {
            std::abort();
        }
    }

    void addsProgramPropertiesWhenAbsent() {
        const std::vector<std::wstring> userArgs{L"-Xmx512m"};

        const auto result = JarCommon::withProgramProperties(userArgs, L"示例程序", L"1.2.3");

        const std::vector<std::wstring> expected{
            L"-Xmx512m",
            L"-Dprogram.name=示例程序",
            L"-Dprogram.version=1.2.3"
        };
        require(result == expected);
    }

    void preservesUserPropertyValues() {
        const std::vector<std::wstring> userArgs{
            L"-Dprogram.name=用户名称",
            L"-Dprogram.version=9.9.9"
        };

        const auto result = JarCommon::withProgramProperties(userArgs, L"默认名称", L"1.2.3");

        require(result == userArgs);
    }

    void treatsPropertyWithoutValueAsConfigured() {
        const std::vector<std::wstring> userArgs{
            L"-Dprogram.name",
            L"-Dprogram.version"
        };

        const auto result = JarCommon::withProgramProperties(userArgs, L"默认名称", L"1.2.3");

        require(result == userArgs);
    }

    void quotesJvmArgumentContainingSpaces() {
        const std::wstring argument = L"-Dprogram.name=示例 程序";

        const auto result = JarCommon::quoteWindowsCommandLineArgument(argument);

        require(result == L"\"-Dprogram.name=示例 程序\"");
    }
}

int main() {
    addsProgramPropertiesWhenAbsent();
    preservesUserPropertyValues();
    treatsPropertyWithoutValueAsConfigured();
    quotesJvmArgumentContainingSpaces();
}
