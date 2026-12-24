// tests/test_r27_t04_export_atomic.cpp — R27-T04 (#1792)
//
// Contract under test: the classification Step-7 export copy
//   1. refuses dest == src (canonical compare) — on HEAD QFile::remove(dest)
//      deleted the SOURCE file before the copy;
//   2. publishes staged-atomically — the copy goes to a staged temp first
//      and renames over the destination (never remove-then-copy), leaving
//      no staging residue.
// The tests drive the dialog-free seam (copyPathTo) directly; the only
// modal is the dest==src warning box, closed by a timed dismisser.
#include <QTemporaryDir>
#include <catch2/catch_test_macros.hpp>

#include "classification/qgsclassificationmainwindow.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QTimer>
#include <QtTest>

#ifndef _WIN32
#include <unistd.h> // POSIX-only fault-injection lane (geteuid guard below)
#endif

namespace
{
  int fake_argc = 1;
  char fake_argv0[] = "test_r27_t04_export_atomic";
  char *fake_argv[] = { fake_argv0, nullptr };

  QApplication *ensureApp()
  {
    if ( !QCoreApplication::instance() )
    {
      qputenv( "QT_QPA_PLATFORM", "offscreen" );
      return new QApplication( fake_argc, fake_argv );
    }
    return static_cast<QApplication *>( QCoreApplication::instance() );
  }

  /// Close any modal widget (the dest==src warning box) so its exec() ends.
  void armModalCloser( int budget = 200 )
  {
    if ( budget <= 0 )
      return;
    QTimer::singleShot( 10, ensureApp(), [budget] {
      if ( QWidget *modal = QApplication::activeModalWidget() )
        modal->close();
      armModalCloser( budget - 1 );
    } );
  }

  void writeFile( const QString &path, const QByteArray &bytes )
  {
    QFile f( path );
    REQUIRE( f.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
    REQUIRE( f.write( bytes ) == bytes.size() );
    f.close();
  }

  QByteArray readFile( const QString &path )
  {
    QFile f( path );
    REQUIRE( f.open( QIODevice::ReadOnly ) );
    return f.readAll();
  }
} // namespace

TEST_CASE( "Export copy refuses dest==src and never deletes the source (#1792)",
           "[classify][export][r27t04]" )
{
  ensureApp();
  QgsClassificationMainWindow w( nullptr );

  const QString src = QDir::temp().filePath( QStringLiteral( "r27t04_export_src.tif" ) );
  const QByteArray sourceBytes( 1024, 'x' );
  writeFile( src, sourceBytes );

  // --- dest == src: refused, source intact --------------------------
  armModalCloser();
  CHECK_FALSE( w.copyPathTo( src, src ) );
  QApplication::processEvents( QEventLoop::AllEvents, 200 );
  CHECK( QFileInfo::exists( src ) );                        // RED on HEAD: removed
  CHECK( readFile( src ) == sourceBytes );

  // --- dest == src via a different spelling (./name): refused --------
  const QString srcDotted = QFileInfo( src ).dir().filePath(
    QStringLiteral( "./" ) + QFileInfo( src ).fileName() );
  armModalCloser();
  CHECK_FALSE( w.copyPathTo( src, srcDotted ) );
  QApplication::processEvents( QEventLoop::AllEvents, 200 );
  CHECK( QFileInfo::exists( src ) );
  CHECK( readFile( src ) == sourceBytes );

  // --- healthy copy to a NEW destination -----------------------------
  const QString dest = QDir::temp().filePath( QStringLiteral( "r27t04_export_dest.tif" ) );
  QFile::remove( dest );
  CHECK( w.copyPathTo( src, dest ) );
  CHECK( QFileInfo::exists( dest ) );
  CHECK( readFile( dest ) == sourceBytes );

  // --- overwrite of an EXISTING destination is atomic ---------------
  // (a failed publish must leave the previous destination intact; here a
  // successful publish replaces it wholesale.)
  const QByteArray updated( 2048, 'y' );
  writeFile( src, updated );
  CHECK( w.copyPathTo( src, dest ) );
  CHECK( readFile( dest ) == updated );

  // No staging leftovers for OUR exports in the target directory (scoped
  // to the dest file's own name pattern — the temp dir is shared).
  const QStringList staging = QFileInfo( dest ).dir().entryList(
    QStringList() << QFileInfo( dest ).fileName() + QStringLiteral( ".tmp-*" ) );
  CHECK( staging.isEmpty() );

  // --- a FAILED staged copy leaves the previous destination intact -----
  // (#2211: success-path-only coverage cannot see a remove-then-copy
  // regression; make the STAGED copy fail and the standing dest bytes must
  // survive unchanged.)
#ifndef _WIN32
  // Root bypasses directory permissions, so the injected failure would not
  // happen there — skip the injection instead of asserting a lie. Windows
  // directory permissions do not deny writes either, so the POSIX-only
  // injection is compiled out there.
  if ( ::geteuid() != 0 )
  {
    QTemporaryDir exportDir;
    REQUIRE( exportDir.isValid() );
    const QString guardedDest = exportDir.filePath( QStringLiteral( "guarded.tif" ) );
    const QByteArray previous( 768, 'p' );
    writeFile( guardedDest, previous );
    const QString guardedSrc = exportDir.filePath( QStringLiteral( "guarded_src.tif" ) );
    writeFile( guardedSrc, QByteArray( 256, 'f' ) );

    // A read-only destination directory makes the staged copy fail (the
    // staged file cannot be created) — the publish never runs.
    QFile::setPermissions( exportDir.path(),
                           QFileDevice::ReadOwner | QFileDevice::ExeOwner );
    CHECK_FALSE( w.copyPathTo( guardedSrc, guardedDest ) );
    QFile::setPermissions( exportDir.path(), QFileDevice::ReadOwner
                                                | QFileDevice::WriteOwner
                                                | QFileDevice::ExeOwner );

    // The previous destination bytes are untouched...
    CHECK( readFile( guardedDest ) == previous );
    // ...and no staging residue survives the failed copy.
    const QStringList residue = QDir( exportDir.path() ).entryList(
      QStringList() << QStringLiteral( "guarded.tif.tmp-*" ) );
    CHECK( residue.isEmpty() );
  }
#endif

  // --- dest == src via a SYMLINKED DIRECTORY: refused ----------------
  // (the R1 S2 scenario: dest's canonical is empty while it does not exist,
  // so only the resolved parent dir catches it).
  QTemporaryDir symTmp;
  REQUIRE( symTmp.isValid() );
  const QString realDir = symTmp.filePath( QStringLiteral( "real" ) );
  const QString linkDir = symTmp.filePath( QStringLiteral( "link" ) );
  REQUIRE( QDir().mkpath( realDir ) );
  REQUIRE( QFile::link( realDir, linkDir ) );
  const QString srcInReal = realDir + QStringLiteral( "/data.tif" );
  const QByteArray realBytes( 512, 'z' );
  writeFile( srcInReal, realBytes );
  const QString destViaLink = linkDir + QStringLiteral( "/data.tif" );
  armModalCloser();
  CHECK_FALSE( w.copyPathTo( srcInReal, destViaLink ) );
  QApplication::processEvents( QEventLoop::AllEvents, 200 );
  CHECK( readFile( srcInReal ) == realBytes ); // never replaced

  QFile::remove( src );
  QFile::remove( dest );
}
