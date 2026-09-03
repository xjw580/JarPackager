#include "modify.h"
#include "packagedexe.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>

#include <Windows.h>
#include <cstdlib>

namespace
{
    void require(const bool condition)
    {
        if (!condition)
        {
            std::abort();
        }
    }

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

    void writePackagedExeFixture(const QString& executablePath, const QString& fixturePath)
    {
        require(QFile::copy(executablePath, fixturePath));

        QFile fixture(fixturePath);
        require(fixture.open(QIODevice::Append));
        const QByteArray jarData("JAR-CONTENT");
        const JarCommon::PackagedExeLayout layout{
            .jarOffset = static_cast<std::uint64_t>(fixture.size()),
            .jarSize = static_cast<std::uint64_t>(jarData.size()),
            .splashImageSize = 0,
            .timestamp = 123456789,
        };
        const auto trailer = JarCommon::encodePackagedExeTrailer(layout, sampleParameters());
        require(trailer.has_value());
        require(fixture.write(jarData) == jarData.size());
        require(fixture.write(reinterpret_cast<const char*>(trailer->data()),
                              static_cast<qint64>(trailer->size())) == static_cast<qint64>(trailer->size()));
    }

    int runCli(const QString& executablePath, const QStringList& arguments)
    {
        QProcess process;
        process.start(executablePath, arguments);
        require(process.waitForStarted());
        require(process.waitForFinished(30000));
        require(process.exitStatus() == QProcess::NormalExit);
        return process.exitCode();
    }

    QJsonObject readJsonObject(const QString& path)
    {
        QFile file(path);
        require(file.open(QIODevice::ReadOnly));
        const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
        require(document.isObject());
        return document.object();
    }

    void writeJsonObject(const QString& path, const QJsonObject& object)
    {
        QFile file(path);
        require(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        const QByteArray data = QJsonDocument(object).toJson(QJsonDocument::Indented);
        require(file.write(data) == data.size());
    }

    QByteArray readJarData(const QString& path)
    {
        const auto info = JarCommon::readPackagedExe(path.toStdWString());
        require(info.has_value());
        QFile file(path);
        require(file.open(QIODevice::ReadOnly));
        require(file.seek(static_cast<qint64>(info->layout.jarOffset)));
        return file.read(static_cast<qint64>(info->layout.jarSize));
    }
}

int main(int argc, char* argv[])
{
    QCoreApplication application(argc, argv);
    require(application.arguments().size() == 2);
    const QString packagerPath = application.arguments().at(1);

    QTemporaryDir directory;
    require(directory.isValid());
    const QString sourcePath = directory.filePath("source.exe");
    const QString parametersPath = directory.filePath("parameters.json");
    const QString modifiedParametersPath = directory.filePath("modified-parameters.json");
    const QString outputPath = directory.filePath("modified.exe");
    const QString verificationPath = directory.filePath("verification.json");
    writePackagedExeFixture(packagerPath, sourcePath);

    require(runCli(packagerPath, {"--get-exe-params", "--output", parametersPath}) == 2);
    require(runCli(packagerPath, {"--get-exe-params", sourcePath, "--output", sourcePath}) == 2);
    require(JarCommon::readPackagedExe(sourcePath.toStdWString()).has_value());
    require(runCli(packagerPath, {"--get-exe-params", sourcePath, "--output", parametersPath}) == 0);
    QJsonObject parameters = readJsonObject(parametersPath);
    require(parameters.value("mainClass").toString() == "com.example.Main");
    require(parameters.value("jvmArgs").toArray() == QJsonArray{"-Xmx512m"});
    require(parameters.value("externalExePath").toString() == sourcePath);
    require(parameters.value("showConsole").isBool());
    require(parameters.value("requireAdmin").isBool());

    const bool showConsole = !parameters.value("showConsole").toBool();
    parameters["mainClass"] = "com.example.ModifiedMain";
    parameters["jvmArgs"] = QJsonArray{"-Xmx2g", "-Dprofile=production"};
    parameters["launchTime"] = QString::number(4200);
    parameters["splashProgramName"] = "修改后的程序";
    parameters["showConsole"] = showConsole;
    writeJsonObject(modifiedParametersPath, parameters);

    require(runCli(packagerPath,
                   {
                       "--modify-exe", sourcePath, "--params", modifiedParametersPath, "--output",
                       modifiedParametersPath
                   }) == 2);
    require(readJsonObject(modifiedParametersPath).value("mainClass").toString() == "com.example.ModifiedMain");
    require(runCli(packagerPath,
                   {"--modify-exe", sourcePath, "--params", modifiedParametersPath, "--output", outputPath}) == 0);
    require(QFile::exists(outputPath));
    require(readJarData(sourcePath) == readJarData(outputPath));

    const auto modified = JarCommon::readPackagedExe(outputPath.toStdWString());
    require(modified.has_value());
    require(modified->parameters.mainClass == L"com.example.ModifiedMain");
    require(modified->parameters.jvmArgs == std::vector<std::wstring>{L"-Xmx2g", L"-Dprofile=production"});
    require(modified->parameters.launchTime == 4200);
    require(modified->parameters.splashProgramName == L"修改后的程序");
    require(modified->layout.timestamp == 123456789);

    PEModifier modifier(outputPath.toStdWString());
    require(modifier.loadFile().has_value());
    const auto subsystem = modifier.getCurrentSubsystem();
    require(subsystem.has_value());
    require((subsystem.value() == IMAGE_SUBSYSTEM_WINDOWS_CUI) == showConsole);

    require(runCli(packagerPath, {"--get-exe-params", outputPath, "--output", verificationPath}) == 0);
    const QJsonObject verification = readJsonObject(verificationPath);
    require(verification.value("mainClass").toString() == "com.example.ModifiedMain");
    require(verification.value("showConsole").toBool() == showConsole);

    parameters["mainClass"] = "com.example.InPlaceMain";
    writeJsonObject(modifiedParametersPath, parameters);
    require(runCli(packagerPath,
                   {"--modify-exe", outputPath, "--params", modifiedParametersPath, "--output", outputPath}) == 0);
    const auto inPlaceModified = JarCommon::readPackagedExe(outputPath.toStdWString());
    require(inPlaceModified.has_value());
    require(inPlaceModified->parameters.mainClass == L"com.example.InPlaceMain");

    require(runCli(packagerPath, {"--modify-exe", sourcePath, "--output", outputPath}) == 2);
}
