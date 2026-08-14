/**************************************************************************

Author:肖嘉威

Version:1.0.0

Date:2025/9/13 17:20

Description:

**************************************************************************/


#include <jni.h>
#include "jarcommon.h"
import std;

namespace {
    bool hasSystemProperty(const std::vector<std::wstring> &jvmArgs, const std::wstring_view propertyName) {
        std::wstring prefix = L"-D";
        prefix.append(propertyName);

        return std::ranges::any_of(jvmArgs, [&prefix](const std::wstring &argument) {
            return argument == prefix ||
                   (argument.size() > prefix.size() && argument.starts_with(prefix) &&
                    argument[prefix.size()] == L'=');
        });
    }
}

static std::unordered_map<std::string, unsigned int> getJavaVersionMap() {
    std::unordered_map<std::string, unsigned int> javaVersionMap;
    javaVersionMap["1.1"] = JNI_VERSION_1_1;
    javaVersionMap["1.2"] = JNI_VERSION_1_2;
    javaVersionMap["1.4"] = JNI_VERSION_1_4;
    javaVersionMap["1.6"] = JNI_VERSION_1_6;
    javaVersionMap["1.8"] = JNI_VERSION_1_8;
    javaVersionMap["9"] = JNI_VERSION_9;
    javaVersionMap["10"] = JNI_VERSION_10;
    javaVersionMap["19"] = JNI_VERSION_19;
    javaVersionMap["20"] = JNI_VERSION_20;
    javaVersionMap["21"] = JNI_VERSION_21;
    return javaVersionMap;
}

namespace JarCommon {
    const std::unordered_map<std::string, unsigned int> JAVA_VERSION_MAP = getJavaVersionMap();

    std::vector<std::wstring> withProgramProperties(const std::vector<std::wstring> &jvmArgs,
                                                    const std::wstring_view programName,
                                                    const std::wstring_view programVersion) {
        std::vector<std::wstring> result = jvmArgs;
        if (!hasSystemProperty(jvmArgs, L"program.name")) {
            result.emplace_back(L"-Dprogram.name=" + std::wstring(programName));
        }
        if (!hasSystemProperty(jvmArgs, L"program.version")) {
            result.emplace_back(L"-Dprogram.version=" + std::wstring(programVersion));
        }
        return result;
    }

    std::wstring quoteWindowsCommandLineArgument(const std::wstring_view argument) {
        if (argument.empty()) {
            return L"\"\"";
        }
        if (argument.find_first_of(L" \t\"") == std::wstring_view::npos) {
            return std::wstring(argument);
        }

        std::wstring result{L'\"'};
        size_t backslashCount = 0;
        for (const wchar_t character: argument) {
            if (character == L'\\') {
                ++backslashCount;
            } else if (character == L'\"') {
                result.append(backslashCount * 2 + 1, L'\\');
                result.push_back(character);
                backslashCount = 0;
            } else {
                result.append(backslashCount, L'\\');
                result.push_back(character);
                backslashCount = 0;
            }
        }
        result.append(backslashCount * 2, L'\\');
        result.push_back(L'\"');
        return result;
    }
} // namespace JarCommon