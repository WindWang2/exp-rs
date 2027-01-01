#include "data/governance/secret_locator_store.h"

#include "core/sicnu_url_redaction.h"

#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>

#include <mutex>

namespace
{

/// Credential vocabulary matched case-insensitively against query keys.
/// Covers the presigning schemes the import paths actually emit: AWS
/// SigV4 (X-Amz-*), Azure SAS (sig/se/sp/sv/st), GCS signed URLs
/// (X-Goog-*), generic token/key/password shapes.
bool isSecretKey( const QString &key )
{
    // Single vocabulary shared with the display redaction
    // (core/sicnu_url_redaction.h) — the two layers must agree on what a
    // credential-ish key is or one masks what the other persists.
    return sicnu::urlredaction::isCredentialKey( key );
}

constexpr QLatin1String kRefParam( "sicnu-ref" );

QString hashKey( const QString &realLocator )
{
    return QString::fromLatin1(
        QCryptographicHash::hash( realLocator.toUtf8(), QCryptographicHash::Sha256 ).toHex() );
}

enum class StoreReadStatus
{
    Ok,
    Missing,
    Failed,
};

std::mutex &secureStoreMutex()
{
    static std::mutex mutex;
    return mutex;
}

/// Missing is a first write. Failed means the file is there but cannot be
/// parsed — callers must not replace it with a one-key document.
StoreReadStatus readStore( const QString &path, QJsonObject *entries )
{
    if ( entries )
        *entries = {};
    if ( !QFileInfo::exists( path ) )
        return StoreReadStatus::Missing;
    QFile file( path );
    if ( !file.open( QIODevice::ReadOnly ) )
        return StoreReadStatus::Failed;
    const QByteArray bytes = file.readAll();
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson( bytes, &error );
    if ( bytes.isEmpty() || error.error != QJsonParseError::NoError || !doc.isObject() )
        return StoreReadStatus::Failed;
    if ( entries )
        *entries = doc.object();
    return StoreReadStatus::Ok;
}

bool writeStore( const QString &path, const QJsonObject &entries )
{
    QSaveFile file( path );
    if ( !file.open( QIODevice::WriteOnly ) )
        return false;
    file.setPermissions( QFile::ReadOwner | QFile::WriteOwner );
    file.write( QJsonDocument( entries ).toJson( QJsonDocument::Compact ) );
    return file.commit();
}

} // namespace

namespace sicnu::data::secretlocator
{

QString secureStorePath()
{
    const QString base = QStandardPaths::writableLocation( QStandardPaths::AppConfigLocation );
    return QDir( base ).filePath( QStringLiteral( "secure-locators.json" ) );
}

bool locatorHasEmbeddedSecret( const QString &locator )
{
    const QUrl url( locator );
    if ( !url.userInfo().isEmpty() )
        return true;
    const QUrlQuery query( url );
    for ( const auto &[key, value] : query.queryItems() )
        if ( isSecretKey( key ) && !value.isEmpty() )
            return true;
    return false;
}

QString redactLocator( const QString &locator, QString *storeKey )
{
    if ( storeKey )
        storeKey->clear();
    if ( !locatorHasEmbeddedSecret( locator ) )
        return locator;

    QUrl url( locator );
    url.setUserInfo( QString() );
    QUrlQuery query( url );
    QList<QPair<QString, QString>> kept;
    for ( const auto &[key, value] : query.queryItems() )
    {
        if ( key == kRefParam )
            continue; // never propagate a pre-existing marker
        if ( isSecretKey( key ) )
            kept.append( { key, QString() } ); // key visible, value stripped
        else
            kept.append( { key, value } );
    }
    const QString key = hashKey( locator );
    kept.append( { kRefParam, key } );
    query.setQueryItems( kept );
    url.setQuery( query );
    if ( storeKey )
        *storeKey = key;
    return url.toString();
}

bool storeSecret( const QString &storeKey, const QString &realLocator )
{
    if ( storeKey.isEmpty() || realLocator.isEmpty() )
        return false;
    const std::lock_guard<std::mutex> lock( secureStoreMutex() );
    const QString path = secureStorePath();
    const QString dirPath = QFileInfo( path ).absolutePath();
    QDir().mkpath( dirPath );
    QJsonObject entries;
    if ( readStore( path, &entries ) == StoreReadStatus::Failed )
    {
        // A torn or corrupt document must not be replaced by only this key.
        qWarning() << "secretlocator: secure store exists but is not valid JSON;"
                   << "refusing to replace it." << path;
        return false;
    }
    entries.insert( storeKey, realLocator );
    return writeStore( path, entries );
}

QString resolveLocator( const QString &locator )
{
    const QUrl url( locator );
    const QUrlQuery query( url );
    const QString key = query.queryItemValue( kRefParam );
    if ( key.isEmpty() )
        return locator;
    const std::lock_guard<std::mutex> lock( secureStoreMutex() );
    const QString path = secureStorePath();
    QJsonObject entries;
    if ( readStore( path, &entries ) == StoreReadStatus::Failed )
    {
        qWarning() << "secretlocator: secure store is unreadable or not a JSON object;"
                   << "credential-bearing locator cannot be resolved."
                   << "Restore or remove" << path;
        return locator;
    }
    const QString real = entries.value( key ).toString();
    if ( real.isEmpty() )
    {
        // #2977: the read side must not fail open silently. The locator
        // still carries its sicnu-ref marker with every credential value
        // stripped — returning it as-is degrades the asset to an
        // unopenable URL with no trace. This happens when the secure store
        // was lost/corrupted or the project was copied across machines.
        // Surface the degradation loudly so users can distinguish a dead
        // remote resource from lost local credentials.
        qWarning() << "secretlocator: secure-store entry missing for sicnu-ref key" << key
                   << "— credential-bearing locator cannot be resolved;"
                   << "the asset will load with credentials stripped."
                   << "Re-import the source or restore" << secureStorePath();
        return locator;
    }
    return real;
}



} // namespace sicnu::data::secretlocator
