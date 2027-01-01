#include "preferences_dialog.h"
#include "dialog_help_catalog.h"

#include <QTabWidget>
#include <QComboBox>
#include <QLineEdit>
#include <QLabel>
#include <QGroupBox>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QPushButton>
#include <QDialogButtonBox>
#include <QSettings>
#include <QFileDialog>
#include <QSpinBox>
#include <QMessageBox>
#include <QCheckBox>
#include <QScrollArea>

#include <qgscoordinatereferencesystem.h>
#include <qgsproject.h>

namespace {
QScrollArea *scrollablePage( QWidget *page )
{
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable( true );
    scroll->setFrameShape( QFrame::NoFrame );
    scroll->setWidget( page );
    return scroll;
}

bool isAcceptableDefaultCrs( const QString &crsStr )
{
  const QString trimmed = crsStr.trimmed();
  if ( trimmed.isEmpty() )
    return false;
  QgsCoordinateReferenceSystem fromUser;
  if ( fromUser.createFromUserInput( trimmed ) && fromUser.isValid() )
    return true;
  QgsCoordinateReferenceSystem fromAuth;
  if ( ( fromAuth.createFromOgcWmsCrs( trimmed ) || fromAuth.createFromString( trimmed ) )
       && fromAuth.isValid() )
    return true;
  return false;
}

void applyDefaultCrsToProject( const QString &crsStr )
{
  if ( crsStr.trimmed().isEmpty() )
    return;
  if ( !QgsProject::instance() )
    return;
  // Only auto-apply to empty projects so we don't override an existing project's CRS
  // on every preference save; the value still persists for the next new project via loadSettings().
  // If you need to apply to a non-empty project, the user can explicitly change the project CRS elsewhere.
  QgsCoordinateReferenceSystem c;
  if ( c.createFromOgcWmsCrs( crsStr.trimmed() ) || c.createFromString( crsStr.trimmed() ) )
  {
    if ( c.isValid() && QgsProject::instance()->mapLayers().isEmpty() )
      QgsProject::instance()->setCrs( c );
  }
}
} // namespace

#include "dialog_utils.h"
#include "widgets/control_chrome.h"

namespace {
/// Plugin-contributed settings pages, collected before the dialog opens.
QMap<QString, QWidget *> &externalPages()
{
    static QMap<QString, QWidget *> pages;
    return pages;
}
} // namespace

void PreferencesDialog::registerExternalPage( const QString &title, QWidget *page )
{
    if ( title.isEmpty() || !page )
        return;
    externalPages()[title] = page;
}

QWidget *PreferencesDialog::unregisterExternalPage( const QString &title )
{
    auto &pages = externalPages();
    const auto it = pages.constFind( title );
    if ( it == pages.constEnd() )
        return nullptr;
    QWidget *page = it.value();
    pages.erase( it );
    return page;
}

