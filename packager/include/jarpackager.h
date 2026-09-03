#pragma once

#include <QRadioButton>
#include <QtCore/QJsonObject>
#include <QtCore/QString>
#include <QtWidgets/QMainWindow>

#include <expected>
#include <optional>
#include <stop_token>
#include <thread>

#include "jarcommon.h"
#include "packageconfig.h"

class QDragEnterEvent;
class QDropEvent;

QT_BEGIN_NAMESPACE

namespace Ui
{
    class JarPackagerWindow;
}

QT_END_NAMESPACE

class SoftConfig
{
public:
    QString lastSoftConfigPath{};
    int windowX = -1;
    int windowY = -1;
    int windowWidth = -1;
    int windowHeight = -1;
    int lastTabIndex = 0;

    [[nodiscard]] QJsonObject toJson() const;

    void fromJson(const QJsonObject& object);
};

class Packager
{
    Packager() = delete;
    ~Packager() = delete;

public:
    struct PackageResult
    {
        QString outputPath;
        QString zipError;
    };

    static constexpr auto CancellationError = "打包已取消";

    static std::expected<PackageResult, QString>
    packageFromConfigFile(const QString& configPath, const QString& applicationFilePath,
                          std::stop_token stopToken = {});

    static std::expected<PackageResult, QString>
    packageFromConfig(const PackageConfig& config, const QString& applicationFilePath,
                      std::stop_token stopToken = {});

    static std::expected<bool, QString> extractJarInfo(const QString& executablePath, PackageConfig& packageInfo);
};

class JarPackagerWindow final : public QMainWindow
{
    Q_OBJECT

public:
    inline static QString softConfigName = "soft.config";

    explicit JarPackagerWindow(QWidget* parent = nullptr);

    ~JarPackagerWindow() override;

    static void messageHandler(QtMsgType type, const QMessageLogContext& context, const QString& message);

    static JarPackagerWindow* instance;
    static bool openAndSelectFile(const QString& path);

private slots:
    void on_enablSplashCheckBox_stateChanged(int state);
    void on_jarBtn_clicked();
    void on_outBtn_clicked();
    void on_javaPathBtn_clicked();
    void on_loadConfigBtn_clicked();
    void on_saveConfigBtn_clicked();
    void on_saveConfigAsBtn_clicked();
    void on_packageBtn_clicked();
    void on_loadExeBtn_clicked();
    void on_modifyExeBtn_clicked();
    void on_exitExeEditBtn_clicked();
    void on_attachExeAction_triggered();
    void on_splashImageBtn_clicked();
    void on_iconBtn_clicked();
    void on_modeButtonGroup_idToggled(int id, bool checked);
    void on_enableZipCheckBox_stateChanged(int state);
    void on_zipAddPathBtn_clicked();
    void on_zipRemovePathBtn_clicked();
    void on_zipClearPathsBtn_clicked();
    void on_zipBrowseFileBtn_clicked();
    void on_zipBrowseDirBtn_clicked();
    void on_actionLoadConfig_triggered();
    void on_actionSaveConfig_triggered();
    void on_actionSaveConfigAs_triggered();
    void on_actionExit_triggered();
    void on_actionAbout_triggered();
    void on_settingsTab_currentChanged(int index) const;
    void appendLogMessage(const QString& message);

protected:
    void closeEvent(QCloseEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void updateStatus(const QString& message) const;
    void loadExeParameters(const QString& exePath);
    void loadPackageConfig(const QString& filePath);
    void savePackageConfig(const QString& filePath);
    void loadSoftConfig(const QString& filePath);
    void saveSoftConfig(const QString& filePath);
    void updateSplashPreview() const;
    void updateProgramIco() const;
    void setupLogging() const;
    [[nodiscard]] PackageConfig packageConfigFromUi() const;
    void applyPackageConfigToUi(const PackageConfig& config, bool includeFileFields) const;
    void setExeParameterEditMode(bool enabled);

    Ui::JarPackagerWindow* ui;
    QString currentConfigPath;
    bool configChanged = false;
    bool exeParameterEditMode = false;
    std::optional<PackageConfig> suspendedPackageConfig;
    QString suspendedConfigPath;
    bool suspendedConfigChanged = false;
    QMap<int, QRadioButton*> modeMap;
    class QGraphicsScene* splashScene;
    std::jthread packageThread;
};
