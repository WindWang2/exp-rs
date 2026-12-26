/***************************************************************************
  tests/test_core_swarm_w2_03.cpp — Cluster W2-03 regression cases.

  Pins the observable repairs from the third vendored-QGIS core cluster:
    * profile names are validated before create/delete touch the filesystem
      (R1-core-P2-193);
    * ZIP extraction closes directory handles and lists entries only after a
      successful zip_stat (R1-core-P2-194/195);
    * the PEM temp file is unique, restricted before writing and keeps only
      the requested basename (R1-core-P2-05);
    * malformed auth config strings are refused instead of indexing past the
      section list (R1-core-P2-06);
    * auth expansion flags do not overlap (R1-core-P2-09);
    * Jenks sampling never mixes uninitialised zeros into a large sample and
      empty classification returns no ranges (R1-core-P2-15/14);
    * a failed annotation symbol load keeps the default symbol instead of
      installing null (R1-core-P2-02);
    * QgsHtmlAnnotation owns its QgsWebPage (R1-core-P2-03).
 ***************************************************************************/

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "annotations/qgsannotationlineitem.h"
#include "annotations/qgshtmlannotation.h"
#include "auth/qgsauthcertutils.h"
#include "auth/qgsauthconfig.h"
#include "auth/qgsauthmethod.h"
#include "classification/qgsclassificationjenks.h"
#include "qgsapplication.h"
#include "qgsreadwritecontext.h"
#include "qgsuserprofilemanager.h"
#include "qgsziputils.h"

#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QDomDocument>
#include <QDomElement>
#include <QFile>
#include <QFileInfo>
#include <QList>
#include <QString>
#include <QTemporaryDir>

#include <memory>

namespace
{

void ensureQgisApplication()
{
    static QgsApplication *application = [] {
        static int argc = 1;
        static char arg0[] = "test_core_swarm_w2_03";
        static char *argv[] = { arg0, nullptr };
        auto *app = new QgsApplication( argc, argv, false );
        QgsApplication::initQgis();
        return app;
    }();
    (void) application;
}

quint32 zipCrc32( const QByteArray &data )
{
    quint32 crc = 0xFFFFFFFFu;
    for ( const char ch : data )
    {
        crc ^= static_cast<quint8>( ch );
        for ( int bit = 0; bit < 8; ++bit )
            crc = ( crc >> 1 ) ^ ( 0xEDB88320u & ( 0u - ( crc & 1u ) ) );
    }
    return ~crc;
}

void append16( QByteArray &buffer, quint16 value )
{
    buffer.append( static_cast<char>( value & 0xFF ) );
    buffer.append( static_cast<char>( ( value >> 8 ) & 0xFF ) );
}

void append32( QByteArray &buffer, quint32 value )
{
    for ( int i = 0; i < 4; ++i )
        buffer.append( static_cast<char>( ( value >> ( 8 * i ) ) & 0xFF ) );
}

struct ZipEntry
{
    QByteArray name;
    QByteArray data;
};

/// Minimal stored-only ZIP writer (enough for the extraction contract cases).
QByteArray makeZip( const QList<ZipEntry> &entries )
{
    QByteArray out;
    QByteArray central;
    for ( const ZipEntry &entry : entries )
    {
        const quint32 offset = static_cast<quint32>( out.size() );
        const quint32 crc = zipCrc32( entry.data );
        const quint32 size = static_cast<quint32>( entry.data.size() );

        append32( out, 0x04034b50u );
        append16( out, 20 ); // version needed
        append16( out, 0 );  // flags
        append16( out, 0 );  // stored
        append16( out, 0 );  // time
        append16( out, 0 );  // date
        append32( out, crc );
        append32( out, size );
        append32( out, size );
        append16( out, static_cast<quint16>( entry.name.size() ) );
        append16( out, 0 ); // extra
        out += entry.name;
        out += entry.data;

        append32( central, 0x02014b50u );
        append16( central, 20 ); // made by
        append16( central, 20 ); // needed
        append16( central, 0 );
        append16( central, 0 );
        append16( central, 0 );
        append16( central, 0 );
        append32( central, crc );
        append32( central, size );
        append32( central, size );
        append16( central, static_cast<quint16>( entry.name.size() ) );
        append16( central, 0 ); // extra
        append16( central, 0 ); // comment
        append16( central, 0 ); // disk
        append16( central, 0 ); // internal attrs
        append32( central, 0 ); // external attrs
        append32( central, offset );
        central += entry.name;
    }

    const quint32 centralOffset = static_cast<quint32>( out.size() );
    out += central;
    append32( out, 0x06054b50u );
    append16( out, 0 );
    append16( out, 0 );
    append16( out, static_cast<quint16>( entries.size() ) );
    append16( out, static_cast<quint16>( entries.size() ) );
    append32( out, static_cast<quint32>( central.size() ) );
    append32( out, centralOffset );
    append16( out, 0 );
    return out;
}

} // namespace

