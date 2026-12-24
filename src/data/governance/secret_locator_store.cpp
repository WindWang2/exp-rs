#include "data/governance/secret_locator_store.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>

namespace
{

/// Credential vocabulary matched case-insensitively against query keys.
/// Covers the presigning schemes the import paths actually emit: AWS
/// SigV4 (X-Amz-*), Azure SAS (sig/se/sp/sv/st), GCS signed URLs
/// (X-Goog-*), generic token/key/password shapes.
bool isSecretKey( const QString &key )
{
    const QString lower = key.toLower();
    if ( lower.startsWith( QLatin1String( "x-amz-" ) ) ||
         lower.startsWith( QLatin1String( "x-goog-" ) ) )
        return true;
    static const QStringList exact{
        QStringLiteral( "sig" ), QStringLiteral( "signature" ),
        QStringLiteral( "se" ), QStringLiteral( "sp" ), QStringLiteral( "sv" ),
        QStringLiteral( "st" ), QStringLiteral( "sr" ), QStringLiteral( "sas" ),
        QStringLiteral( "token" ), QStringLiteral( "access_token" ),
        QStringLiteral( "key" ), QStringLiteral( "apikey" ), QStringLiteral( "api_key" ),
        QStringLiteral( "secret" ), QStringLiteral( "password" ), QStringLiteral( "passwd" ),
        QStringLiteral( "credential" ), QStringLiteral( "credentials" ),
        QStringLiteral( "auth" ), QStringLiteral( "authorization" ),
        QStringLiteral( "expires" ), // SAS/presign expiry — part of the signed bundle
    };
    return exact.contains( lower );
}

constexpr QLatin1String kRefParam( "sicnu-ref" );

QString hashKey( const QString &realLocator )
{
    return QString::fromLatin1(
        QCryptographicHash::hash( realLocator.toUtf8(), QCryptographicHash::Sha256 ).toHex() );
}

QJsonObject readStore( const QString &path )
{
    QFile file( path );
    if ( !file.open( QIODevice::ReadOnly ) )
        return {};
    return QJsonDocument::fromJson( file.readAll() ).object();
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
    const QString path = secureStorePath();
    const QString dirPath = QFileInfo( path ).absolutePath();
    QDir().mkpath( dirPath );
    QJsonObject entries = readStore( path );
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
    const QJsonObject entries = readStore( secureStorePath() );
    const QString real = entries.value( key ).toString();
    return real.isEmpty() ? locator : real;
}

} // namespace sicnu::data::secretlocator
