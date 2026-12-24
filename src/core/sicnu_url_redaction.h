// sicnu_url_redaction.h — Display-grade credential redaction for URLs embedded
// in free text (X-EN-03-F07). Command lines that carry /vsicurl/ sources can
// embed userinfo or presigning query tokens; before any such line reaches
// processing feedback or a log file, the credential material must be masked.
//
// Header-only over Qt6::Core (same discipline as sicnu_logging.h) so every
// layer — processing, analysis, app — can use it without a new link edge.
//
// This is DISPLAY redaction only: `***` is not resolvable. The persistence-
// layer redaction (resolvable store references) lives in
// data/governance/secret_locator_store.h — a different contract that shares
// only the credential-key vocabulary defined here.
#pragma once

#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QUrlQuery>

namespace sicnu::urlredaction
{

/// True when a URL query key is credential-ish: cloud presigning fields
/// (AWS x-amz-*, Google x-goog-*, Azure SAS se/sp/sv/st/sr/expires) or the
/// generic secret vocabulary. Shared by the display redaction here and the
/// persistence-layer secret detection (secret_locator_store).
inline bool isCredentialKey( const QString &key )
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

namespace detail
{

inline QString redactOneUrl( const QString &urlText )
{
    // A leading /vsicurl/ prefix would make QUrl treat the token as a
    // relative path — parse the bare URL and re-attach the prefix.
    QString prefix;
    QString bare = urlText;
    if ( bare.startsWith( QStringLiteral( "/vsicurl/" ) ) )
    {
        prefix = bare.left( bare.indexOf( QStringLiteral( "http" ) ) );
        bare = bare.mid( prefix.size() );
    }
    QUrl url( bare );
    bool touched = false;
    if ( !url.userInfo().isEmpty() )
    {
        url.setUserInfo( QStringLiteral( "***" ) );
        touched = true;
    }
    const QUrlQuery query( url );
    QList<QPair<QString, QString>> items;
    for ( const auto &[key, value] : query.queryItems() )
    {
        if ( isCredentialKey( key ) && !value.isEmpty() )
        {
            items.append( { key, QStringLiteral( "***" ) } );
            touched = true;
        }
        else
        {
            items.append( { key, value } );
        }
    }
    if ( !touched )
        return urlText;
    QUrlQuery rewritten;
    rewritten.setQueryItems( items );
    url.setQuery( rewritten );
    return prefix + url.toString();
}

} // namespace detail

/// Masks userinfo and credential-ish query values in every URL embedded in
/// @p text (whitespace-separated token scan; /vsicurl/ prefixes survive).
/// Non-URL text passes through unchanged.
inline QString redactLocatorForDisplay( const QString &text )
{
    QString result = text;
    static const QRegularExpression urlLike(
        QStringLiteral( R"regex((?:/vsicurl/)?https?://[^\s"']+)regex" ) );
    QRegularExpressionMatchIterator it = urlLike.globalMatch( text );
    while ( it.hasNext() )
    {
        const QString found = it.next().captured( 0 );
        const QString redacted = detail::redactOneUrl( found );
        if ( redacted != found )
            result.replace( found, redacted );
    }
    return result;
}

} // namespace sicnu::urlredaction
