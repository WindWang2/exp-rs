#ifndef PREFERENCES_DIALOG_H
#define PREFERENCES_DIALOG_H

#include <QDialog>
#include <QMap>
#include <QString>

#include <vector>

class QTabWidget;
class QComboBox;
class QLineEdit;
class QLabel;
class QCheckBox;
class QSpinBox;
class QWidget;

class PreferencesDialog : public QDialog
{
    Q_OBJECT

public:
    explicit PreferencesDialog(QWidget *parent = nullptr);

    /// ExpRS Developer Platform 3.0: pages contributed by UI plugins. Pages
    /// are registered while plugins load (before the dialog is opened) and
    /// appended as tabs; the dialog takes ownership for its lifetime.
    static void registerExternalPage( const QString &title, QWidget *page );
    /// Drops a cached plugin page registration (reverse path of
    /// registerExternalPage, used when a plugin unloads before the dialog
    /// consumed the page). Returns the widget when it was still cached.
    static QWidget *unregisterExternalPage( const QString &title );

    QString theme() const;
    void setTheme(const QString &theme);
    double uiScale() const;
    void setUiScale( double scale );
    QString uiLanguage() const;
    void setUiLanguage( const QString &language );

    QString defaultCrs() const;
    void setDefaultCrs(const QString &crs);

    QString gdalPath() const;
    void setGdalPath(const QString &path);

    QString otbPath() const;
    void setOtbPath(const QString &path);

    bool logToFile() const;
    void setLogToFile(bool enabled);

    QString logFilePath() const;
    void setLogFilePath(const QString &path);

    // Outputs tab (Outputs management track, GOAL 05 / WP-E). The retention
    // policy is configuration ONLY — nothing here schedules automatic
    // cleanup; surfaces expose explicit "evaluate now" / dry-run actions.
    QString defaultDownloadDir() const;
    void setDefaultDownloadDir(const QString &path);
    int retentionDays() const;
    void setRetentionDays(int days);
    int quotaMB() const;
    void setQuotaMB(int mb);

    void loadSettings();
    void saveSettings();

private slots:
    void onAccept();
    void onBrowseGdalPath();
    void onBrowseOtbPath();
    void onBrowseLogPath();
    void onBrowseDownloadDir();
    void onLogToFileToggled(bool checked);

private:
    void setupGeneralTab();
    void setupToolsTab();
    void setupOutputsTab();
    void setupAboutTab();

    QTabWidget *m_tabWidget;

    // General tab
    QComboBox *m_themeCombo;
    QComboBox *m_uiScaleCombo;
    QComboBox *m_uiLanguageCombo;
    QComboBox *m_crsCombo;

    // Tools tab
    QLineEdit *m_gdalPathEdit;
    QLineEdit *m_otbPathEdit;

    // Logging
    QCheckBox *m_logToFileCheck;
    QLineEdit *m_logFilePathEdit;

    // Outputs tab (generated outputs / retention)
    QLineEdit *m_defaultDownloadDirEdit;
    QSpinBox *m_retentionDaysSpin;
    QSpinBox *m_quotaMbSpin;
};

#endif // PREFERENCES_DIALOG_H
