#include "nativepackageconfig.h"

#define NOMINMAX
#include <Windows.h>

#include <charconv>
#include <fstream>
#include <iterator>
#include <limits>
#include <nlohmann/json.hpp>
#include <system_error>

namespace
{
    using Json = nlohmann::json;
    using PackagerCore::PackageConfig;

    std::expected<std::wstring, std::wstring> jsonString(const Json& object, const char* key)
    {
        const auto iterator = object.find(key);
        if (iterator == object.end() || iterator->is_null())
        {
            return std::wstring{};
        }
        if (!iterator->is_string())
        {
            return std::unexpected(std::wstring(L"JSON字段必须是字符串: ") + PackagerCore::fromUtf8(key).value());
        }
        return PackagerCore::fromUtf8(iterator->get_ref<const std::string&>());
    }

    std::expected<std::vector<std::wstring>, std::wstring> jsonStringArray(const Json& object, const char* key)
    {
        const auto iterator = object.find(key);
        if (iterator == object.end() || iterator->is_null())
        {
            return std::vector<std::wstring>{};
        }
        if (!iterator->is_array())
        {
            return std::unexpected(std::wstring(L"JSON字段必须是字符串数组: ") +
                PackagerCore::fromUtf8(key).value());
        }

        std::vector<std::wstring> values;
        values.reserve(iterator->size());
        for (const Json& value : *iterator)
        {
            if (!value.is_string())
            {
                return std::unexpected(std::wstring(L"JSON数组包含非字符串值: ") +
                    PackagerCore::fromUtf8(key).value());
            }
            auto converted = PackagerCore::fromUtf8(value.get_ref<const std::string&>());
            if (!converted)
            {
                return std::unexpected(converted.error());
            }
            values.push_back(std::move(converted.value()));
        }
        return values;
    }

    template <typename Integer>
    std::expected<Integer, std::wstring> jsonStringInteger(const Json& object, const char* key)
    {
        auto value = jsonString(object, key);
        if (!value)
        {
            return std::unexpected(value.error());
        }
        if (value->empty())
        {
            return Integer{};
        }
        auto utf8Value = PackagerCore::toUtf8(*value);
        if (!utf8Value)
        {
            return std::unexpected(utf8Value.error());
        }
        Integer result{};
        const char* begin = utf8Value->data();
        const char* end = begin + utf8Value->size();
        const auto [position, error] = std::from_chars(begin, end, result);
        if (error != std::errc{} || position != end)
        {
            return std::unexpected(std::wstring(L"JSON字段不是有效整数: ") +
                PackagerCore::fromUtf8(key).value());
        }
        return result;
    }

    std::expected<std::string, std::wstring> pathToUtf8(const std::filesystem::path& path)
    {
        return PackagerCore::toUtf8(path.wstring());
    }

    std::expected<std::vector<std::string>, std::wstring> stringsToUtf8(const std::vector<std::wstring>& values)
    {
        std::vector<std::string> converted;
        converted.reserve(values.size());
        for (const std::wstring& value : values)
        {
            auto utf8Value = PackagerCore::toUtf8(value);
            if (!utf8Value)
            {
                return std::unexpected(utf8Value.error());
            }
            converted.push_back(std::move(utf8Value.value()));
        }
        return converted;
    }
}

std::expected<std::string, std::wstring> PackagerCore::toUtf8(const std::wstring_view value)
{
    if (value.empty())
    {
        return std::string{};
    }
    if (value.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
    {
        return std::unexpected(L"文本过长，无法转换为UTF-8");
    }
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()),
                                         nullptr, 0, nullptr, nullptr);
    if (size <= 0)
    {
        return std::unexpected(L"文本包含无效的Unicode字符");
    }
    std::string result(static_cast<std::size_t>(size), '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(),
                            size, nullptr, nullptr) != size)
    {
        return std::unexpected(L"文本转换为UTF-8失败");
    }
    return result;
}