PreferencesDialog::PreferencesDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Preferences"));
    SicnuUi::polishDialog( this, 0 );
    SicnuDialogHelp::applyDialogChrome( this, QStringLiteral( "preferences" ) );

    auto *mainLayout = SicnuUi::makeDialogRootLayout(this);

    m_tabWidget = new QTabWidget(this);
    m_tabWidget->setObjectName( QStringLiteral( "preferencesTabWidget" ) );
    mainLayout->addWidget(m_tabWidget, 1);

    setupGeneralTab();
    setupToolsTab();
    setupOutputsTab();
    setupAboutTab();
    // Plugin-contributed pages last (ExpRS Developer Platform 3.0). The map
    // is CONSUMED: addTab reparents (and the dialog eventually deletes) each
    // page, so a cached pointer here would dangle on the next open. Plugins
    // re-contribute through PluginUiHost whenever they (re)load.
    QMap<QString, QWidget *> pages = externalPages();
    for ( auto it = pages.begin(); it != pages.end(); ++it )
    {
        if ( it.value() )
            m_tabWidget->addTab( scrollablePage( it.value() ), it.key() );
    }
    externalPages().clear();

    auto *buttonBox = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::Apply | QDialogButtonBox::Help, this );
    buttonBox->setObjectName( QStringLiteral( "preferencesButtonBox" ) );
    buttonBox->button( QDialogButtonBox::Ok )->setText( tr( "OK" ) );
    buttonBox->button( QDialogButtonBox::Cancel )->setText( tr( "Cancel" ) );
    buttonBox->button( QDialogButtonBox::Apply )->setText( tr( "Apply" ) );
    buttonBox->button( QDialogButtonBox::Help )->setText( tr( "Help" ) );

    SicnuUi::markPrimary( buttonBox->button( QDialogButtonBox::Ok ) );
    SicnuUi::markSecondary( buttonBox->button( QDialogButtonBox::Cancel ) );
    SicnuUi::markSecondary( buttonBox->button( QDialogButtonBox::Apply ) );
    SicnuUi::markSecondary( buttonBox->button( QDialogButtonBox::Help ) );

    connect(buttonBox, &QDialogButtonBox::accepted, this, &PreferencesDialog::onAccept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttonBox->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, &PreferencesDialog::saveSettings);
    connect( buttonBox, &QDialogButtonBox::helpRequested, this, [this]() {
        SicnuDialogHelp::showToolHelp( this, QStringLiteral( "preferences" ), windowTitle() );
    } );
    mainLayout->addWidget(buttonBox);

    // Tips on key fields (after tabs built)
    SicnuDialogHelp::tip( m_tabWidget, tr( "System-wide tabs such as General / external tool paths / About." ) );
    if ( m_themeCombo )
        SicnuDialogHelp::tip( m_themeCombo, tr( "Interface theme style: light mode or dark mode." ) );
    if ( m_crsCombo )
        SicnuDialogHelp::tip( m_crsCombo, tr( "Default projected CRS for new remote-sensing projects." ) );

    loadSettings();
    // Keep the tab controls and buttons visible while allowing long pages to
    // scroll. Both the initial size and minimum follow the current font/style.
    setMinimumSize( minimumSizeHint() );
    adjustSize();
}

