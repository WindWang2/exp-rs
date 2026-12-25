// export_crypto_dialog.h — password input for packing an export directory
// into a sicnu.export-vault/1 vault (GOAL 04 / WP-C). Asks twice, shows a
// strength hint, never persists the password (fields are cleared when the
// dialog closes; nothing is written to settings or logs).
#pragma once

#include "processing/framework/export_archive.h"

#include <QDialog>

class QLabel;
class QLineEdit;
class QPushButton;

class ExportCryptoDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ExportCryptoDialog( QWidget *parent = nullptr );

    /// Pack inputs (source export directory; destination vault file).
    void setSourceDirectory( const QString &dir );
    void setVaultPath( const QString &vaultPath );
    QString sourceDirectory() const;
    QString vaultPath() const;

    /// Current password fields (transient by design — see done()).
    QString password() const;
    QString confirmedPassword() const;
    bool passwordsMatch() const;
    /// Translated strength hint for the current password: 弱 / 中 / 强.
    QString strengthLabel() const;

    /// Runs ExportArchive::packDirectory with the current fields. Public so
    /// the offscreen test drives the exact OK-button path. Returns the raw
    /// result; on failure the dialog shows a warning and stays open.
    sicnu::outputs::ExportArchiveResult runPack();

protected:
    /// 不记忆口令: both password fields are wiped on close.
    void done( int result ) override;

private:
    void updateStrengthHint();
    void updateRunState();

    QLineEdit *m_sourceDir = nullptr;
    QLineEdit *m_vaultPath = nullptr;
    QLineEdit *m_password = nullptr;
    QLineEdit *m_confirm = nullptr;
    QLabel *m_strength = nullptr;
    QLabel *m_hint = nullptr;
    QPushButton *m_packButton = nullptr;
};
