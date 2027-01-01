/***************************************************************************
  tests/test_vendored_swarm_w6b_05.cpp — Cluster W6b-05 regression cases.

  These are source-contract regression tests for vendored QGIS build, UI and
  teardown seams whose faithful runtime reproduction requires platform-specific
  or very large fixtures. Each assertion names the pre-fix contract it pins.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>
#include <QStringList>

namespace
{
QString readRepoFile( const QString &relativePath )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( relativePath ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return QString();
  return QString::fromUtf8( file.readAll() );
}

void requireRepoFile( const QString &source, const QString &relativePath )
{
  INFO( relativePath.toStdString() );
  REQUIRE( !source.isEmpty() );
}
} // namespace

TEST_CASE( "qgis_core treats Qt6Keychain as the hard dependency qgsauthmanager already requires [F-VD-core-01-01]",
           "[vendored][w6b_05][cmake]" )
{
  const QString source = readRepoFile( QStringLiteral( "src/core/CMakeLists.txt" ) );
  requireRepoFile( source, QStringLiteral( "src/core/CMakeLists.txt" ) );

  CHECK( source.contains( QStringLiteral( "target_link_libraries(qgis_core Qt6Keychain::Qt6Keychain)" ) ) );
  CHECK_FALSE( source.contains( QStringLiteral( "if(TARGET Qt6Keychain::Qt6Keychain)" ) ) );
}

TEST_CASE( "WITH_VECTORTILE=OFF is rejected before unconditional vector-tile sources compile [F-VD-core-01-02]",
           "[vendored][w6b_05][cmake]" )
{
  const QString source = readRepoFile( QStringLiteral( "src/core/CMakeLists.txt" ) );
  requireRepoFile( source, QStringLiteral( "src/core/CMakeLists.txt" ) );

  CHECK( source.contains( QStringLiteral( "if(NOT WITH_VECTORTILE)" ) ) );
  CHECK( source.contains( QStringLiteral( "WITH_VECTORTILE=OFF is unsupported" ) ) );
}

TEST_CASE( "zip entry caps are enforced in zip_uint64_t before any size_t narrowing [F-VD-core-04-01]",
           "[vendored][w6b_05][zip]" )
{
  const QString source = readRepoFile( QStringLiteral( "src/core/qgsziputils.cpp" ) );
  requireRepoFile( source, QStringLiteral( "src/core/qgsziputils.cpp" ) );

  CHECK( source.contains( QStringLiteral( "stat.size > kMaxZipEntryBytes" ) ) );
  CHECK( source.contains( QStringLiteral( "kMaxZipTotalBytes - totalBytes" ) ) );
  CHECK_FALSE( source.contains( QStringLiteral( "const size_t len = stat.size" ) ) );
}

TEST_CASE( "zip extraction streams bounded chunks instead of allocating one entry-sized buffer [F-VD-core-04-02]",
           "[vendored][w6b_05][zip]" )
{
  const QString source = readRepoFile( QStringLiteral( "src/core/qgsziputils.cpp" ) );
  requireRepoFile( source, QStringLiteral( "src/core/qgsziputils.cpp" ) );

  CHECK( source.contains( QStringLiteral( "std::array<char, 64 * 1024> buffer" ) ) );
  CHECK( source.contains( QStringLiteral( "zip_fread( file, buffer.data(), bytesToRead )" ) ) );
  CHECK_FALSE( source.contains( QStringLiteral( "new char[len]" ) ) );
}

TEST_CASE( "owned ziputils hardening hunks carry ANTIGRAVITY markers [F-VD-core-04-03]",
           "[vendored][w6b_05][markers]" )
{
  const QString source = readRepoFile( QStringLiteral( "src/core/qgsziputils.cpp" ) );
  requireRepoFile( source, QStringLiteral( "src/core/qgsziputils.cpp" ) );

  CHECK( source.count( QStringLiteral( "ANTIGRAVITY" ) ) >= 4 );
  CHECK( source.contains( QStringLiteral( "bounded streaming extraction" ) ) );
  CHECK( source.contains( QStringLiteral( "#1872 hardening" ) ) );
}

TEST_CASE( "owned mesh and CRS local hunks carry ANTIGRAVITY markers [F-VD-core-02-03]",
           "[vendored][w6b_05][markers]" )
{
  const QString mesh = readRepoFile( QStringLiteral( "src/core/mesh/qgsmesheditor.cpp" ) );
  const QString crs = readRepoFile( QStringLiteral( "src/core/proj/qgscoordinatereferencesystem.cpp" ) );
  requireRepoFile( mesh, QStringLiteral( "src/core/mesh/qgsmesheditor.cpp" ) );
  requireRepoFile( crs, QStringLiteral( "src/core/proj/qgscoordinatereferencesystem.cpp" ) );

  CHECK( mesh.contains( QStringLiteral( "ANTIGRAVITY: retry state is per pass" ) ) );
  CHECK( crs.contains( QStringLiteral( "ANTIGRAVITY: teardown-safe cache invalidation" ) ) );
}

TEST_CASE( "CRS cache invalidation checks both lock and cache accessors before clearing [F-VD-core-02-02]",
           "[vendored][w6b_05][crs]" )
{
  const QString source = readRepoFile( QStringLiteral( "src/core/proj/qgscoordinatereferencesystem.cpp" ) );
  requireRepoFile( source, QStringLiteral( "src/core/proj/qgscoordinatereferencesystem.cpp" ) );

  const QStringList caches = {
    QStringLiteral( "sSrIdCache" ), QStringLiteral( "sOgcCache" ), QStringLiteral( "sProj4Cache" ),
    QStringLiteral( "sWktCache" ), QStringLiteral( "sSrsIdCache" ), QStringLiteral( "sStringCache" )
  };
  for ( const QString &cache : caches )
    CHECK( source.contains( QStringLiteral( "if ( auto *cache = %1() )" ).arg( cache ) ) );
}

TEST_CASE( "writeProjectFile keeps its direct-call completion contract while write() suppresses intermediate emission [F-VD-core-03-01]",
           "[vendored][w6b_05][project]" )
{
  const QString source = readRepoFile( QStringLiteral( "src/core/project/qgsproject.cpp" ) );
  requireRepoFile( source, QStringLiteral( "src/core/project/qgsproject.cpp" ) );

  CHECK( source.contains( QStringLiteral( "QScopedValueRollback<bool> suppressIntermediateCompletion" ) ) );
  CHECK( source.contains( QStringLiteral( "if ( !mWriteProjectFileCompletionSuppressed )" ) ) );
  CHECK( source.contains( QStringLiteral( "emit projectSaved();" ) ) );
}

TEST_CASE( "Windows project fsync support headers are included for every Windows toolchain [F-VD-core-03-03]",
           "[vendored][w6b_05][project]" )
{
  const QString source = readRepoFile( QStringLiteral( "src/core/project/qgsproject.cpp" ) );
  requireRepoFile( source, QStringLiteral( "src/core/project/qgsproject.cpp" ) );

  CHECK( source.contains( QStringLiteral( "#ifdef Q_OS_WIN\n#include <sys/utime.h>\n#include <io.h>" ) ) );
  CHECK( source.contains( QStringLiteral( "if ( fd >= 0 )" ) ) );
}

TEST_CASE( "owned project and contrast-function hunks carry ANTIGRAVITY markers [F-VD-core-03-04]",
           "[vendored][w6b_05][markers]" )
{
  const QString project = readRepoFile( QStringLiteral( "src/core/project/qgsproject.cpp" ) );
  const QString function = readRepoFile( QStringLiteral( "src/core/raster/qgscontrastenhancementfunction.h" ) );
  requireRepoFile( project, QStringLiteral( "src/core/project/qgsproject.cpp" ) );
  requireRepoFile( function, QStringLiteral( "src/core/raster/qgscontrastenhancementfunction.h" ) );

  CHECK( project.count( QStringLiteral( "ANTIGRAVITY" ) ) >= 4 );
  CHECK( function.contains( QStringLiteral( "ANTIGRAVITY: renderer clones need polymorphic contrast functions" ) ) );
}

TEST_CASE( "the advanced-digitizing null-constraint guard carries an ANTIGRAVITY marker [F-VD-gui-01-02]",
           "[vendored][w6b_05][markers]" )
{
  const QString source = readRepoFile( QStringLiteral( "src/gui/qgsadvanceddigitizingdockwidget.cpp" ) );
  requireRepoFile( source, QStringLiteral( "src/gui/qgsadvanceddigitizingdockwidget.cpp" ) );

  CHECK( source.contains( QStringLiteral( "ANTIGRAVITY: sender() is not always a constraint widget" ) ) );
}

TEST_CASE( "settleExternalRenderJobs constructs its lifetime guard before cancel emits finished [F-VD-gui-03-01]",
           "[vendored][w6b_05][mapcanvas]" )
{
  const QString source = readRepoFile( QStringLiteral( "src/gui/qgsmapcanvas.cpp" ) );
  requireRepoFile( source, QStringLiteral( "src/gui/qgsmapcanvas.cpp" ) );

  const qsizetype guardPos = source.indexOf( QStringLiteral( "const QPointer<QgsMapRendererJob> guard( job );" ) );
  const qsizetype cancelPos = source.indexOf( QStringLiteral( "job->cancel();" ), guardPos );
  REQUIRE( guardPos >= 0 );
  REQUIRE( cancelPos > guardPos );
  CHECK( source.contains( QStringLiteral( "if ( guard )\n      guard->waitForFinished();" ) ) );
}

TEST_CASE( "owned mapcanvas lifecycle hunks carry ANTIGRAVITY markers [F-VD-gui-03-02]",
           "[vendored][w6b_05][markers]" )
{
  const QString source = readRepoFile( QStringLiteral( "src/gui/qgsmapcanvas.cpp" ) );
  requireRepoFile( source, QStringLiteral( "src/gui/qgsmapcanvas.cpp" ) );

  CHECK( source.contains( QStringLiteral( "ANTIGRAVITY: primary-screen fallback" ) ) );
  CHECK( source.contains( QStringLiteral( "ANTIGRAVITY: shutdown ordering hardening" ) ) );
  CHECK( source.contains( QStringLiteral( "ANTIGRAVITY: external render-job registry" ) ) );
}

TEST_CASE( "moving processing help to a tab drops and nulls the splitter-handle collapse button [F-VD-gui-02-02]",
           "[vendored][w6b_05][processing]" )
{
  const QString source = readRepoFile( QStringLiteral( "src/gui/processing/qgsprocessingalgorithmdialogbase.cpp" ) );
  requireRepoFile( source, QStringLiteral( "src/gui/processing/qgsprocessingalgorithmdialogbase.cpp" ) );

  CHECK( source.contains( QStringLiteral( "delete mButtonCollapse;" ) ) );
  CHECK( source.contains( QStringLiteral( "mButtonCollapse = nullptr;" ) ) );
  CHECK( source.contains( QStringLiteral( "if ( !mButtonCollapse )\n    return;" ) ) );
  CHECK( source.contains( QStringLiteral( "if ( mButtonCollapse )\n      mButtonCollapse->setArrowType" ) ) );
}

TEST_CASE( "batch runner-task cleanup clears the raw pointer in success failure and cancellation branches [F-VD-gui-02-03]",
           "[vendored][w6b_05][processing]" )
{
  const QString source = readRepoFile( QStringLiteral( "src/gui/processing/qgsprocessingbatchalgorithmdialogbase.cpp" ) );
  requireRepoFile( source, QStringLiteral( "src/gui/processing/qgsprocessingbatchalgorithmdialogbase.cpp" ) );

  CHECK( source.count( QStringLiteral( "m_currentRunnerTask = nullptr;" ) ) >= 4 );
  CHECK( source.contains( QStringLiteral( "if ( m_currentRunnerTask )\n      handleAlgorithmResults" ) ) );
}

TEST_CASE( "the histogram page is constructed for size-capable providers and removed otherwise [F-VD-gui-04-03]",
           "[vendored][w6b_05][raster]" )
{
  const QString source = readRepoFile( QStringLiteral( "src/gui/raster/qgsrasterlayerproperties.cpp" ) );
  requireRepoFile( source, QStringLiteral( "src/gui/raster/qgsrasterlayerproperties.cpp" ) );

  // VD-07-F03: the page now carries the QPainter-based RsRasterHistogramWidget.
  // The provider-Size capability guard remains the gate for computable
  // histograms: the constructor only builds the widget for size-capable
  // providers, and sync() removes page + widget otherwise — deleting the
  // widget before the page, which parents it via mHistogramStackedWidget.
  const qsizetype ctorSizeGuard = source.indexOf( QStringLiteral( "Qgis::RasterInterfaceCapability::Size" ) );
  REQUIRE( ctorSizeGuard >= 0 );
  const qsizetype ctorSite = source.indexOf( QStringLiteral( "mHistogramWidget = new RsRasterHistogramWidget( mRasterLayer, mOptsPage_Histogram );" ) );
  REQUIRE( ctorSite > ctorSizeGuard );
  CHECK( source.contains( QStringLiteral( "mHistogramStackedWidget->addWidget( mHistogramWidget );" ) ) );

  const qsizetype syncWidgetDelete = source.indexOf( QStringLiteral( "delete mHistogramWidget;" ) );
  const qsizetype syncPageDelete = source.indexOf( QStringLiteral( "delete mOptsPage_Histogram;" ) );
  REQUIRE( syncWidgetDelete >= 0 );
  REQUIRE( syncPageDelete >= 0 );
  CHECK( syncWidgetDelete < syncPageDelete );
}

TEST_CASE( "vector statistics use layer-level min/max dispatch for joined and expression fields [F-VD-gui-04-04]",
           "[vendored][w6b_05][vector]" )
{
  const QString source = readRepoFile( QStringLiteral( "src/gui/vector/qgsvectorlayerproperties.cpp" ) );
  requireRepoFile( source, QStringLiteral( "src/gui/vector/qgsvectorlayerproperties.cpp" ) );

  CHECK( source.contains( QStringLiteral( "mLayer->minimumAndMaximumValue( i, minVal, maxVal );" ) ) );
  CHECK_FALSE( source.contains( QStringLiteral( "mLayer->dataProvider()->minimumValue( i )" ) ) );
  CHECK_FALSE( source.contains( QStringLiteral( "mLayer->dataProvider()->maximumValue( i )" ) ) );
}

TEST_CASE( "owned raster and vector properties hunks carry ANTIGRAVITY markers [F-VD-gui-04-05]",
           "[vendored][w6b_05][markers]" )
{
  const QString raster = readRepoFile( QStringLiteral( "src/gui/raster/qgsrasterlayerproperties.cpp" ) );
  const QString vector = readRepoFile( QStringLiteral( "src/gui/vector/qgsvectorlayerproperties.cpp" ) );
  requireRepoFile( raster, QStringLiteral( "src/gui/raster/qgsrasterlayerproperties.cpp" ) );
  requireRepoFile( vector, QStringLiteral( "src/gui/vector/qgsvectorlayerproperties.cpp" ) );

  CHECK( raster.count( QStringLiteral( "ANTIGRAVITY" ) ) >= 2 );
  CHECK( vector.count( QStringLiteral( "ANTIGRAVITY" ) ) >= 2 );
}
