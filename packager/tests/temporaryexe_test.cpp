#include "modify.h"
#include "packagedexe.h"

#include <QCoreApplication>
#include <QTemporaryDir>
#include <QTemporaryFile>

#include <cstdlib>
#include <filesystem>
#include <optional>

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

int main(int argc, char* argv[])
{
    QCoreApplication application(argc, argv);
    QTemporaryDir directory;
    require(directory.isValid());

    const bool verifyPackagedExe = application.arguments().size() > 1;
    const std::filesystem::path sourcePath(
        verifyPackagedExe
            ? application.arguments().at(1).toStdWString()
            : QCoreApplication::applicationFilePath().toStdWString());

    QString temporaryPath;
    {
        QTemporaryFile temporaryFile(directory.filePath(".modified.exe.XXXXXX.tmp"));
        temporaryFile.setAutoRemove(false);
        require(temporaryFile.open());
        temporaryPath = temporaryFile.fileName();
    }

    const std::filesystem::path temporaryExePath(temporaryPath.toStdWString());
    std::optional<JarCommon::PackagedExeParameters> expectedParameters;
    if (verifyPackagedExe)
    {
        const auto source = JarCommon::readPackagedExe(sourcePath);
        require(source.has_value());
        expectedParameters = source->parameters;
        require(JarCommon::rewritePackagedExeParameters(sourcePath, temporaryExePath, *expectedParameters).has_value());
    }
    else
    {
        std::filesystem::copy_file(sourcePath, temporaryExePath, std::filesystem::copy_options::overwrite_existing);
    }

    PEModifier modifier(temporaryPath.toStdWString());
    require(modifier.loadFile().has_value());
    const auto subsystem = modifier.getCurrentSubsystem();
    require(subsystem.has_value());
    require(modifier.setSubsystem(subsystem.value()).has_value());

    if (verifyPackagedExe)
    {
        const auto rewritten = JarCommon::readPackagedExe(temporaryExePath);
        require(rewritten.has_value());
        require(rewritten->parameters == *expectedParameters);
    }
}