void PreferencesDialog::setupGeneralTab()
{
    auto *tab = new QWidget();
    auto *tabLayout = new QVBoxLayout(tab);
    tabLayout->setContentsMargins( 8, 8, 8, 8 );
    tabLayout->setSpacing( 10 );

    auto *displayGroup = SicnuUi::makeGroup( tab, tr( "Interface and Default CRS" ) );
    auto *displayForm = SicnuUi::makeFormLayout( displayGroup );

    m_uiLanguageCombo = new QComboBox( displayGroup );
    m_uiLanguageCombo->setObjectName( QStringLiteral( "preferencesUiLanguage" ) );
    m_uiLanguageCombo->setAccessibleName( tr( "Interface Language" ) );
    m_uiLanguageCombo->addItem( tr( "Follow system" ), QStringLiteral( "system" ) );
    // Language names remain recognizable when the current UI is unfamiliar.
    m_uiLanguageCombo->addItem( QStringLiteral( "简体中文" ), QStringLiteral( "zh_CN" ) );
    m_uiLanguageCombo->addItem( QStringLiteral( "English" ), QStringLiteral( "en" ) );
    displayForm->addRow( tr( "Interface Language" ), m_uiLanguageCombo );
    auto *languageNotice = new QLabel(
        tr( "Language changes take effect after restarting the application." ), displayGroup );
    languageNotice->setObjectName( QStringLiteral( "preferencesUiLanguageNotice" ) );
    languageNotice->setWordWrap( true );
    displayForm->addRow( languageNotice );
    if ( !qEnvironmentVariable( "SICNU_LANG" ).trimmed().isEmpty() )
    {
        auto *overrideNotice = new QLabel(
            tr( "SICNU_LANG overrides the interface language for this session. The saved preference will apply when the override is removed." ),
            displayGroup );
        overrideNotice->setObjectName( QStringLiteral( "preferencesUiLanguageOverrideNotice" ) );
        overrideNotice->setWordWrap( true );
        displayForm->addRow( overrideNotice );
    }

    m_themeCombo = new QComboBox( displayGroup );
    m_themeCombo->addItem( tr( "Light Theme" ), QStringLiteral( "light" ) );
    m_themeCombo->addItem( tr( "Dark Theme" ), QStringLiteral( "dark" ) );
    SicnuDialogHelp::tip( m_themeCombo, tr( "System interface theme: light mode or dark mode." ) );
    displayForm->addRow( tr( "Interface Theme" ), m_themeCombo );

    m_uiScaleCombo = new QComboBox( displayGroup );
    m_uiScaleCombo->setObjectName( QStringLiteral( "preferencesUiScale" ) );
    m_uiScaleCombo->addItem( tr( "Compact (90%)" ), 0.9 );
    m_uiScaleCombo->addItem( tr( "Standard (100%)" ), 1.0 );
    m_uiScaleCombo->addItem( tr( "Large (125%)" ), 1.25 );
    m_uiScaleCombo->addItem( tr( "Extra Large (150%)" ), 1.5 );
    m_uiScaleCombo->addItem( tr( "Maximum (200%)" ), 2.0 );
    SicnuDialogHelp::tip( m_uiScaleCombo, tr( "Scales text throughout the application; long forms remain scrollable." ) );
    displayForm->addRow( tr( "Text Size" ), m_uiScaleCombo );

    m_crsCombo = new QComboBox( displayGroup );
    m_crsCombo->setObjectName( QStringLiteral( "preferencesCrs" ) );
    m_crsCombo->setSizeAdjustPolicy( QComboBox::AdjustToContents );
    m_crsCombo->addItem( tr("EPSG:4326 - WGS 84 (geographic)"), "EPSG:4326" );
    m_crsCombo->addItem( tr( "EPSG:3857 - WGS 84 / Pseudo-Mercator" ), "EPSG:3857" );
    m_crsCombo->addItem( tr( "EPSG:32649 - WGS 84 / UTM zone 49N" ), "EPSG:32649" );
    m_crsCombo->addItem( tr( "EPSG:32650 - WGS 84 / UTM zone 50N" ), "EPSG:32650" );
    m_crsCombo->addItem( tr( "EPSG:32651 - WGS 84 / UTM zone 51N" ), "EPSG:32651" );
    m_crsCombo->addItem( tr("EPSG:4490 - CGCS2000 (China Geodetic Coordinate System 2000)"), "EPSG:4490" );
    m_crsCombo->setEditable( true );
    SicnuDialogHelp::tip( m_crsCombo, tr( "Default CRS for new remote-sensing projects." ) );
    displayForm->addRow( tr( "Default CRS" ), m_crsCombo );
    tabLayout->addWidget( displayGroup );

    // Logging section
    auto *logGroup = SicnuUi::makeGroup( tab, tr( "Run Log Settings" ) );
    auto *logForm = SicnuUi::makeFormLayout( logGroup );

    m_logToFileCheck = new QCheckBox( tr( "Write log file" ), logGroup );
    SicnuDialogHelp::tip( m_logToFileCheck, tr( "Whether to save system and algorithm run logs to a local disk file." ) );
    logForm->addRow( QString(), m_logToFileCheck );

    m_logFilePathEdit = new QLineEdit( logGroup );
    m_logFilePathEdit->setPlaceholderText( tr( "Full path of the log file..." ) );
    SicnuDialogHelp::tip( m_logFilePathEdit, tr( "Full file path where the log is saved." ) );
    auto *logBrowseBtn = SicnuUi::makeBrowseButton( logGroup, tr( "Browse..." ) );
    connect( logBrowseBtn, &QPushButton::clicked, this, &PreferencesDialog::onBrowseLogPath );
    logForm->addRow( tr( "Log File Path" ), SicnuUi::makeFieldActionRow( m_logFilePathEdit, logBrowseBtn ) );
    tabLayout->addWidget( logGroup );

    tabLayout->addStretch( 1 );

    connect( m_logToFileCheck, &QCheckBox::toggled, this, &PreferencesDialog::onLogToFileToggled );
    onLogToFileToggled( m_logToFileCheck->isChecked() );

    m_tabWidget->addTab( scrollablePage( tab ), tr( "General Settings" ) );
}