std::expected<std::wstring, std::wstring> PackagerCore::fromUtf8(const std::string_view value)
{
    if (value.empty())
    {
        return std::wstring{};
    }
    if (value.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
    {
        return std::unexpected(L"UTF-8文本过长");
    }
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()),
                                         nullptr, 0);
    if (size <= 0)
    {
        return std::unexpected(L"文本不是有效的UTF-8");
    }
    std::wstring result(static_cast<std::size_t>(size), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(),
                            size) != size)
    {
        return std::unexpected(L"UTF-8文本转换失败");
    }
    return result;
}

std::expected<std::string, std::wstring> PackagerCore::toJson(const PackageConfig& config)
{
    const auto jarPath = pathToUtf8(config.jarPath);
    const auto outputPath = pathToUtf8(config.outputPath);
    const auto jvmArgs = stringsToUtf8(config.jvmArgs);
    const auto programArgs = stringsToUtf8(config.programArgs);
    const auto javaPath = toUtf8(config.javaPath);
    const auto jarExtractPath = toUtf8(config.jarExtractPath);
    const auto mainClass = toUtf8(config.mainClass);
    const auto splashImagePath = pathToUtf8(config.splashImagePath);
    const auto splashProgramName = toUtf8(config.splashProgramName);
    const auto splashProgramVersion = toUtf8(config.splashProgramVersion);
    const auto iconPath = pathToUtf8(config.iconPath);
    const auto externalExePath = pathToUtf8(config.externalExePath);
    if (!jarPath || !outputPath || !jvmArgs || !programArgs || !javaPath || !jarExtractPath || !mainClass ||
        !splashImagePath || !splashProgramName || !splashProgramVersion || !iconPath || !externalExePath)
    {
        return std::unexpected(L"配置包含无法编码为UTF-8的文本");
    }

    std::vector<std::string> zipPaths;
    zipPaths.reserve(config.zipPaths.size());
    for (const std::filesystem::path& path : config.zipPaths)
    {
        auto converted = pathToUtf8(path);
        if (!converted)
        {
            return std::unexpected(converted.error());
        }
        zipPaths.push_back(std::move(converted.value()));
    }

    const Json object{
        {"jarPath", *jarPath},
        {"outputPath", *outputPath},
        {"jvmArgs", *jvmArgs},
        {"programArgs", *programArgs},
        {"javaPath", *javaPath},
        {"jarExtractPath", *jarExtractPath},
        {"launchMode", config.launchMode},
        {"javaVersion", std::to_string(config.javaVersion)},
        {"mainClass", *mainClass},
        {"enableSplash", config.enableSplash},
        {"splashImagePath", *splashImagePath},
        {"splashShowProgress", config.splashShowProgress},
        {"splashShowProgressText", config.splashShowProgressText},
        {"launchTime", std::to_string(config.launchTime)},
        {"splashProgramName", *splashProgramName},
        {"splashProgramVersion", *splashProgramVersion},
        {"iconPath", *iconPath},
        {"showConsole", config.showConsole},
        {"requireAdmin", config.requireAdmin},
        {"externalExePath", *externalExePath},
        {"enableZip", config.enableZip},
        {"zipPaths", zipPaths},
        {"titlePosX", config.titlePosX},
        {"titlePosY", config.titlePosY},
        {"versionPosX", config.versionPosX},
        {"versionPosY", config.versionPosY},
        {"statusPosX", config.statusPosX},
        {"statusPosY", config.statusPosY},
        {"titleFontSizePercent", config.titleFontSizePercent},
        {"versionFontSizePercent", config.versionFontSizePercent},
        {"statusFontSizePercent", config.statusFontSizePercent},
    };
    return object.dump(4) + '\n';
}

