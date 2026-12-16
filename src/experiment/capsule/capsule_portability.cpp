// capsule_portability.cpp — see capsule_portability.h.
#include "capsule_portability.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonValue>
#include <QRegularExpression>
#include <QStringList>

namespace sicnu::experiment::capsule
{

namespace
{

QString withForwardSlashes( QString path )
{
    path.replace( QLatin1Char( '\\' ), QLatin1Char( '/' ) );
    return path;
}

QString fileNameOf( const QString &posixPath )
{
    const qsizetype slash = posixPath.lastIndexOf( QLatin1Char( '/' ) );
    return slash >= 0 ? posixPath.mid( slash + 1 ) : posixPath;
}

} // namespace

QString toPortableRef( const QString &path, const QString &workspaceRoot )
{
    // Dot segments are lexical, not workspace membership evidence: clean
    // before the prefix test so `/ws/../etc/passwd` is recognized as OUTSIDE
    // `/ws` instead of minting an escaping `workspace:../etc/passwd` ref.
    const QString normalized = QDir::cleanPath( withForwardSlashes( path ) );
    const QString root = QDir::cleanPath( withForwardSlashes( workspaceRoot ) );
    if ( !root.isEmpty() )
    {
        QString stripped = root;
        while ( stripped.endsWith( QLatin1Char( '/' ) ) && stripped.size() > 1 )
            stripped.chop( 1 );
        if ( !stripped.isEmpty() )
        {
            if ( normalized == stripped )
                return QStringLiteral( "workspace:" );
            if ( normalized.startsWith( stripped + QLatin1Char( '/' ) ) )
            {
                const QString relative = normalized.mid( stripped.length() + 1 );
                if ( !relative.split( QLatin1Char( '/' ) ).contains( QStringLiteral( ".." ) ) )
                    return QStringLiteral( "workspace:" ) + relative;
            }
        }
    }
    // Outside the workspace: the file NAME stays as a human hint; the
    // identity is the digest recorded beside the reference.
    return QStringLiteral( "external:" ) + fileNameOf( normalized );
}

bool isPortableRef( const QString &ref )
{
    return ref.startsWith( QLatin1String( "workspace:" ) )
           || ref.startsWith( QLatin1String( "external:" ) );
}


namespace
{

bool looksMachineLocalAbsolutePath( const QString &value )
{
    if ( value.startsWith( QLatin1Char( '/' ) ) )
        return true;
    if ( value.startsWith( QLatin1String( "\\\\" ) ) )
        return true;
    static const QRegularExpression drivePattern{ QStringLiteral( "^[A-Za-z]:[\\\\/]" ) };
    return drivePattern.match( value ).hasMatch();
}

QJsonValue portableJsonValueRef( const QJsonValue &value, const QString &workspaceRoot );

QJsonArray portableJsonArrayRefs( const QJsonArray &array, const QString &workspaceRoot )
{
    QJsonArray out;
    for ( const QJsonValue &item : array )
        out.append( portableJsonValueRef( item, workspaceRoot ) );
    return out;
}

QJsonValue portableJsonValueRef( const QJsonValue &value, const QString &workspaceRoot )
{
    if ( value.isObject() )
        return portableJsonObjectRefs( value.toObject(), workspaceRoot );
    if ( value.isArray() )
        return portableJsonArrayRefs( value.toArray(), workspaceRoot );
    if ( value.isString() && looksMachineLocalAbsolutePath( value.toString() ) )
        return toPortableRef( value.toString(), workspaceRoot );
    return value;
}

} // namespace

QJsonObject portableJsonObjectRefs( const QJsonObject &object, const QString &workspaceRoot )
{
    QJsonObject out;
    for ( auto it = object.constBegin(); it != object.constEnd(); ++it )
        out.insert( it.key(), portableJsonValueRef( it.value(), workspaceRoot ) );
    return out;
}

} // namespace sicnu::experiment::capsule