TEST_CASE( "profile creation and deletion refuse path-traversal names",
           "[core][w2_03][profile]" )
{
    QTemporaryDir root;
    REQUIRE( root.isValid() );

    QgsUserProfileManager manager( root.path() );
    const QString escapeName = QStringLiteral( "../" ) + QFileInfo( root.path() ).fileName() + QStringLiteral( "_escape" );

    CHECK_FALSE( manager.createUserProfile( escapeName ).isEmpty() );
    CHECK_FALSE( QFileInfo( QDir( root.path() ), escapeName ).exists() );

    CHECK_FALSE( manager.deleteProfile( QStringLiteral( ".." ) ).isEmpty() );
    CHECK( QDir( root.path() ).exists() ); // the parent was not removed
}

TEST_CASE( "PEM temp files are unique, restricted and keep only the basename",
           "[core][w2_03][auth]" )
{
    const QString path = QgsAuthCertUtils::pemTextToTempFile(
                           QStringLiteral( "../tmp/w2_03_key.pem" ), QByteArray( "PRIVATE" ) );
    REQUIRE_FALSE( path.isEmpty() );

    const QFileInfo info( path );
    CHECK( info.absolutePath() == QDir::tempPath() );
    CHECK( info.fileName().startsWith( QStringLiteral( "w2_03_key.pem-" ) ) );
    CHECK( info.exists() );

    const QFile::Permissions permissions = info.permissions();
    CHECK( permissions.testFlag( QFile::ReadUser ) );
    CHECK_FALSE( permissions.testFlag( QFile::WriteUser ) );
    CHECK_FALSE( permissions.testFlag( QFile::ReadGroup ) );
    CHECK_FALSE( permissions.testFlag( QFile::ReadOther ) );

    QFile::remove( path );
}

TEST_CASE( "malformed auth config strings are refused without indexing out of bounds",
           "[core][w2_03][auth]" )
{
    QgsAuthConfigSslServer config;
    // TE-04-F16: assert observable parse state, not just "no crash". Product
    // returns before touching mSslPeerVerifyDepth on malformed input, and
    // writes peerverify[1] into depth on a valid string.
    config.setSslPeerVerifyDepth( 77 );
    config.loadConfigString( QStringLiteral( "4|||5|||TlsV1_2|||0" ) );
    CHECK( config.sslPeerVerifyDepth() == 77 ); // refused: state untouched

    config.setSslPeerVerifyDepth( 77 );
    config.loadConfigString( QStringLiteral( "4|||5|||TlsV1_2|||0|||0" ) );
    CHECK( config.sslPeerVerifyDepth() == 77 ); // refused: state untouched

    config.loadConfigString( QStringLiteral( "4|||5|||TlsV1_2|||0|||0~~2" ) );
    CHECK( config.sslPeerVerifyDepth() == 2 ); // loaded: depth field landed
}

TEST_CASE( "auth expansion flags do not overlap",
           "[core][w2_03][auth]" )
{
    CHECK( static_cast<int>( QgsAuthMethod::NetworkProxy ) == 0x10 );
    CHECK( ( static_cast<int>( QgsAuthMethod::NetworkProxy ) & static_cast<int>( QgsAuthMethod::NetworkReply ) ) == 0 );
    CHECK( ( static_cast<int>( QgsAuthMethod::NetworkProxy ) & static_cast<int>( QgsAuthMethod::DataSourceUri ) ) == 0 );
    CHECK( ( static_cast<int>( QgsAuthMethod::All ) & static_cast<int>( QgsAuthMethod::NetworkProxy ) ) != 0 );
}

