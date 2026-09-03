#include "exeparametercli.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>

#include <expected>

#include "exeparametereditor.h"

namespace
{
    struct CommandLineOption
    {
        bool specified = false;
        QString value;
    };

    bool isHelpArgument(const QString& argument)
    {
        return argument == "-h" || argument == "--help" || argument == "/?";
    }

    bool isOption(const QString& argument, const QString& name)
    {
        return argument == name || argument.startsWith(name + "=");
    }

    bool isKnownOptionArgument(const QString& argument)
    {
        return isOption(argument, "--get-exe-params") || isOption(argument, "--modify-exe") ||
            isOption(argument, "--params") || isOption(argument, "--output") || isHelpArgument(argument);
    }

    CommandLineOption commandLineOption(const QStringList& arguments, const QString& name)
    {
        for (int index = 1; index < arguments.size(); ++index)
        {
            const QString& argument = arguments.at(index);
            if (argument == name)
            {
                if (index + 1 >= arguments.size() || isKnownOptionArgument(arguments.at(index + 1)))
                {
                    return {true, {}};
                }
                return {true, arguments.at(index + 1)};
            }
            const QString prefix = name + "=";
            if (argument.startsWith(prefix))
            {
                return {true, argument.mid(prefix.size())};
            }
        }
        return {};
    }

    bool isSamePath(const QString& left, const QString& right)
    {
        const QString normalizedLeft = QDir::cleanPath(QFileInfo(left).absoluteFilePath());
        const QString normalizedRight = QDir::cleanPath(QFileInfo(right).absoluteFilePath());
        return normalizedLeft.compare(normalizedRight, Qt::CaseInsensitive) == 0;
    }

    std::expected<QJsonObject, QString> readJsonObject(const QString& path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
        {
            return std::unexpected(QString("无法打开参数文件: %1").arg(file.errorString()));
        }

        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
        if (parseError.error != QJsonParseError::NoError)
        {
            return std::unexpected(QString("解析参数文件失败: %1").arg(parseError.errorString()));
        }
        if (!document.isObject())
        {
            return std::unexpected("参数文件根节点必须是JSON对象");
        }
        return document.object();
    }

    std::expected<void, QString> writeJsonObject(const QString& path, const QJsonObject& object)
    {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        {
            return std::unexpected(QString("无法创建参数文件: %1").arg(file.errorString()));
        }
        const QByteArray data = QJsonDocument(object).toJson(QJsonDocument::Indented);
        if (file.write(data) != data.size())
        {
            return std::unexpected(QString("写入参数文件失败: %1").arg(file.errorString()));
        }
        return {};
    }

    int getExeParameters(const QString& exePath, const QString& outputPath)
    {
        if (!outputPath.isEmpty() && isSamePath(exePath, outputPath))
        {
            QTextStream(stderr) << "参数JSON输出路径不能与源EXE相同" << Qt::endl;
            return 2;
        }
        const auto config = ExeParameterEditor::readParameters(exePath);
        if (!config)
        {
            QTextStream(stderr) << "读取EXE参数失败: " << config.error() << Qt::endl;
            return 1;
        }

        const QJsonObject parameters = config->toJson();
        if (outputPath.isEmpty())
        {
            QTextStream(stdout) << QString::fromUtf8(QJsonDocument(parameters).toJson(QJsonDocument::Indented));
            return 0;
        }
        if (const auto written = writeJsonObject(outputPath, parameters); !written)
        {
            QTextStream(stderr) << written.error() << Qt::endl;
            return 1;
        }
        QTextStream(stdout) << "EXE参数已写入: " << QFileInfo(outputPath).absoluteFilePath() << Qt::endl;
        return 0;
    }

    int modifyExeParameters(const QString& exePath, const QString& parametersPath, const QString& outputPath)
    {
        if (isSamePath(parametersPath, outputPath))
        {
            QTextStream(stderr) << "目标EXE路径不能与参数JSON相同" << Qt::endl;
            return 2;
        }
        const auto parameters = readJsonObject(parametersPath);
        if (!parameters)
        {
            QTextStream(stderr) << parameters.error() << Qt::endl;
            return 1;
        }

        PackageConfig config;
        config.fromJson(parameters.value());
        if (const auto rewritten = ExeParameterEditor::rewriteParameters(exePath, outputPath, config); !rewritten)
        {
            QTextStream(stderr) << "修改EXE参数失败: " << rewritten.error() << Qt::endl;
            return 1;
        }
        QTextStream(stdout) << "EXE参数修改完成: " << QFileInfo(outputPath).absoluteFilePath() << Qt::endl;
        return 0;
    }
}

bool ExeParameterCli::handles(const QStringList& arguments)
{
    for (int index = 1; index < arguments.size(); ++index)
    {
        if (isOption(arguments.at(index), "--get-exe-params") || isOption(arguments.at(index), "--modify-exe"))
        {
            return true;
        }
    }
    return false;
}

int ExeParameterCli::run(const QStringList& arguments)
{
    const CommandLineOption getParametersOption = commandLineOption(arguments, "--get-exe-params");
    const CommandLineOption modifyExeOption = commandLineOption(arguments, "--modify-exe");
    const CommandLineOption parametersOption = commandLineOption(arguments, "--params");
    const CommandLineOption outputOption = commandLineOption(arguments, "--output");
    if (getParametersOption.specified && modifyExeOption.specified)
    {
        QTextStream(stderr) << "--get-exe-params 与 --modify-exe 不能同时使用" << Qt::endl;
        return 2;
    }
    if (getParametersOption.specified)
    {
        if (getParametersOption.value.isEmpty())
        {
            QTextStream(stderr) << "--get-exe-params 缺少源EXE路径" << Qt::endl;
            return 2;
        }
        if (outputOption.specified && outputOption.value.isEmpty())
        {
            QTextStream(stderr) << "--output 缺少参数JSON输出路径" << Qt::endl;
            return 2;
        }
        return getExeParameters(getParametersOption.value, outputOption.value);
    }
    if (modifyExeOption.specified)
    {
        if (modifyExeOption.value.isEmpty())
        {
            QTextStream(stderr) << "--modify-exe 缺少源EXE路径" << Qt::endl;
            return 2;
        }
        if (!parametersOption.specified || parametersOption.value.isEmpty())
        {
            QTextStream(stderr) << "缺少 --params <参数.json>" << Qt::endl;
            return 2;
        }
        if (!outputOption.specified || outputOption.value.isEmpty())
        {
            QTextStream(stderr) << "缺少 --output <目标.exe>" << Qt::endl;
            return 2;
        }
        return modifyExeParameters(modifyExeOption.value, parametersOption.value, outputOption.value);
    }

    QTextStream(stderr) << "缺少 --get-exe-params 或 --modify-exe" << Qt::endl;
    return 2;
}

void ExeParameterCli::printUsage(QTextStream& stream, const QString& executableName)
{
    stream << "  " << executableName << " --get-exe-params <源.exe> [--output <参数.json>]\n"
        << "  " << executableName << " --modify-exe <源.exe> --params <参数.json> --output <目标.exe>\n";
}
