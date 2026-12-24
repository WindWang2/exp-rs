// export_crypto_dialog.cpp — see export_crypto_dialog.h. The password
// lives only in the two QLineEdit fields; it is never logged, written to
// QSettings, or retained beyond done() (QString copies inside Qt cannot be
// zeroized — the documented residual limitation, DECISIONS D-1 note).
#include "export_crypto_dialog.h"

#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

namespace
{

/// Strength hint (提示, not enforcement): length bands + character-class
/// diversity. 0-7 scale; ≥5 强, 3-4 中, else 弱.
int strengthScore( const QString &password )
{
    int score = 0;
    if ( password.size() >= 8 )
        ++score;
    if ( password.size() >= 12 )
        ++score;
    if ( password.size() >= 16 )
        ++score;
    bool hasLower = false;
    bool hasUpper = false;
    bool hasDigit = false;
    bool hasOther = false;
    for ( const QChar ch : password )
    {
        if ( ch.isLower() )
            hasLower = true;
        else if ( ch.isUpper() )
            hasUpper = true;
        else if ( ch.isDigit() )
            hasDigit = true;
        else
            hasOther = true;
    }
    if ( hasLower )
        ++score;
    if ( hasUpper )
        ++score;
    if ( hasDigit )
        ++score;
    if ( hasOther )
        ++score;
    return score;
}

} // namespace

ExportCryptoDialog::ExportCryptoDialog( QWidget *parent )
    : QDialog( parent )
{
    setWindowTitle( tr( "Password-Protected Export Vault" ) );
    setModal( true );
    setMinimumWidth( 420 );

    auto *layout = new QVBoxLayout( this );

    auto *form = new QFormLayout;
    m_sourceDir = new QLineEdit( this );
    m_sourceDir->setPlaceholderText( tr( "Export directory to pack (e.g. an asset export)" ) );
    auto *sourceRow = new QHBoxLayout;
    sourceRow->addWidget( m_sourceDir );
    auto *sourceBrowse = new QPushButton( tr( "Browse…" ), this );
    sourceRow->addWidget( sourceBrowse );
    form->addRow( tr( "Source directory:" ), sourceRow );

    m_vaultPath = new QLineEdit( this );
    m_vaultPath->setPlaceholderText( tr( "Destination .vault file" ) );
    auto *vaultRow = new QHBoxLayout;
    vaultRow->addWidget( m_vaultPath );
    auto *vaultBrowse = new QPushButton( tr( "Browse…" ), this );
    vaultRow->addWidget( vaultBrowse );
    form->addRow( tr( "Vault file:" ), vaultRow );

    m_password = new QLineEdit( this );
    m_password->setEchoMode( QLineEdit::Password );
    m_password->setObjectName( QStringLiteral( "passwordEdit" ) );
    form->addRow( tr( "Password:" ), m_password );

    m_confirm = new QLineEdit( this );
    m_confirm->setEchoMode( QLineEdit::Password );
    m_confirm->setObjectName( QStringLiteral( "confirmPasswordEdit" ) );
    form->addRow( tr( "Confirm password:" ), m_confirm );

    m_strength = new QLabel( this );
    form->addRow( tr( "Strength:" ), m_strength );

    m_hint = new QLabel( this );
    m_hint->setWordWrap( true );
    m_hint->setStyleSheet( QStringLiteral( "color: gray;" ) );
    m_hint->setText( tr(
        "The password encrypts the vault (PBKDF2, 600k rounds). It is never "
        "stored or logged — if it is lost, the vault cannot be opened." ) );
    form->addRow( m_hint );

    layout->addLayout( form );

    auto *buttons = new QDialogButtonBox( this );
    m_packButton = buttons->addButton( tr( "Pack Vault" ), QDialogButtonBox::AcceptRole );
    m_packButton->setObjectName( QStringLiteral( "packVaultButton" ) );
    buttons->addButton( QDialogButtonBox::Cancel );
    // user feedback lives on the button path; runPack() itself stays pure so
    // the offscreen test can drive the exact same code without modal boxes
    connect( buttons, &QDialogButtonBox::accepted, this, [this] {
        const sicnu::outputs::ExportArchiveResult result = runPack();
        if ( result.ok )
        {
            QMessageBox::information(
                this, tr( "Password-Protected Export Vault" ),
                tr( "Vault written (%1 files). The password is not stored anywhere — keep it safe." )
                    .arg( static_cast<qulonglong>( result.entryCount ) ) );
            accept();
        }
        else
        {
            QMessageBox::warning( this, tr( "Password-Protected Export Vault" ),
                                  tr( "Packing failed: %1" )
                                      .arg( QString::fromStdString( result.message ) ) );
        }
    } );
    connect( buttons, &QDialogButtonBox::rejected, this, &QDialog::reject );
    layout->addWidget( buttons );

    connect( m_password, &QLineEdit::textChanged, this, &ExportCryptoDialog::updateStrengthHint );
    connect( m_password, &QLineEdit::textChanged, this, &ExportCryptoDialog::updateRunState );
    connect( m_confirm, &QLineEdit::textChanged, this, &ExportCryptoDialog::updateRunState );
    connect( sourceBrowse, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(
            this, tr( "Select the export directory" ), m_sourceDir->text() );
        if ( !dir.isEmpty() )
            setSourceDirectory( dir );
    } );
    connect( vaultBrowse, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getSaveFileName(
            this, tr( "Select the vault file" ), m_vaultPath->text(),
            tr( "Export vault (*.vault)" ) );
        if ( !path.isEmpty() )
            setVaultPath( path );
    } );

    updateStrengthHint();
    updateRunState();
}