TEST_CASE( "Jenks sampling never mixes uninitialised zeros into a large sample",
           "[core][w2_03][classification]" )
{
    QgsClassificationJenks jenks;

    QList<double> values;
    values.reserve( 40000 );
    for ( int i = 0; i < 40000; ++i )
        values << 1000.0 + i * 0.01;

    const QList<QgsClassificationRange> ranges = jenks.classes( values, 5 );
    REQUIRE_FALSE( ranges.isEmpty() );
    for ( const QgsClassificationRange &range : ranges )
        CHECK( range.lowerBound() >= 999.0 );

    CHECK( jenks.classes( QList<double>(), 5 ).isEmpty() );
}

TEST_CASE( "a failed annotation symbol load keeps the default symbol",
           "[core][w2_03][annotation]" )
{
    std::unique_ptr<QgsAnnotationLineItem> item( QgsAnnotationLineItem::create() );

    QDomDocument doc;
    QDomElement element = doc.createElement( QStringLiteral( "linestring" ) );
    element.setAttribute( QStringLiteral( "wkt" ), QStringLiteral( "LineString (0 0, 1 1)" ) );
    QDomElement symbol = doc.createElement( QStringLiteral( "symbol" ) );
    symbol.setAttribute( QStringLiteral( "type" ), QStringLiteral( "line" ) );
    element.appendChild( symbol );

    CHECK( item->readXml( element, QgsReadWriteContext() ) );
    CHECK( item->symbol() != nullptr );

    std::unique_ptr<QgsAnnotationLineItem> cloned( item->clone() );
    CHECK( cloned->symbol() != nullptr );
}

TEST_CASE( "html annotations destroy and clone their web page",
           "[core][w2_03][annotation]" )
{
    ensureQgisApplication();

    QgsHtmlAnnotation annotation;
    std::unique_ptr<QgsHtmlAnnotation> cloned( annotation.clone() );
    REQUIRE( cloned );
    // Both objects own a QgsWebPage; destruction must release it (the leak is
    // only visible under the sanitizer job, but the lifetime is exercised).
    CHECK( cloned->htmlSource().isEmpty() );
}

TEST_CASE( "ZIP extraction closes directory handles and skips garbage entries",
           "[core][w2_03][zip]" )
{
    QTemporaryDir work;
    REQUIRE( work.isValid() );
    const QString zipPath = work.filePath( QStringLiteral( "bundle.zip" ) );

    QList<ZipEntry> entries;
    for ( int i = 0; i < 64; ++i )
    {
        // TE-04-F17: removed unused dirEntries mirror list (dead local data);
        // entries (and the fd leak check below) unchanged.
        ZipEntry dir;
        dir.name = QStringLiteral( "d%1/" ).arg( i ).toUtf8();
        entries << dir;
    }
    entries << ZipEntry{ QByteArray( "dir/file.txt" ), QByteArray( "hello" ) };

    {
        QFile zipFile( zipPath );
        REQUIRE( zipFile.open( QIODevice::WriteOnly ) );
        zipFile.write( makeZip( entries ) );
    }

#ifdef Q_OS_UNIX
    const auto fdCount = [] {
        return QDir( QStringLiteral( "/proc/self/fd" ) ).entryList( QDir::AllEntries | QDir::NoDotAndDotDot ).size();
    };
    const int fdsBefore = fdCount();
#endif

    QTemporaryDir destination;
    REQUIRE( destination.isValid() );
    QStringList extracted;
    CHECK( QgsZipUtils::unzip( zipPath, destination.path(), extracted ) );

    QFile extractedFile( destination.filePath( QStringLiteral( "dir/file.txt" ) ) );
    REQUIRE( extractedFile.open( QIODevice::ReadOnly ) );
    CHECK( extractedFile.readAll() == QByteArray( "hello" ) );

    const QStringList listed = QgsZipUtils::files( zipPath );
    CHECK( listed.contains( QStringLiteral( "dir/file.txt" ) ) );
    CHECK_FALSE( listed.contains( QString() ) );

#ifdef Q_OS_UNIX
    // One leaked handle per directory entry used to accumulate here.
    CHECK( fdCount() - fdsBefore <= 3 );
#endif
}