void PreferencesDialog::setupToolsTab()
{
    auto *tab = new QWidget();
    auto *tabLayout = new QVBoxLayout( tab );
    tabLayout->setContentsMargins( 8, 8, 8, 8 );
    tabLayout->setSpacing( 10 );

    auto *toolsGroup = SicnuUi::makeGroup( tab, tr( "External Tool Directory Settings" ),
                                           tr( "Specify external command-line tool paths to enable advanced algorithms." ) );
    auto *toolsForm = SicnuUi::makeFormLayout( toolsGroup );

    m_gdalPathEdit = new QLineEdit( toolsGroup );
    m_gdalPathEdit->setPlaceholderText( tr( "GDAL tools directory (containing gdal_translate, gdalwarp, etc.)..." ) );
    SicnuDialogHelp::tip( m_gdalPathEdit, tr( "Path to the GDAL tools directory, used for low-level raster format conversion and reprojection." ) );
    auto *gdalBrowseBtn = SicnuUi::makeBrowseButton( toolsGroup, tr( "Browse..." ) );
    connect( gdalBrowseBtn, &QPushButton::clicked, this, &PreferencesDialog::onBrowseGdalPath );
    toolsForm->addRow( tr( "GDAL Tools Path" ), SicnuUi::makeFieldActionRow( m_gdalPathEdit, gdalBrowseBtn ) );

    m_otbPathEdit = new QLineEdit( toolsGroup );
    m_otbPathEdit->setPlaceholderText( tr( "Orfeo ToolBox application directory..." ) );
    SicnuDialogHelp::tip( m_otbPathEdit, tr( "Orfeo ToolBox directory used by the OTB wrapper algorithms." ) );
    auto *otbBrowseBtn = SicnuUi::makeBrowseButton( toolsGroup, tr( "Browse..." ) );
    connect( otbBrowseBtn, &QPushButton::clicked, this, &PreferencesDialog::onBrowseOtbPath );
    toolsForm->addRow( tr( "OTB Tools Path" ), SicnuUi::makeFieldActionRow( m_otbPathEdit, otbBrowseBtn ) );

    tabLayout->addWidget( toolsGroup );
    tabLayout->addStretch( 1 );

    m_tabWidget->addTab( scrollablePage( tab ), tr( "External Tools" ) );
}

void PreferencesDialog::setupOutputsTab()
{
    // Outputs management (GOAL 05 / WP-E): default download directory +
    // retention configuration. The policy is NOT scheduled anywhere — the
    // CLI/Dock retention evaluation reads these values on an explicit run.
    auto *tab = new QWidget();
    auto *tabLayout = new QVBoxLayout( tab );
    tabLayout->setContentsMargins( 8, 8, 8, 8 );
    tabLayout->setSpacing( 10 );

    auto *downloadGroup = SicnuUi::makeGroup( tab, tr( "Generated Outputs Delivery" ) );
    auto *downloadForm = SicnuUi::makeFormLayout( downloadGroup );

    m_defaultDownloadDirEdit = new QLineEdit( downloadGroup );
    m_defaultDownloadDirEdit->setObjectName( QStringLiteral( "preferencesOutputsDownloadDir" ) );
    m_defaultDownloadDirEdit->setPlaceholderText( tr( "Default directory for exporting generated outputs..." ) );
    SicnuDialogHelp::tip( m_defaultDownloadDirEdit,
                          tr( "Prefill for the outputs panel and CLI export destination prompt." ) );
    auto *dirBrowseBtn = SicnuUi::makeBrowseButton( downloadGroup, tr( "Browse..." ) );
    connect( dirBrowseBtn, &QPushButton::clicked, this, &PreferencesDialog::onBrowseDownloadDir );
    downloadForm->addRow( tr( "Default Download Directory" ),
                          SicnuUi::makeFieldActionRow( m_defaultDownloadDirEdit, dirBrowseBtn ) );
    tabLayout->addWidget( downloadGroup );

    auto *retentionGroup = SicnuUi::makeGroup(
        tab, tr( "Retention Policy" ),
        tr( "Rules used by an explicit retention evaluation (outputs purge). Nothing is deleted automatically." ) );
    auto *retentionForm = SicnuUi::makeFormLayout( retentionGroup );

    m_retentionDaysSpin = new QSpinBox( retentionGroup );
    m_retentionDaysSpin->setObjectName( QStringLiteral( "preferencesOutputsRetentionDays" ) );
    m_retentionDaysSpin->setRange( 0, 3650 );
    m_retentionDaysSpin->setSuffix( tr( " days" ) );
    m_retentionDaysSpin->setSpecialValueText( tr( "Keep forever (no age purge)" ) );
    SicnuDialogHelp::tip( m_retentionDaysSpin,
                          tr( "Temporary and archived outputs older than this are purge candidates. Committed outputs are never auto-deleted." ) );
    retentionForm->addRow( tr( "Keep outputs for" ), m_retentionDaysSpin );

    m_quotaMbSpin = new QSpinBox( retentionGroup );
    m_quotaMbSpin->setObjectName( QStringLiteral( "preferencesOutputsQuotaMb" ) );
    m_quotaMbSpin->setRange( 0, 1024 * 1024 );
    m_quotaMbSpin->setSuffix( QStringLiteral( " MiB" ) );
    m_quotaMbSpin->setSpecialValueText( tr( "Quota off" ) );
    SicnuDialogHelp::tip( m_quotaMbSpin,
                          tr( "Size budget for temporary and archived outputs; oldest are purged first when exceeded. 0 disables the quota." ) );
    retentionForm->addRow( tr( "Storage quota" ), m_quotaMbSpin );
    tabLayout->addWidget( retentionGroup );

    tabLayout->addStretch( 1 );

    m_tabWidget->addTab( scrollablePage( tab ), tr( "Generated Outputs" ) );
}

