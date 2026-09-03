#include "exeparametercli.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QTextStream>

namespace
{
    bool isHelpArgument(const QString& argument)
    {
        return argument == "-h" || argument == "--help" || argument == "/?";
    }
}

int main(int argc, char* argv[])
{
    QCoreApplication application(argc, argv);
    QCoreApplication::setApplicationName("JAR Packager CLI");
    QCoreApplication::setApplicationVersion("1.0.0");

    const QStringList arguments = QCoreApplication::arguments();
    for (const QString& argument : arguments)
    {
        if (isHelpArgument(argument))
        {
            QTextStream stream(stdout);
            stream << "用法:" << Qt::endl;
            ExeParameterCli::printUsage(stream, "packager-cli.exe");
            return 0;
        }
    }
    if (!ExeParameterCli::handles(arguments))
    {
        QTextStream errorStream(stderr);
        errorStream << "缺少EXE参数操作\n用法:" << Qt::endl;
        ExeParameterCli::printUsage(errorStream, "packager-cli.exe");
        return 2;
    }
    return ExeParameterCli::run(arguments);
}