std::expected<PackageConfig, std::wstring> PackagerCore::fromJson(const std::string_view jsonText)
{
    try
    {
        const Json object = Json::parse(jsonText);
        if (!object.is_object())
        {
            return std::unexpected(L"配置文件根节点必须是JSON对象");
        }

        const auto jarPath = jsonString(object, "jarPath");
        const auto outputPath = jsonString(object, "outputPath");
        const auto jvmArgs = jsonStringArray(object, "jvmArgs");
        const auto programArgs = jsonStringArray(object, "programArgs");
        const auto javaPath = jsonString(object, "javaPath");
        const auto jarExtractPath = jsonString(object, "jarExtractPath");
        const auto javaVersion = jsonStringInteger<std::uint64_t>(object, "javaVersion");
        const auto mainClass = jsonString(object, "mainClass");
        const auto splashImagePath = jsonString(object, "splashImagePath");
        const auto launchTime = jsonStringInteger<int>(object, "launchTime");
        const auto splashProgramName = jsonString(object, "splashProgramName");
        const auto splashProgramVersion = jsonString(object, "splashProgramVersion");
        const auto iconPath = jsonString(object, "iconPath");
        const auto externalExePath = jsonString(object, "externalExePath");
        const auto zipPathStrings = jsonStringArray(object, "zipPaths");
        if (!jarPath || !outputPath || !jvmArgs || !programArgs || !javaPath || !jarExtractPath || !javaVersion ||
            !mainClass || !splashImagePath || !launchTime || !splashProgramName || !splashProgramVersion || !iconPath ||
            !externalExePath || !zipPathStrings)
        {
            return std::unexpected(L"配置文件包含无效字段");
        }

        PackageConfig config;
        config.jarPath = *jarPath;
        config.outputPath = *outputPath;
        config.jvmArgs = *jvmArgs;
        config.programArgs = *programArgs;
        config.javaPath = *javaPath;
        config.jarExtractPath = *jarExtractPath;
        config.launchMode = object.value("launchMode", 0);
        config.javaVersion = *javaVersion;
        config.mainClass = *mainClass;
        config.enableSplash = object.value("enableSplash", false);
        config.splashImagePath = *splashImagePath;
        config.splashShowProgress = object.value("splashShowProgress", false);
        config.splashShowProgressText = object.value("splashShowProgressText", false);
        config.launchTime = *launchTime;
        config.splashProgramName = *splashProgramName;
        config.splashProgramVersion = *splashProgramVersion;
        config.iconPath = *iconPath;
        config.showConsole = object.value("showConsole", false);
        config.requireAdmin = object.value("requireAdmin", false);
        config.externalExePath = *externalExePath;
        config.enableZip = object.value("enableZip", false);
        config.zipPaths.reserve(zipPathStrings->size());
        for (const std::wstring& path : *zipPathStrings)
        {
            config.zipPaths.emplace_back(path);
        }
        config.titlePosX = object.value("titlePosX", 50.0F);
        config.titlePosY = object.value("titlePosY", 33.0F);
        config.versionPosX = object.value("versionPosX", 50.0F);
        config.versionPosY = object.value("versionPosY", 45.0F);
        config.statusPosX = object.value("statusPosX", 5.0F);
        config.statusPosY = object.value("statusPosY", 85.0F);
        config.titleFontSizePercent = object.value("titleFontSizePercent", 15.0F);
        config.versionFontSizePercent = object.value("versionFontSizePercent", 9.0F);
        config.statusFontSizePercent = object.value("statusFontSizePercent", 5.5F);
        return config;
    }
    catch (const Json::exception& error)
    {
        auto message = fromUtf8(error.what());
        return std::unexpected(L"解析配置JSON失败: " + (message ? *message : std::wstring(L"未知JSON错误")));
    }
}

std::expected<PackageConfig, std::wstring> PackagerCore::loadConfig(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
    {
        return std::unexpected(L"无法打开配置文件: " + path.wstring());
    }
    const std::string data{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    if (!file.good() && !file.eof())
    {
        return std::unexpected(L"读取配置文件失败: " + path.wstring());
    }
    return fromJson(data);
}

std::expected<void, std::wstring> PackagerCore::saveConfig(const std::filesystem::path& path,
                                                           const PackageConfig& config)
{
    const auto json = toJson(config);
    if (!json)
    {
        return std::unexpected(json.error());
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file)
    {
        return std::unexpected(L"无法创建配置文件: " + path.wstring());
    }
    file.write(json->data(), static_cast<std::streamsize>(json->size()));
    if (!file)
    {
        return std::unexpected(L"写入配置文件失败: " + path.wstring());
    }
    return {};
}
