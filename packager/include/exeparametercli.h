#pragma once

#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QTextStream>

namespace ExeParameterCli
{
    [[nodiscard]] bool handles(const QStringList& arguments);

    int run(const QStringList& arguments);

    void printUsage(QTextStream& stream, const QString& executableName);
}
