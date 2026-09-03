#include "jarpackager.h"

#include <QApplication>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QLineEdit>
#include <QMessageBox>
#include <QMimeData>
#include <QProgressDialog>
#include <QPushButton>
#include <QStatusBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <cstdlib>
#include <optional>
#include <source_location>

namespace
{
    void require(const bool condition,
                 const std::source_location location = std::source_location::current())
    {
        if (!condition)
        {
            qCritical("require failed at %s:%u", location.file_name(), location.line());
            std::abort();
        }
    }
} // namespace

int main(int argc, char* argv[])
{
    QApplication application(argc, argv);
    require(application.arguments().size() == 2);
    const QString iconPath = application.arguments().at(1);
    const QString originalWorkingDirectory = QDir::currentPath();
    QTemporaryDir directory;
    require(directory.isValid());
    require(QDir::setCurrent(directory.path()));

    const QString jarPath = directory.filePath("input.jar");
    QFile jarFile(jarPath);
    require(jarFile.open(QIODevice::WriteOnly));
    require(jarFile.resize(512LL * 1024 * 1024));
    jarFile.close();

    const QString outputPath = directory.filePath("output.exe");
    PackageConfig config;
    config.jarPath = jarPath;
    config.outputPath = outputPath;
    std::optional<std::expected<Packager::PackageResult, QString>> packageResult;
    std::jthread packageThread([&](const std::stop_token stopToken)
    {
        packageResult = Packager::packageFromConfig(config, QCoreApplication::applicationFilePath(), stopToken);
    });

    bool outputCreated = false;
    for (int attempt = 0; attempt < 500; ++attempt)
    {
        if (QFileInfo(outputPath).size() > 0)
        {
            outputCreated = true;
            break;
        }
        QThread::msleep(1);
    }
    require(outputCreated);
    packageThread.request_stop();
    packageThread.join();
    require(packageResult.has_value());
    require(!packageResult.value());
    require(packageResult->error() == Packager::CancellationError);
    require(!QFile::exists(outputPath));

    require(jarFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
    require(jarFile.write("test") == 4);
    jarFile.close();
    const auto successfulResult = Packager::packageFromConfig(config, QCoreApplication::applicationFilePath());
    require(successfulResult.has_value());
    const auto packagedExe = JarCommon::readPackagedExe(outputPath.toStdWString());
    require(packagedExe.has_value());
    require(packagedExe->layout.jarSize == 4);

    {
        JarPackagerWindow dragWindow;
        QMimeData invalidMimeData;
        invalidMimeData.setUrls({QUrl::fromLocalFile(jarPath)});
        QDragEnterEvent invalidDragEvent(QPoint(10, 10), Qt::CopyAction, &invalidMimeData, Qt::LeftButton,
                                         Qt::NoModifier);
        QApplication::sendEvent(&dragWindow, &invalidDragEvent);
        require(!invalidDragEvent.isAccepted());

        QMimeData exeMimeData;
        exeMimeData.setUrls({QUrl::fromLocalFile(outputPath)});
        QDragEnterEvent dragEvent(QPoint(10, 10), Qt::CopyAction, &exeMimeData, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&dragWindow, &dragEvent);
        require(dragEvent.isAccepted());

        QDropEvent dropEvent(QPointF(10, 10), Qt::CopyAction, &exeMimeData, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&dragWindow, &dropEvent);
        require(dropEvent.isAccepted());

        auto* externalExePathEdit = dragWindow.findChild<QLineEdit*>("externalExePathEdit");
        auto* modifyExeButton = dragWindow.findChild<QPushButton*>("modifyExeBtn");
        auto* settingsTab = dragWindow.findChild<QTabWidget*>("settingsTab");
        require(externalExePathEdit != nullptr);
        require(modifyExeButton != nullptr);
        require(settingsTab != nullptr);
        require(externalExePathEdit->text() == QFileInfo(outputPath).absoluteFilePath());
        require(externalExePathEdit->isReadOnly());
        require(modifyExeButton->text() == "保存 EXE 参数");
        require(settingsTab->currentWidget()->objectName() == "exeSettings");
        require(dragWindow.statusBar()->currentMessage() == "已加载EXE参数: output.exe");
        if (const QString screenshotPath = qEnvironmentVariable("JAR_PACKAGER_DRAG_QA_SCREENSHOT");
            !screenshotPath.isEmpty())
        {
            dragWindow.show();
            application.processEvents();
            require(dragWindow.grab().save(screenshotPath));
        }
    }

    require(QFile::remove(outputPath));

    {
        JarPackagerWindow successfulWindow;
        successfulWindow.findChild<QLineEdit*>("jarEdit")->setText(jarPath);
        successfulWindow.findChild<QLineEdit*>("outEdit")->setText(outputPath);
        successfulWindow.findChild<QLineEdit*>("jvmArgsEdit")->setText("-Xmx512m;-Dgui.package=true");
        successfulWindow.findChild<QLineEdit*>("progArgsEdit")->setText("--gui-test");
        successfulWindow.findChild<QLineEdit*>("mainClassEdit")->setText("com.example.GuiMain");
        successfulWindow.findChild<QLineEdit*>("iconPathEdit")->setText(iconPath);

        auto* successfulPackageButton = successfulWindow.findChild<QPushButton*>("packageBtn");
        require(successfulPackageButton != nullptr);

        QTimer closeMessageBoxTimer;
        QObject::connect(&closeMessageBoxTimer, &QTimer::timeout, []
        {
            for (QWidget* widget : QApplication::topLevelWidgets())
            {
                if (auto* messageBox = qobject_cast<QMessageBox*>(widget))
                {
                    messageBox->done(QMessageBox::No);
                }
            }
        });
        closeMessageBoxTimer.start(10);

        successfulPackageButton->click();
        for (int attempt = 0; attempt < 500 && !successfulPackageButton->isEnabled(); ++attempt)
        {
            application.processEvents();
            QThread::msleep(10);
        }

        closeMessageBoxTimer.stop();
        require(successfulPackageButton->isEnabled());
        require(successfulWindow.statusBar()->currentMessage() == "打包完成");
        require(QFile::exists(outputPath));
        const auto guiPackagedExe = JarCommon::readPackagedExe(outputPath.toStdWString());
        require(guiPackagedExe.has_value());
        require(guiPackagedExe->parameters.mainClass == L"com.example.GuiMain");
        require(guiPackagedExe->parameters.jvmArgs ==
            std::vector<std::wstring>{L"-Xmx512m", L"-Dgui.package=true"});
        require(guiPackagedExe->parameters.programArgs == std::vector<std::wstring>{L"--gui-test"});
        require(QFile::remove(outputPath));
    }

    require(jarFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
    require(jarFile.resize(512LL * 1024 * 1024));
    jarFile.close();

    JarPackagerWindow window;
    window.findChild<QLineEdit*>("jarEdit")->setText(jarPath);
    window.findChild<QLineEdit*>("outEdit")->setText(outputPath);

    auto* packageButton = window.findChild<QPushButton*>("packageBtn");
    require(packageButton != nullptr);
    packageButton->click();

    auto* dialog = window.findChild<QProgressDialog*>();
    require(dialog != nullptr);
    QPushButton* cancelButton = nullptr;
    for (auto* button : dialog->findChildren<QPushButton*>())
    {
        if (button->text() == "取消")
        {
            cancelButton = button;
            break;
        }
    }
    require(cancelButton != nullptr);
    if (const QString screenshotPath = qEnvironmentVariable("JAR_PACKAGER_QA_SCREENSHOT");
        !screenshotPath.isEmpty())
    {
        require(dialog->grab().save(screenshotPath));
    }
    cancelButton->click();
    require(window.statusBar()->currentMessage() == "正在取消打包...");

    for (int attempt = 0; attempt < 500 && !packageButton->isEnabled(); ++attempt)
    {
        application.processEvents();
        QThread::msleep(10);
    }

    require(packageButton->isEnabled());
    require(window.statusBar()->currentMessage() == "打包已取消");
    require(!QFile::exists(outputPath));
    require(QDir::setCurrent(originalWorkingDirectory));
}
