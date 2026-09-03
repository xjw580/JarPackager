#include "modify.h"
#include "nativepackageconfig.h"
#include "jarcommon.h"
#include "packagedexe.h"

#define NOMINMAX
#include <Windows.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <source_location>
#include <string>
#include <vector>

namespace
{
    void require(const bool condition,
                 const std::source_location location = std::source_location::current())
    {
        if (!condition)
        {
            std::fprintf(stderr, "require failed at %s:%u\n", location.file_name(), location.line());
            std::abort();
        }
    }

    class TemporaryDirectory
    {
    public:
        TemporaryDirectory()
        {
            static std::atomic_uint64_t sequence{};
            path_ = std::filesystem::temp_directory_path() /
            (L"jar-packager-cli-test-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                std::to_wstring(sequence.fetch_add(1, std::memory_order_relaxed)));
            require(std::filesystem::create_directories(path_));
        }

        ~TemporaryDirectory()
        {
            std::error_code error;
            std::filesystem::remove_all(path_, error);
        }

        [[nodiscard]] const std::filesystem::path& path() const
        {
            return path_;
        }

    private:
        std::filesystem::path path_;
    };

    JarCommon::PackagedExeParameters sampleParameters()
    {
        return {
            .splashShowProgress = true,
            .splashShowProgressText = true,
            .launchTime = 1500,
            .javaVersion = 0x00010011,
            .mainClass = L"com.example.Main",
            .jvmArgs = {L"-Xmx512m"},
            .programArgs = {L"--mode", L"test"},
            .javaPath = L"$ENV{JAVA_HOME}\\bin",
            .jarExtractPath = L"$ENV{TEMP}\\cli-test",
            .splashProgramName = L"CLI测试程序",
            .splashProgramVersion = L"1.0.0",
            .launchMode = JarCommon::LaunchMode::DirectJVM,
        };
    }

    void writePackagedExeFixture(const std::filesystem::path& executablePath,
                                 const std::filesystem::path& fixturePath)
    {
        require(std::filesystem::copy_file(executablePath, fixturePath));
        const std::string jarData = "JAR-CONTENT";
        const JarCommon::PackagedExeLayout layout{
            .jarOffset = std::filesystem::file_size(fixturePath),
            .jarSize = jarData.size(),
            .splashImageSize = 0,
            .timestamp = 123456789,
        };
        const auto trailer = JarCommon::encodePackagedExeTrailer(layout, sampleParameters());
        require(trailer.has_value());

        std::ofstream fixture(fixturePath, std::ios::binary | std::ios::app);
        require(static_cast<bool>(fixture));
        fixture.write(jarData.data(), static_cast<std::streamsize>(jarData.size()));
        fixture.write(reinterpret_cast<const char*>(trailer->data()), static_cast<std::streamsize>(trailer->size()));
        require(static_cast<bool>(fixture));
    }

    int runCli(const std::filesystem::path& executablePath, const std::vector<std::wstring>& arguments)
    {
        std::wstring commandLine = JarCommon::quoteWindowsCommandLineArgument(executablePath.wstring());
        for (const std::wstring& argument : arguments)
        {
            commandLine += L" " + JarCommon::quoteWindowsCommandLineArgument(argument);
        }

        STARTUPINFOW startupInfo{};
        startupInfo.cb = sizeof(startupInfo);
        startupInfo.dwFlags = STARTF_USESTDHANDLES;
        startupInfo.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        startupInfo.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
        startupInfo.hStdError = GetStdHandle(STD_ERROR_HANDLE);
        PROCESS_INFORMATION processInfo{};
        require(CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                               executablePath.parent_path().c_str(), &startupInfo, &processInfo));
        CloseHandle(processInfo.hThread);
        require(WaitForSingleObject(processInfo.hProcess, 30000) == WAIT_OBJECT_0);
        DWORD exitCode = 0;
        require(GetExitCodeProcess(processInfo.hProcess, &exitCode));
        CloseHandle(processInfo.hProcess);
        return static_cast<int>(exitCode);
    }

    std::string readJarData(const std::filesystem::path& path)
    {
        const auto info = JarCommon::readPackagedExe(path);
        require(info.has_value());
        std::ifstream file(path, std::ios::binary);
        require(static_cast<bool>(file));
        file.seekg(static_cast<std::streamoff>(info->layout.jarOffset));
        std::string data(static_cast<std::size_t>(info->layout.jarSize), '\0');
        file.read(data.data(), static_cast<std::streamsize>(data.size()));
        require(file.gcount() == static_cast<std::streamsize>(data.size()));
        return data;
    }
}