void ExportCryptoDialog::setSourceDirectory( const QString &dir )
{
    m_sourceDir->setText( dir );
}

void ExportCryptoDialog::setVaultPath( const QString &vaultPath )
{
    m_vaultPath->setText( vaultPath );
}

QString ExportCryptoDialog::sourceDirectory() const
{
    return m_sourceDir->text();
}

QString ExportCryptoDialog::vaultPath() const
{
    return m_vaultPath->text();
}

QString ExportCryptoDialog::password() const
{
    return m_password->text();
}

QString ExportCryptoDialog::confirmedPassword() const
{
    return m_confirm->text();
}

bool ExportCryptoDialog::passwordsMatch() const
{
    return m_password->text() == m_confirm->text();
}

QString ExportCryptoDialog::strengthLabel() const
{
    return m_strength->text();
}

void ExportCryptoDialog::updateStrengthHint()
{
    const QString password = m_password->text();
    if ( password.isEmpty() )
    {
        m_strength->setText( tr( "—" ) );
        return;
    }
    const int score = strengthScore( password );
    if ( score >= 5 )
        m_strength->setText( tr( "强 (strong)" ) );
    else if ( score >= 3 )
        m_strength->setText( tr( "中 (medium)" ) );
    else
        m_strength->setText( tr( "弱 (weak)" ) );
}

void ExportCryptoDialog::updateRunState()
{
    const bool ready = !m_sourceDir->text().isEmpty() && !m_vaultPath->text().isEmpty()
                       && !m_password->text().isEmpty() && passwordsMatch();
    m_packButton->setEnabled( ready );
}

sicnu::outputs::ExportArchiveResult ExportCryptoDialog::runPack()
{
    // Precondition (the Pack button enforces it): fields filled, passwords
    // identical. Otherwise returns a default (not-ok) result untouched.
    if ( m_password->text().isEmpty() || !passwordsMatch() )
        return {};
    return sicnu::outputs::ExportArchive::packDirectory(
        m_sourceDir->text().toStdString(), m_vaultPath->text().toStdString(),
        m_password->text().toStdString() );
}

void ExportCryptoDialog::done( int result )
{
    // 不记忆口令: the fields die with the dialog; nothing persists.
    m_password->clear();
    m_confirm->clear();
    QDialog::done( result );
}
