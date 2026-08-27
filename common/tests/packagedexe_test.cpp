#include "packagedexe.h"
#include "modify.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

namespace {
    void require(const bool condition) {
        if (!condition) {
            std::abort();
        }
    }

    JarCommon::PackagedExeParameters sampleParameters() {
        return {
            .splashShowProgress = true,
            .splashShowProgressText = true,
            .launchTime = 3500,
            .javaVersion = 0x00010008,
            .mainClass = L"com.example.主程序",
            .jvmArgs = {L"-Xmx512m", L"-D名称=示例 程序"},
            .programArgs = {L"--模式", L"生产"},
            .javaPath = L"$ENV{JAVA_HOME}\\bin",
            .jarExtractPath = L"$ENV{TEMP}\\示例",
            .splashProgramName = L"示例程序",
            .splashProgramVersion = L"1.2.3",
            .launchMode = JarCommon::LaunchMode::DirectJVM,
            .titlePosX = 48.0f,
            .titlePosY = 31.0f,
            .versionPosX = 52.0f,
            .versionPosY = 46.0f,
            .statusPosX = 6.0f,
            .statusPosY = 88.0f,
            .titleFontSizePercent = 14.0f,
            .versionFontSizePercent = 8.0f,
            .statusFontSizePercent = 5.0f,
        };
    }

    void writeFixture(const std::filesystem::path &path, const JarCommon::PackagedExeParameters &parameters) {
        constexpr std::array<char, 4> exe{'M', 'Z', 'P', 'E'};
        constexpr std::array<char, 5> jar{'J', 'A', 'R', '0', '1'};
        constexpr std::array<char, 3> image{'P', 'N', 'G'};
        const JarCommon::PackagedExeLayout layout{
            .jarOffset = exe.size(),
            .jarSize = jar.size(),
            .splashImageSize = image.size(),
            .timestamp = 123456789,
        };
        const auto trailer = JarCommon::encodePackagedExeTrailer(layout, parameters);
        require(trailer.has_value());

        std::ofstream file(path, std::ios::binary);
        file.write(exe.data(), exe.size());
        file.write(jar.data(), jar.size());
        file.write(image.data(), image.size());
        file.write(reinterpret_cast<const char *>(trailer->data()), static_cast<std::streamsize>(trailer->size()));
    }

    std::vector<char> readPrefix(const std::filesystem::path &path, const std::size_t size) {
        std::vector<char> result(size);
        std::ifstream file(path, std::ios::binary);
        file.read(result.data(), static_cast<std::streamsize>(result.size()));
        require(file.gcount() == static_cast<std::streamsize>(result.size()));
        return result;
    }

    void readsCurrentFormatWithUnicodeParameters(const std::filesystem::path &directory) {
        const auto path = directory / "source.exe";
        const auto parameters = sampleParameters();
        writeFixture(path, parameters);

        const auto result = JarCommon::readPackagedExe(path);

        require(result.has_value());
        require(result->parameters == parameters);
        require(result->layout.jarOffset == 4);
        require(result->layout.jarSize == 5);
        require(result->layout.splashImageSize == 3);
        require(result->layout.timestamp == 123456789);
        require(result->hasSplashImage());
    }

    void rewritesOnlyParametersAndPreservesBinaryData(const std::filesystem::path &directory) {
        const auto source = directory / "rewrite-source.exe";
        const auto output = directory / "rewrite-output.exe";
        writeFixture(source, sampleParameters());
        auto changed = sampleParameters();
        changed.mainClass = L"org.example.Changed";
        changed.jvmArgs = {L"-Xmx2g", L"-D新增参数=值"};
        changed.programArgs = {};
        changed.launchTime = 9000;
        changed.splashProgramName = L"修改后的名称";

        const auto rewriteResult = JarCommon::rewritePackagedExeParameters(source, output, changed);
        const auto parsed = JarCommon::readPackagedExe(output);

        require(rewriteResult.has_value());
        require(parsed.has_value());
        require(parsed->parameters == changed);
        require(parsed->layout.timestamp == 123456789);
        require(readPrefix(source, 12) == readPrefix(output, 12));
    }

