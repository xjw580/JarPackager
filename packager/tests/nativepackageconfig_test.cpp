#include "nativepackageconfig.h"

#include <cstdlib>
#include <string>

namespace
{
    void require(const bool condition)
    {
        if (!condition)
        {
            std::abort();
        }
    }
}

int main()
{
    PackagerCore::PackageConfig config;
    config.jarPath = L"C:\\测试\\应用.jar";
    config.outputPath = L"C:\\输出\\应用.exe";
    config.jvmArgs = {L"-Xmx2g", L"-D名称=测试"};
    config.programArgs = {L"--模式", L"生产"};
    config.javaVersion = 0x00010011;
    config.launchTime = 4200;
    config.mainClass = L"com.example.Main";
    config.enableSplash = true;
    config.splashImagePath = L"C:\\图片\\启动.jpg";
    config.enableZip = true;
    config.zipPaths = {L"配置", L"说明.txt"};
    config.titlePosX = 45.5F;

    const auto json = PackagerCore::toJson(config);
    require(json.has_value());
    require(json->find("\\u") == std::string::npos);
    require(json->find("\"javaVersion\": \"65553\"") != std::string::npos);

    const auto decoded = PackagerCore::fromJson(*json);
    require(decoded.has_value());
    require(decoded->jarPath == config.jarPath);
    require(decoded->jvmArgs == config.jvmArgs);
    require(decoded->programArgs == config.programArgs);
    require(decoded->javaVersion == config.javaVersion);
    require(decoded->launchTime == config.launchTime);
    require(decoded->zipPaths == config.zipPaths);
    require(decoded->titlePosX == config.titlePosX);

    const auto defaults = PackagerCore::fromJson("{}");
    require(defaults.has_value());
    require(defaults->titlePosX == 50.0F);
    require(defaults->statusFontSizePercent == 5.5F);

    require(!PackagerCore::fromJson(R"({"javaVersion": 17})").has_value());
    require(!PackagerCore::fromJson(R"({"jvmArgs": ["-Xmx1g", 1]})").has_value());
}
