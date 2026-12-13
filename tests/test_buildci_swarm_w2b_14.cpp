/***************************************************************************
  tests/test_buildci_swarm_w2b_14.cpp — Cluster W2b-14 regression case.

  Pins the AppImage OTB payload to the canonical bundle-root layout that
  ToolPathManager recognizes: bin/otbcli plus lib/otb/applications.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "AppImage stages OTB in its canonical bundle layout [F-O-tools-packaging-01-01]", "[buildci][w2b_14][packaging]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "packaging/build-appimage.sh" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "OTB_BUNDLE_DIR=\"$APPDIR/usr/tools/otb\"" ) ) );
  CHECK( script.contains( QStringLiteral( "mkdir -p \"$OTB_BUNDLE_DIR/bin\" \"$OTB_BUNDLE_DIR/lib/otb/applications\"" ) ) );
  CHECK( script.contains( QStringLiteral( "cp -a \"$OTB_SOURCE/bin/otbcli\" \"$OTB_BUNDLE_DIR/bin/\"" ) ) );
  CHECK( script.contains( QStringLiteral( "\"$OTB_SOURCE/lib/otb/applications/.\" \"$OTB_BUNDLE_DIR/lib/otb/applications/\"" ) ) );
  CHECK( script.contains( QStringLiteral( "for _d in \"$OTB_BUNDLE_DIR/bin\" \"$OTB_BUNDLE_DIR/lib\" \"$OTB_BUNDLE_DIR/share/otb\"" ) ) );
  CHECK( script.contains( QStringLiteral( "if [ ! -e \"$OTB_BUNDLE_DIR/bin/otbcli\" ]; then" ) ) );
  CHECK( script.contains( QStringLiteral( "OTB bundle has no lib/otb/applications modules" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "cp -a \"$OTB_SOURCE/bin/otbcli\" \"$APPDIR/usr/tools/otb/\"" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "mkdir -p \"$APPDIR/usr/lib/otb\"" ) ) );
}