    void rejectsInvalidMagic(const std::filesystem::path &directory) {
        const auto path = directory / "invalid.exe";
        writeFixture(path, sampleParameters());
        std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
        file.seekp(-static_cast<std::streamoff>(sizeof(JarCommon::JarFooter)), std::ios::end);
        const unsigned int invalidMagic = 0;
        file.write(reinterpret_cast<const char *>(&invalidMagic), sizeof(invalidMagic));
        file.close();

        require(!JarCommon::readPackagedExe(path).has_value());
    }

    void rejectsInvalidOffsets(const std::filesystem::path &directory) {
        const auto path = directory / "invalid-offset.exe";
        writeFixture(path, sampleParameters());
        std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
        file.seekp(-static_cast<std::streamoff>(sizeof(JarCommon::JarFooter)) +
                       static_cast<std::streamoff>(offsetof(JarCommon::JarFooter, jarSize)),
                   std::ios::end);
        const unsigned long long invalidSize = 999999;
        file.write(reinterpret_cast<const char *>(&invalidSize), sizeof(invalidSize));
        file.close();

        require(!JarCommon::readPackagedExe(path).has_value());
    }

    void rejectsTruncatedFooter(const std::filesystem::path &directory) {
        const auto path = directory / "truncated.exe";
        std::ofstream file(path, std::ios::binary);
        constexpr std::array<char, 4> truncated{'M', 'Z', 'P', 'E'};
        file.write(truncated.data(), truncated.size());
        file.close();

        require(!JarCommon::readPackagedExe(path).has_value());
    }

    void rejectsInvalidLaunchMode(const std::filesystem::path &directory) {
        const auto path = directory / "invalid-mode.exe";
        writeFixture(path, sampleParameters());
        std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
        file.seekp(-static_cast<std::streamoff>(sizeof(JarCommon::JarFooter)) +
                       static_cast<std::streamoff>(offsetof(JarCommon::JarFooter, launchMode)),
                   std::ios::end);
        const auto invalidMode = static_cast<JarCommon::LaunchMode>(99);
        file.write(reinterpret_cast<const char *>(&invalidMode), sizeof(invalidMode));
        file.close();

        require(!JarCommon::readPackagedExe(path).has_value());
    }

    void refusesInPlaceRewrite(const std::filesystem::path &directory) {
        const auto path = directory / "same-path.exe";
        writeFixture(path, sampleParameters());
        const auto before = readPrefix(path, 12);

        require(!JarCommon::rewritePackagedExeParameters(path, path, sampleParameters()).has_value());
        require(readPrefix(path, 12) == before);
        require(JarCommon::readPackagedExe(path).has_value());
    }

    void opensQtStyleTemporaryPath(const std::filesystem::path &executablePath,
                                   const std::filesystem::path &directory) {
        const auto temporaryPath = directory / ".modified.exe.XXXXXX.tmp";
        std::filesystem::copy_file(executablePath, temporaryPath);

        PEModifier nativePathModifier(temporaryPath.wstring());
        require(nativePathModifier.loadFile().has_value());

        std::wstring qtStylePath = temporaryPath.wstring();
        std::ranges::replace(qtStylePath, L'\\', L'/');
        PEModifier qtPathModifier(qtStylePath);
        require(qtPathModifier.loadFile().has_value());
    }
} // namespace

int main(const int argc, char *argv[]) {
    require(argc > 0);
    const auto uniqueSuffix = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" +
                              std::to_string(std::random_device{}());
    const auto directory = std::filesystem::temp_directory_path() / ("jarpackager-packagedexe-test-" + uniqueSuffix);
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);

    readsCurrentFormatWithUnicodeParameters(directory);
    rewritesOnlyParametersAndPreservesBinaryData(directory);
    rejectsInvalidMagic(directory);
    rejectsInvalidOffsets(directory);
    rejectsTruncatedFooter(directory);
    rejectsInvalidLaunchMode(directory);
    refusesInPlaceRewrite(directory);
    opensQtStyleTemporaryPath(std::filesystem::path(argv[0]), directory);

    std::filesystem::remove_all(directory);
}
