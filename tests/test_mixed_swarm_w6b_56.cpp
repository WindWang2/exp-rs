/***************************************************************************
  tests/test_mixed_swarm_w6b_56.cpp — Cluster W6b-56 regression cases.

  Residual vendored/build hygiene contracts: modern bison diagnostics, visible
  ANTIGRAVITY ownership of local vendored hunks, and retirement of unsupported
  legacy CMake seams that must not be resurrected as silent traps.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

namespace
{
QString sourceRoot()
{
  return QString::fromUtf8( CMAKE_SOURCE_DIR );
}

QString sourcePath( const QString &relativePath )
{
  return QDir( sourceRoot() ).filePath( relativePath );
}

QString sourceText( const QString &relativePath )
{
  QFile file( sourcePath( relativePath ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return QString();
  return QString::fromUtf8( file.readAll() );
}

void checkMarkerFile( const char *path, const int minimumMarkers )
{
  const QString relativePath = QString::fromUtf8( path );
  CAPTURE( relativePath );
  const QString text = sourceText( relativePath );
  REQUIRE_FALSE( text.isEmpty() );
  CHECK( text.count( QStringLiteral( "ANTIGRAVITY:" ) ) >= minimumMarkers );
}
}

TEST_CASE( "bison grammars use modern verbose parse errors [F-VD-core-01-04]",
           "[vendored][w6b_56][parser]" )
{
  const QString expressionParser = sourceText( QStringLiteral( "src/core/qgsexpressionparser.yy" ) );
  const QString sqlParser = sourceText( QStringLiteral( "src/core/qgssqlstatementparser.yy" ) );
  REQUIRE_FALSE( expressionParser.isEmpty() );
  REQUIRE_FALSE( sqlParser.isEmpty() );

  CHECK( expressionParser.contains( QStringLiteral( "%define parse.error verbose" ) ) );
  CHECK( sqlParser.contains( QStringLiteral( "%define parse.error verbose" ) ) );
  CHECK_FALSE( expressionParser.contains( QStringLiteral( "%error-verbose" ) ) );
  CHECK_FALSE( sqlParser.contains( QStringLiteral( "%error-verbose" ) ) );
}

TEST_CASE( "every vendored gui local hunk carries an ANTIGRAVITY marker [F-VD-gui-02-01]",
           "[vendored][w6b_56][gui]" )
{
  checkMarkerFile( "src/gui/layertree/qgslayertreemapcanvasbridge.cpp", 8 );
  checkMarkerFile( "src/gui/layertree/qgslayertreemapcanvasbridge.h", 4 );
  checkMarkerFile( "src/gui/layout/qgslayoutruler.cpp", 4 );
  checkMarkerFile( "src/gui/layout/qgslayoutruler.h", 1 );
  checkMarkerFile( "src/gui/layout/qgslayoutviewtoolselect.cpp", 13 );
  checkMarkerFile( "src/gui/layout/qgslayoutviewtoolselect.h", 1 );
  checkMarkerFile( "src/gui/maptools/qgsmaptoolcapture.cpp", 8 );
  checkMarkerFile( "src/gui/plot/qgsplotwidget.cpp", 5 );
  checkMarkerFile( "src/gui/pointcloud/qgspointcloudlayersaveasdialog.cpp", 4 );
  checkMarkerFile( "src/gui/processing/qgsprocessingalgorithmdialogbase.cpp", 6 );
  checkMarkerFile( "src/gui/processing/qgsprocessingalgorithmdialogbase.h", 1 );
  checkMarkerFile( "src/gui/processing/qgsprocessingbatchalgorithmdialogbase.cpp", 7 );
  checkMarkerFile( "src/gui/processing/qgsprocessingbatchalgorithmdialogbase.h", 1 );
  checkMarkerFile( "src/gui/processing/qgsprocessingmaplayercombobox.cpp", 1 );
  checkMarkerFile( "src/gui/processing/qgsprocessingoutputdestinationwidget.cpp", 4 );
  checkMarkerFile( "src/gui/processing/qgsprocessingtoolboxmodel.cpp", 5 );
  checkMarkerFile( "src/gui/processing/qgsprocessingtoolboxtreeview.cpp", 1 );
  checkMarkerFile( "src/gui/providers/sensorthings/qgssensorthingssubseteditor.h", 2 );
  checkMarkerFile( "src/gui/raster/qgsrasterattributetablewidget.cpp", 3 );

  const QString batchDialog = sourceText( QStringLiteral( "src/gui/processing/qgsprocessingbatchalgorithmdialogbase.cpp" ) );
  CHECK( batchDialog.contains( QStringLiteral( "ANTIGRAVITY: the task manager owns and may delete the runner, so clear the raw pointer on failure." ) ) );
  CHECK( batchDialog.contains( QStringLiteral( "ANTIGRAVITY: do not start the next step from within the task completion signal" ) ) );

  const QString selectTool = sourceText( QStringLiteral( "src/gui/layout/qgslayoutviewtoolselect.cpp" ) );
  CHECK( selectTool.contains( QStringLiteral( "ANTIGRAVITY: a null layout has an empty selection rather than a dereference." ) ) );
  CHECK( selectTool.contains( QStringLiteral( "ANTIGRAVITY: click hit-testing is skipped when layout replacement has cleared the layout." ) ) );

  const QString rasterWidget = sourceText( QStringLiteral( "src/gui/raster/qgsrasterattributetablewidget.cpp" ) );
  CHECK( rasterWidget.contains( QStringLiteral( "ANTIGRAVITY: saving a new sidecar requires a save dialog, not upstream's open dialog." ) ) );
  CHECK( rasterWidget.contains( QStringLiteral( "ANTIGRAVITY: write to the user-selected path instead of discarding it for the old path." ) ) );
}

TEST_CASE( "unsupported legacy cmake modules stay retired [R1-build-ci-tests-P3-10/R1-build-ci-tests-P3-12/R1-build-ci-tests-P3-13/R1-build-ci-tests-P3-14]",
           "[buildci][w6b_56][cmake]" )
{
  const char *retiredFiles[] = {
    "cmake/FindQGIS.cmake",
    "cmake/VcpkgToolchain.cmake",
    "cmake/DownloadGdalTools.cmake",
    "cmake/PythonMacros.cmake"
  };

  for ( const char *path : retiredFiles )
  {
    const QString relativePath = QString::fromUtf8( path );
    CAPTURE( relativePath );
    CHECK_FALSE( QFile::exists( sourcePath( relativePath ) ) );
  }

  const QString rootCMake = sourceText( QStringLiteral( "CMakeLists.txt" ) );
  REQUIRE_FALSE( rootCMake.isEmpty() );
  CHECK_FALSE( rootCMake.contains( QStringLiteral( "include(FindQGIS)" ) ) );
  CHECK_FALSE( rootCMake.contains( QStringLiteral( "include(VcpkgToolchain)" ) ) );
  CHECK_FALSE( rootCMake.contains( QStringLiteral( "include(DownloadGdalTools)" ) ) );
  CHECK_FALSE( rootCMake.contains( QStringLiteral( "include(PythonMacros)" ) ) );
}

TEST_CASE( "CPack bundle metadata is wired current and upstream qgis baggage stays removed [R1-build-ci-tests-P3-11]",
           "[buildci][w6b_56][cpack]" )
{
  const QString bundle = sourceText( QStringLiteral( "cmake/Bundle.cmake" ) );
  const QString rootCMake = sourceText( QStringLiteral( "CMakeLists.txt" ) );
  REQUIRE_FALSE( bundle.isEmpty() );
  REQUIRE_FALSE( rootCMake.isEmpty() );

  CHECK( rootCMake.contains( QStringLiteral( "if(SICNU_ENABLE_PACKAGING)\n  include(Bundle)\nendif()" ) ) );
  CHECK( bundle.contains( QStringLiteral( "ANTIGRAVITY:" ) ) );
  CHECK( bundle.contains( QStringLiteral( "include_guard(GLOBAL)" ) ) );
  CHECK( bundle.contains( QStringLiteral( "set(CPACK_PACKAGE_NAME \"sicnu-geo-rs\")" ) ) );
  CHECK( bundle.contains( QStringLiteral( "set(CPACK_PACKAGE_VENDOR \"SICNU\")" ) ) );
  CHECK( bundle.contains( QStringLiteral( "set(CPACK_PACKAGE_DESCRIPTION_SUMMARY \"SICNU GEO RS remote sensing platform\")" ) ) );

  CHECK_FALSE( bundle.contains( QStringLiteral( "DEPENDS qgis" ) ) );
  CHECK_FALSE( bundle.contains( QStringLiteral( "CPACK_PACKAGE_EXECUTABLES" ) ) );
  CHECK_FALSE( bundle.contains( QStringLiteral( "QGIS_INSTALL_SYS_LIBS" ) ) );
  CHECK_FALSE( bundle.contains( QStringLiteral( "QGIS_MAC_BUNDLE" ) ) );
  CHECK_FALSE( bundle.contains( QStringLiteral( "qgis.org" ) ) );
}
