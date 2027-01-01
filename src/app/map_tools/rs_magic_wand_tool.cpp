// src/app/map_tools/rs_magic_wand_tool.cpp — click-to-grow magic wand.
#include "rs_magic_wand_tool.h"

#include "workbench/classification_studio_widget.h"
#include "shell/gui_job_adapter.h"
#include "analysis/classification/rs_magic_wand.h"
#include "core/sicnu_logging.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"

#include <qgscoordinatetransform.h>
#include <qgsmapcanvas.h>
#include <qgsmapmouseevent.h>
#include <qgsproject.h>
#include <qgsrasterlayer.h>
#include <qgsrectangle.h>

#include <atomic>
#include <cmath>

using sicnu::analysis::growMagicWandRegion;
using sicnu::analysis::MagicWandParams;
using sicnu::analysis::MagicWandRegion;
using sicnu::analysis::MagicWandStatus;
using sicnu::analysis::RasterFileMagicWandSource;

namespace
{
  // Worker → main-thread handoff: the mask crosses inside a shared_ptr box,
  // written by the executor before it returns (the task-completion signal on
  // the main thread happens after the executor returns, so the read is
  // ordered after the write).
  struct WandGrowthBox
  {
      MagicWandRegion region;
  };
} // namespace

RsMagicWandTool::RsMagicWandTool( QgsMapCanvas *canvas, QgsRasterLayer *rasterLayer,
                                  rs::app::ClassificationStudioWidget *studio )
  : QgsMapTool( canvas )
  , mRasterLayer( rasterLayer )
  , mStudio( studio )
  , mJob( new sicnu::app::GuiJobHandle( this ) )
{
  setObjectName( QStringLiteral( "rsMagicWandTool" ) );
  setCursor( Qt::CrossCursor );
}

RsMagicWandTool::~RsMagicWandTool()
{
  cancelGrowth();
}

long RsMagicWandTool::lastTaskId() const
{
  return mLastTaskId;
}

void RsMagicWandTool::deactivate()
{
  // Switching tools cancels the in-flight growth: the mask would have no
  // sensible target once the wand is no longer the active tool.
  cancelGrowth();
  QgsMapTool::deactivate();
}

void RsMagicWandTool::canvasReleaseEvent( QgsMapMouseEvent *e )
{
  if ( !e || e->button() != Qt::LeftButton || mBusy )
    return;
  QgsRasterLayer *layer = mRasterLayer.data();
  if ( !layer || !layer->isValid() || !mStudio )
    return;

  // Seed pixel: canvas map point → layer CRS → raster pixel grid.
  QgsPointXY layerPoint = e->mapPoint();
  const QgsCoordinateReferenceSystem canvasCrs =
    mCanvas ? mCanvas->mapSettings().destinationCrs() : QgsCoordinateReferenceSystem();
  if ( canvasCrs.isValid() && canvasCrs != layer->crs() )
  {
    try
    {
      const QgsCoordinateTransform transform( canvasCrs, layer->crs(),
                                              QgsProject::instance()->transformContext() );
      layerPoint = transform.transform( layerPoint );
    }
    catch ( const QgsCsException & )
    {
      SICNU_LOG_WARN( SicnuLogTags::MapTools, "Magic wand: seed point cannot be reprojected to the raster CRS" );
      return;
    }
  }

  const QgsRectangle extent = layer->extent();
  if ( extent.isEmpty() || layer->width() <= 0 || layer->height() <= 0 )
    return;
  const double pixelW = extent.width() / layer->width();
  const double pixelH = extent.height() / layer->height();
  const int seedX = static_cast<int>( std::floor( ( layerPoint.x() - extent.xMinimum() ) / pixelW ) );
  const int seedY = static_cast<int>( std::floor( ( extent.yMaximum() - layerPoint.y() ) / pixelH ) );

  // Typed refusals (out of raster) surface as the core's InvalidSeed; a
  // click entirely off the raster is simply not a job.
  if ( seedX < 0 || seedX >= layer->width() || seedY < 0 || seedY >= layer->height() )
    return;

  startGrowth( QPoint( seedX, seedY ), layer->source() );
}