void PreferencesDialog::setupAboutTab()
{
    auto *tab = new QWidget();
    auto *layout = new QVBoxLayout(tab);
    layout->setContentsMargins( 16, 16, 16, 16 );
    layout->setSpacing( 10 );

    auto *titleLabel = new QLabel("<h2>SICNU GEO RS</h2>", tab);
    titleLabel->setAlignment(Qt::AlignCenter);
    layout->addWidget(titleLabel);

    auto *versionLabel = new QLabel(tr("Version 1.0.0"), tab);
    versionLabel->setAlignment(Qt::AlignCenter);
    layout->addWidget(versionLabel);

    auto *descLabel = new QLabel(tr("Integrated remote-sensing image processing and spatial analysis platform"), tab);
    descLabel->setAlignment(Qt::AlignCenter);
    layout->addWidget(descLabel);

    auto *buildLabel = new QLabel(tr("Built on the QGIS core engine with external GDAL / OTB algorithm libraries"), tab);
    buildLabel->setAlignment(Qt::AlignCenter);
    layout->addWidget(buildLabel);

    layout->addStretch();

    m_tabWidget->addTab( scrollablePage( tab ), tr( "About" ) );
}

QString PreferencesDialog::theme() const
{
    return m_themeCombo->currentData().toString();
}

void PreferencesDialog::setTheme(const QString &theme)
{
    int index = m_themeCombo->findData(theme);
    if (index >= 0)
        m_themeCombo->setCurrentIndex(index);
}

double PreferencesDialog::uiScale() const
{
    return m_uiScaleCombo->currentData().toDouble();
}

void PreferencesDialog::setUiScale( double scale )
{
    const int index = m_uiScaleCombo->findData( scale );
    if ( index >= 0 )
        m_uiScaleCombo->setCurrentIndex( index );
}

QString PreferencesDialog::uiLanguage() const
{
    return m_uiLanguageCombo->currentData().toString();
}

void PreferencesDialog::setUiLanguage( const QString &language )
{
    const int index = m_uiLanguageCombo->findData( language );
    m_uiLanguageCombo->setCurrentIndex( index >= 0 ? index : 0 );
}

QString PreferencesDialog::defaultCrs() const
{
    const QString data = m_crsCombo->currentData().toString();
    if ( !data.isEmpty() )
        return data;
    return m_crsCombo->currentText().trimmed();
}

void PreferencesDialog::setDefaultCrs(const QString &crs)
{
    int index = m_crsCombo->findData(crs);
    if (index >= 0)
        m_crsCombo->setCurrentIndex(index);
    else
        m_crsCombo->setCurrentText(crs);
}

QString PreferencesDialog::gdalPath() const
{
    return m_gdalPathEdit->text();
}

void PreferencesDialog::setGdalPath(const QString &path)
{
    m_gdalPathEdit->setText(path);
}

QString PreferencesDialog::otbPath() const
{
    return m_otbPathEdit->text();
}

void PreferencesDialog::setOtbPath(const QString &path)
{
    m_otbPathEdit->setText(path);
}

bool PreferencesDialog::logToFile() const
{
    return m_logToFileCheck->isChecked();
}

void PreferencesDialog::setLogToFile(bool enabled)
{
    m_logToFileCheck->setChecked(enabled);
}

QString PreferencesDialog::logFilePath() const
{
    return m_logFilePathEdit->text();
}

void PreferencesDialog::setLogFilePath(const QString &path)
{
    m_logFilePathEdit->setText(path);
}

QString PreferencesDialog::defaultDownloadDir() const
{
    return m_defaultDownloadDirEdit->text();
}

void PreferencesDialog::setDefaultDownloadDir(const QString &path)
{
    m_defaultDownloadDirEdit->setText(path);
}

int PreferencesDialog::retentionDays() const
{
    return m_retentionDaysSpin->value();
}

