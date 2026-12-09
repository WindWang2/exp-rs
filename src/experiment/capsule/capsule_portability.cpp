// capsule_portability.cpp — see capsule_portability.h.
#include "capsule_portability.h"

#include <QDir>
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

} // namespace sicnu::experiment::capsule