void RsMagicWandTool::startGrowth( const QPoint &seedPixel, const QString &layerSource )
{
  if ( mBusy || !mStudio )
    return;

  const int maxPixels = 4000000; // UI3-03-F04 pixel budget (map-tool path)
  auto box = std::make_shared<WandGrowthBox>();
  auto cancelFlag = std::make_shared<std::atomic_bool>( false );

  sicnu::jobs::JobRequest req;
  req.algorithmId = "module:magic-wand:grow";
  req.title = QObject::tr( "Magic wand selection (seed %1, %2)" )
                .arg( seedPixel.x() )
                .arg( seedPixel.y() )
                .toStdString();
  req.source = "module";
  req.exclusive = false;

  auto jobExec = [box, cancelFlag, seedPixel, layerSource = layerSource.toStdString(),
                  maxPixels, tolerance = mSpectralTolerance](
                   const sicnu::jobs::JobRequest &,
                   sicnu::operators::RSOperatorContext &ctx ) -> Json::Value {
    RasterFileMagicWandSource source( layerSource );
    if ( !source.ok() )
      throw sicnu::operators::RSOperatorError(
        sicnu::operators::ErrorCode::InvalidInputData, "Magic wand: cannot open the raster source" );
    MagicWandParams params;
    params.seedX = seedPixel.x();
    params.seedY = seedPixel.y();
    params.spectralTolerance = tolerance;
    params.maxPixels = maxPixels;
    params.connectivity = 8;
    params.blockSize = 256;
    box->region = growMagicWandRegion(
      source, params,
      [&ctx, maxPixels]( int accepted ) {
        ctx.reportProgress( static_cast<double>( accepted ) / maxPixels,
                            "growing magic wand region" );
      },
      [cancelFlag] { return cancelFlag->load(); } );
    if ( box->region.status == MagicWandStatus::Cancelled )
      throw sicnu::operators::RSOperatorError(
        sicnu::operators::ErrorCode::Cancelled, "Cancelled" );

    Json::Value out;
    out["accepted"] = box->region.acceptedPixels;
    out["status"] = static_cast<int>( box->region.status );
    return out;
  };
  auto cancelHook = [cancelFlag] { cancelFlag->store( true ); };

  QPointer<rs::app::ClassificationStudioWidget> studio = mStudio;
  const int generation = mAcceptGeneration;
  const long taskId = mJob->submitJob(
    req, jobExec, cancelHook,
    /*autoLoad=*/false,
    [this, box, studio, generation]( const QString &, const Json::Value & ) {
      mBusy = false;
      // Generation covers cancel() replaying an already-finished task while
      // setMapTool has not yet swapped the canvas tool (isActive() still true).
      if ( generation != mAcceptGeneration || !isActive() )
        return;
      if ( studio && mRasterLayer )
        studio->acceptMagicWandRegion( box->region.mask, box->region.width, box->region.height );
    },
    [this]( const QString &error, bool wasCanceled ) {
      Q_UNUSED( wasCanceled )
      mBusy = false;
      if ( !error.isEmpty() )
        SICNU_LOG_WARN( SicnuLogTags::MapTools, QString( "Magic wand growth failed: %1" ).arg( error ) );
    } );
  if ( taskId < 0 )
  {
    SICNU_LOG_WARN( SicnuLogTags::MapTools, "Magic wand: Task Center submission failed" );
    return;
  }
  mLastTaskId = taskId;
  // A synchronous terminal catch-up (#453) can deliver the callbacks inside
  // submitJob and reset the handle before it returns — mirror its live state
  // instead of assuming the job is running (otherwise mBusy wedges true and
  // every further click is ignored).
  mBusy = mJob->isRunning();
}

void RsMagicWandTool::cancelGrowth()
{
  // Bump first: cancel() of an already-terminal task delivers success
  // synchronously, before the canvas clears this tool.
  ++mAcceptGeneration;
  // GuiJobHandle::cancel routes through the owning TaskCenter and is a
  // no-op when nothing is running on the handle.
  if ( mJob )
    mJob->cancel();
}