void PreferencesDialog::setRetentionDays(int days)
{
    m_retentionDaysSpin->setValue(days);
}

int PreferencesDialog::quotaMB() const
{
    return m_quotaMbSpin->value();
}

void PreferencesDialog::setQuotaMB(int mb)
{
    m_quotaMbSpin->setValue(mb);
}

void PreferencesDialog::loadSettings()
{
    QSettings settings;
    setTheme(settings.value("preferences/theme", "light").toString());
    setUiScale(settings.value("preferences/uiScale", 1.0).toDouble());
    setUiLanguage( settings.value( "preferences/uiLanguage", "system" ).toString() );
    setDefaultCrs(settings.value("preferences/defaultCrs", "EPSG:4326").toString());
    setGdalPath(settings.value("tools/gdalPath", "").toString());
    setOtbPath(settings.value("tools/otbPath", "").toString());
    setLogToFile(settings.value("logging/logToFile", false).toBool());
    setLogFilePath(settings.value("logging/logFilePath", "").toString());
    // Outputs management (GOAL 05): defaults 7 days, quota off.
    setDefaultDownloadDir(settings.value("preferences/outputs/defaultDownloadDir", "").toString());
    setRetentionDays(settings.value("preferences/outputs/retentionDays", 7).toInt());
    setQuotaMB(settings.value("preferences/outputs/quotaMB", 0).toInt());
    // Reading preferences must not mutate the live project CRS (#1810/APP-D-1
    // residue). The default CRS is consumed only when the user changes it.
}

void PreferencesDialog::saveSettings()
{
    const QString crs = defaultCrs();
    if ( !isAcceptableDefaultCrs( crs ) )
    {
        QMessageBox::warning(
            this, tr( "Invalid CRS" ),
            tr( "The default CRS \"%1\" is not valid. It was not saved." ).arg( crs ) );
        return;
    }
    QSettings settings;
    settings.setValue("preferences/theme", theme());
    settings.setValue("preferences/uiScale", uiScale());
    settings.setValue( "preferences/uiLanguage", uiLanguage() );
    const QString previousCrs = settings.value("preferences/defaultCrs", "EPSG:4326").toString();
    settings.setValue("preferences/defaultCrs", crs);
    settings.setValue("tools/gdalPath", gdalPath());
    settings.setValue("tools/otbPath", otbPath());
    settings.setValue("logging/logToFile", logToFile());
    settings.setValue("logging/logFilePath", logFilePath());
    settings.setValue("preferences/outputs/defaultDownloadDir", defaultDownloadDir());
    settings.setValue("preferences/outputs/retentionDays", retentionDays());
    settings.setValue("preferences/outputs/quotaMB", quotaMB());
    // Apply to the live project only on an explicit CRS change — saving an
    // unrelated preference must never rewrite the project's CRS.
    if ( crs != previousCrs )
        applyDefaultCrsToProject( crs );
}

void PreferencesDialog::onAccept()
{
    if ( !isAcceptableDefaultCrs( defaultCrs() ) )
    {
        QMessageBox::warning(
            this, tr( "Invalid CRS" ),
            tr( "The default CRS \"%1\" is not valid. It was not saved." ).arg( defaultCrs() ) );
        return;
    }
    saveSettings();
    accept();
}

void PreferencesDialog::onBrowseGdalPath()
{
    QString path = QFileDialog::getExistingDirectory(this, tr("Select GDAL Tools Directory"));
    if (!path.isEmpty())
        m_gdalPathEdit->setText(path);
}

void PreferencesDialog::onBrowseOtbPath()
{
    QString path = QFileDialog::getExistingDirectory(this, tr("Select OTB Tools Directory"));
    if (!path.isEmpty())
        m_otbPathEdit->setText(path);
}

void PreferencesDialog::onBrowseLogPath()
{
    QString path = QFileDialog::getSaveFileName(this, tr("Select Log File"), QString(),
                                                tr("Log files (*.log);;All files (*)"));
    if (!path.isEmpty())
        m_logFilePathEdit->setText(path);
}

void PreferencesDialog::onBrowseDownloadDir()
{
    QString path = QFileDialog::getExistingDirectory(this, tr("Select Default Download Directory"));
    if (!path.isEmpty())
        m_defaultDownloadDirEdit->setText(path);
}

void PreferencesDialog::onLogToFileToggled(bool checked)
{
    m_logFilePathEdit->setEnabled(checked);
}
