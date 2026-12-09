// cli_outputs_fixture.cpp — Outputs management track (GOAL 05 / WP-D).
// Test fixture for `ctest -R cli_outputs`: builds a REAL governed project
// (ProjectContext + OutputCommitter + DataProjectSerializer save) under a
// directory the Python e2e then drives the sicnu_geo_rs_cli binary against.
//
//   cli_outputs_fixture <fixture-dir>
//
// Layout produced:
//   <fixture-dir>/outputs_fixture.qgs       governed project (committed asset persisted)
//   <fixture-dir>/committed.tif             ProjectPersistent committed output (task-101)
//   <fixture-dir>/pending.tif               temp-scope commit candidate (in-session only)
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QTemporaryDir>

#include <qgsapplication.h>
#include <qgsmapcanvas.h>
#include <qgsproject.h>

#include <gdal.h>

#include <iostream>
#include <vector>

#include "app/data_project_serializer.h"
#include "app/project_context.h"
#include "data/data_manager.h"
#include "data/governance/workspace_service.h"
#include "app/display/qgis_display_manager.h"
#include "processing/framework/output_committer.h"

namespace
{

QString syntheticSample( const QString &relative, int edge = 16 )
{
    static QTemporaryDir dir;
    static QMap<QString, QString> cache;
    const QString cacheKey = relative + QLatin1Char( '@' ) + QString::number( edge );
    auto it = cache.constFind( cacheKey );
    if ( it != cache.constEnd() )
        return it.value();

    GDALAllRegister();
    const QString path = dir.path() + QLatin1Char( '/' ) +
                         QString::number( cache.size() ) + QStringLiteral( ".tif" );
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    if ( !driver )
        return QString();
    const int W = edge, H = edge;
    GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), W, H, 1, GDT_Float32, nullptr );
    if ( !ds )
        return QString();
    double gt[6] = { 0.0, 1.0, 0.0, static_cast<double>( H ), 0.0, -1.0 };
    GDALSetGeoTransform( ds, gt );
    GDALSetProjection(
        ds, "GEOGCS[\"WGS 84\",DATUM[\"WGS_1984\",SPHEROID[\"WGS 84\",6378137,298.257223563]],"
            "PRIMEM[\"Greenwich\",0],UNIT[\"degree\",0.0174532925199433]]" );
    GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
    std::vector<float> line( W, 1.0f );
    for ( int row = 0; row < H; ++row )
        GDALRasterIO( band, GF_Write, 0, row, W, 1, line.data(), W, 1, GDT_Float32, 0, 0 );
    GDALClose( ds );
    cache.insert( relative, path );
    return path;
}

sicnu::CommitResult commitOutput( const QString &fixtureDir, sicnu::OutputCommitter &committer,
                                  const QString &stableName, const QString &taskReference,
                                  sicnu::data::PersistencePolicy persistence,
                                  int sampleEdge = 16 )
{
    const QString scratch = syntheticSample( stableName, sampleEdge );
    if ( scratch.isEmpty() )
        return sicnu::CommitResult::failure( sicnu::data::Diagnostic{
            QStringLiteral( "fixture.gdal_failed" ), QStringLiteral( "cannot synthesise sample" ),
            sicnu::data::DiagnosticSeverity::Error } );

    sicnu::AlgorithmOutputRequest request;
    request.kind = sicnu::data::AssetKind::Raster;
    const QString tempPath = fixtureDir + QStringLiteral( "/%1.scratch.tif" ).arg( stableName );
    if ( !QFile::copy( scratch, tempPath ) )
        return sicnu::CommitResult::failure( sicnu::data::Diagnostic{
            QStringLiteral( "fixture.copy_failed" ), QStringLiteral( "cannot stage sample" ),
            sicnu::data::DiagnosticSeverity::Error } );
    request.tempPath = tempPath;
    request.stablePath = fixtureDir + QLatin1Char( '/' ) + stableName;
    request.persistence = persistence;
    request.autoLoad = false;
    request.derivation.algorithmId = QStringLiteral( "sicnu:fixture" );
    request.derivation.taskReference = taskReference;
    return committer.commit( request );
}

} // namespace

int main( int argc, char *argv[] )
{
    QgsApplication application( argc, argv, true );
    QgsApplication::initQgis();

    if ( argc < 2 )
    {
        std::cerr << "usage: cli_outputs_fixture <fixture-dir>\n";
        return 2;
    }
    const QString fixtureDir = QDir::fromNativeSeparators( QString::fromLocal8Bit( argv[1] ) );
    // Hermetic fixture: a reused build directory must not accumulate
    // governance state across runs (a stale gov.db made the task-scoped
    // counts non-deterministic for the e2e scripts).
    QDir( fixtureDir ).removeRecursively();
    QDir().mkpath( fixtureDir );

    QgsProject *project = QgsProject::instance();
    project->clear();
    QgsMapCanvas canvas;
    const sicnu::display::DisplayViewSpec viewSpec{
        &canvas, project->layerTreeRoot(), project->layerStore() };
    auto createdContext = sicnu::app::ProjectContext::create( viewSpec );
    if ( !createdContext )
    {
        std::cerr << "fixture: cannot create project context\n";
        return 3;
    }
    std::unique_ptr<sicnu::app::ProjectContext> context = createdContext.take();

    sicnu::OutputCommitter committer( &context->dataManager() );
    const sicnu::CommitResult committed =
        commitOutput( fixtureDir, committer, QStringLiteral( "committed.tif" ),
                      QStringLiteral( "task-101" ),
                      sicnu::data::PersistencePolicy::ProjectPersistent );
    if ( !committed )
    {
        std::cerr << "fixture: committed output failed\n";
        return 3;
    }
    // Temp-scope candidate lives only in this session: the serializer
    // persists ProjectPersistent assets only, so the CLI reload sees exactly
    // the committed artifact — mirroring production save semantics.
    const sicnu::CommitResult temporary =
        commitOutput( fixtureDir, committer, QStringLiteral( "pending.tif" ),
                      QStringLiteral( "task-102" ),
                      sicnu::data::PersistencePolicy::TaskTemporary );
    if ( !temporary )
    {
        std::cerr << "fixture: temporary output failed\n";
        return 3;
    }
    // Phase-2 (WP C) split/resume e2e fixture: one ~4 MiB committed artifact
    // so `outputs export --split-size=1` produces real multi-volume output.
    const sicnu::CommitResult big =
        commitOutput( fixtureDir, committer, QStringLiteral( "big.tif" ),
                      QStringLiteral( "task-105" ),
                      sicnu::data::PersistencePolicy::ProjectPersistent, 1024 );
    if ( !big )
    {
        std::cerr << "fixture: big output failed\n";
        return 3;
    }
    context->workspaceService().mirrorAllAssets();

    sicnu::app::DataProjectSerializer serializer;
    QObject signalReceiver;
    bool writeSucceeded = false;
    QObject::connect( project, &QgsProject::writeProject, &signalReceiver,
                      [&]( QDomDocument &document ) {
                          writeSucceeded = static_cast<bool>( serializer.write( document, *context ) );
                      } );
    const QString projectPath = fixtureDir + QStringLiteral( "/outputs_fixture.qgs" );
    if ( !project->write( projectPath ) || !writeSucceeded )
    {
        std::cerr << "fixture: project save failed\n";
        return 3;
    }

    QgsProject::instance()->clear();
    QgsApplication::exitQgis();
    std::cout << "FIXTURE-OK " << fixtureDir.toLocal8Bit().constData() << "\n";
    return 0;
}