int wmain(const int argc, wchar_t* argv[])
{
    require(argc == 2);
    const std::filesystem::path packagerPath = argv[1];

    TemporaryDirectory directory;
    const std::filesystem::path sourcePath = directory.path() / L"source.exe";
    const std::filesystem::path parametersPath = directory.path() / L"parameters.json";
    const std::filesystem::path modifiedParametersPath = directory.path() / L"modified-parameters.json";
    const std::filesystem::path outputPath = directory.path() / L"modified.exe";
    const std::filesystem::path verificationPath = directory.path() / L"verification.json";
    writePackagedExeFixture(packagerPath, sourcePath);

    require(runCli(packagerPath, {L"--get-exe-params", L"--output", parametersPath.wstring()}) == 2);
    require(runCli(packagerPath, {L"--get-exe-params", sourcePath.wstring(), L"--output", sourcePath.wstring()}) == 2);
    require(JarCommon::readPackagedExe(sourcePath).has_value());
    require(runCli(packagerPath,
                   {L"--get-exe-params", sourcePath.wstring(), L"--output", parametersPath.wstring()}) == 0);

    auto parameters = PackagerCore::loadConfig(parametersPath);
    require(parameters.has_value());
    require(parameters->mainClass == L"com.example.Main");
    require(parameters->jvmArgs == std::vector<std::wstring>{L"-Xmx512m"});
    require(parameters->externalExePath == sourcePath);
    const bool showConsole = !parameters->showConsole;
    parameters->mainClass = L"com.example.ModifiedMain";
    parameters->jvmArgs = {L"-Xmx2g", L"-Dprofile=production"};
    parameters->launchTime = 4200;
    parameters->splashProgramName = L"修改后的程序";
    parameters->showConsole = showConsole;
    require(PackagerCore::saveConfig(modifiedParametersPath, *parameters).has_value());

    require(runCli(packagerPath,
                   {
                       L"--modify-exe", sourcePath.wstring(), L"--params", modifiedParametersPath.wstring(),
                       L"--output", modifiedParametersPath.wstring()
                   }) == 2);
    require(runCli(packagerPath,
                   {
                       L"--modify-exe", sourcePath.wstring(), L"--params", modifiedParametersPath.wstring(),
                       L"--output", outputPath.wstring()
                   }) == 0);
    require(std::filesystem::is_regular_file(outputPath));
    require(readJarData(sourcePath) == readJarData(outputPath));

    const auto modified = JarCommon::readPackagedExe(outputPath);
    require(modified.has_value());
    require(modified->parameters.mainClass == L"com.example.ModifiedMain");
    require(modified->parameters.jvmArgs == std::vector<std::wstring>{L"-Xmx2g", L"-Dprofile=production"});
    require(modified->parameters.launchTime == 4200);
    require(modified->parameters.splashProgramName == L"修改后的程序");
    require(modified->layout.timestamp == 123456789);

    PEModifier modifier(outputPath.wstring());
    require(modifier.loadFile().has_value());
    const auto subsystem = modifier.getCurrentSubsystem();
    require(subsystem.has_value());
    require((subsystem.value() == IMAGE_SUBSYSTEM_WINDOWS_CUI) == showConsole);

    require(runCli(packagerPath,
                   {L"--get-exe-params", outputPath.wstring(), L"--output", verificationPath.wstring()}) == 0);
    const auto verification = PackagerCore::loadConfig(verificationPath);
    require(verification.has_value());
    require(verification->mainClass == L"com.example.ModifiedMain");
    require(verification->showConsole == showConsole);

    parameters->mainClass = L"com.example.InPlaceMain";
    require(PackagerCore::saveConfig(modifiedParametersPath, *parameters).has_value());
    require(runCli(packagerPath,
                   {
                       L"--modify-exe", outputPath.wstring(), L"--params", modifiedParametersPath.wstring(),
                       L"--output", outputPath.wstring()
                   }) == 0);
    require(JarCommon::readPackagedExe(outputPath)->parameters.mainClass == L"com.example.InPlaceMain");

    const std::filesystem::path jarPath = directory.path() / L"input.jar";
    const std::filesystem::path packagedPath = directory.path() / L"packaged.exe";
    {
        std::ofstream jar(jarPath, std::ios::binary);
        jar << "CLI-PACKAGE";
    }
    PackagerCore::PackageConfig packageConfig;
    packageConfig.jarPath = jarPath;
    packageConfig.outputPath = packagedPath;
    packageConfig.mainClass = L"com.example.PackagedMain";
    const std::filesystem::path packageConfigPath = directory.path() / L"package.json";
    require(PackagerCore::saveConfig(packageConfigPath, packageConfig).has_value());
    require(runCli(packagerPath, {L"--config", packageConfigPath.wstring()}) == 0);
    const auto packaged = JarCommon::readPackagedExe(packagedPath);
    require(packaged.has_value());
    require(packaged->parameters.mainClass == L"com.example.PackagedMain");
    require(readJarData(packagedPath) == "CLI-PACKAGE");

    require(runCli(packagerPath, {L"--modify-exe", sourcePath.wstring(), L"--output", outputPath.wstring()}) == 2);
}
