// rs_roi_labeler.cpp — ADR 0060 (see header for design notes).
//
// Canonical ROI-majority labeling: each training polygon is rasterized to a
// pixel-index set with RsPixelRasterizer (center-of-pixel membership, the
// same rule the training-sample extraction module uses), every covered pixel
// votes for its segment, and the per-segment class decision goes through
// majorityKeyWithTieBreak (ties → smaller class id). This replaces the
// point-in-polygon helper in rs:obia_hierarchy and the ALL_TOUCHED mask loop
// in rs:obia_classify.
#include "rs_roi_labeler.h"

#include "rs_majority_vote.h"

#include "classification/rs_pixel_rasterizer.h"
#include "classification/rs_training_data_extraction.h"

#include "qgsogrutils.h"

#include <gdal.h>
#include <ogr_api.h>
#include <ogr_spatialref.h>

#include <cmath>

namespace
{
struct CoordTransGuard
{
    OGRCoordinateTransformationH handle = nullptr;
    ~CoordTransGuard()
    {
        if ( handle )
            OCTDestroyCoordinateTransformation( handle );
    }
    CoordTransGuard() = default;
    CoordTransGuard( const CoordTransGuard & ) = delete;
    CoordTransGuard &operator=( const CoordTransGuard & ) = delete;
};
} // namespace

QMap<quint32, int> RsRoiLabeler::labelByMajority( const RsSegmentMap &segMap,
                                                  const QString &rasterPath,
                                                  const QString &trainingPath,
                                                  const QString &classField,
                                                  int minLabelPixels,
                                                  QString *error,
                                                  const std::function<bool()> &isCanceled )
{
    QMap<quint32, int> result;
    auto fail = [error]( const QString &msg ) {
        if ( error )
            *error = msg;
        return QMap<quint32, int>();
    };

    if ( segMap.isEmpty() )
        return fail( QStringLiteral( "labelByMajority: empty segment map" ) );

    GDALAllRegister();
    OGRRegisterAll();

    GDALDatasetH vecDs = GDALOpenEx( trainingPath.toUtf8().constData(),
                                     GDAL_OF_VECTOR, nullptr, nullptr, nullptr );
    if ( !vecDs )
        return fail( QStringLiteral( "labelByMajority: cannot open training vector: %1" )
                         .arg( trainingPath ) );

    OGRLayerH layer = GDALDatasetGetLayer( vecDs, 0 );
    if ( !layer )
    {
        GDALClose( vecDs );
        return fail( QStringLiteral( "labelByMajority: training has no layers" ) );
    }

    // Shared fallback chain (classField → "class" → "id") owned by the
    // analysis classification layer (ADR 0019 S4 / ADR 0055).
    const int fieldIdx = RsTrainingDataExtraction::classFieldIndex(
        OGR_L_GetLayerDefn( layer ), classField );
    if ( fieldIdx < 0 )
    {
        GDALClose( vecDs );
        return fail( QStringLiteral( "labelByMajority: classField not found: %1" )
                         .arg( classField ) );
    }

    // Geotransform of the reference raster; the training polygons live in its
    // map space and the segment map must cover the same grid. Fail closed on
    // a missing raster or a degenerate transform (like RsSegmentMap::toGeoTIFF).
    double gt[6] = { 0, 1, 0, 0, 0, 1 };
    GDALDatasetH rds = GDALOpen( rasterPath.toUtf8().constData(), GA_ReadOnly );
    if ( !rds )
    {
        GDALClose( vecDs );
        return fail( QStringLiteral( "labelByMajority: cannot open reference raster: %1" )
                         .arg( rasterPath ) );
    }
    const bool gtOk = GDALGetGeoTransform( rds, gt ) == CE_None;
    // EN-30-F17: the segment map must share the reference raster's grid —
    // the rasterizer votes pixel indices computed from the raster's
    // geotransform back into segMap.labels(); a 100×100 segMap against a
    // 200×200 reference silently mislabeled every vote.
    const int refW = GDALGetRasterXSize( rds );
    const int refH = GDALGetRasterYSize( rds );

    OGRSpatialReferenceH vecSrs = OGR_L_GetSpatialRef( layer );
    CoordTransGuard coordTrans;
    const char *rasWkt = GDALGetProjectionRef( rds );
    // #2114 — a declared-but-unreconcilable CRS pair (unparseable raster WKT
    // or no coordinate operation between them) must refuse instead of
    // silently voting raw vector coordinates against the raster grid. The
    // state machine (same CRS / ready transform / CRS-less historical
    // as-is / refuse) lives in the shared classification-layer helper.
    const RsTrainingDataExtraction::CrsEstablishmentResult crs =
        RsTrainingDataExtraction::establishVectorToRasterTransform( rasWkt, vecSrs );
    if ( crs.state == RsTrainingDataExtraction::CrsEstablishment::Failed )
    {
        GDALClose( rds );
        GDALClose( vecDs );
        return fail( QStringLiteral( "labelByMajority: " ) + crs.errorMessage );
    }
    coordTrans.handle = crs.transform;
    GDALClose( rds );

    if ( !gtOk || std::abs( gt[1] ) < 1e-12 || std::abs( gt[5] ) < 1e-12 )
    {
        GDALClose( vecDs );
        return fail( QStringLiteral( "labelByMajority: degenerate geotransform in %1" )
                         .arg( rasterPath ) );
    }

    const int w = segMap.width();
    const int h = segMap.height();
    if ( w != refW || h != refH )
    {
        GDALClose( vecDs );
        return fail( QStringLiteral( "labelByMajority: segment map grid %1x%2 does not"
                                     " match the reference raster grid %3x%4" )
                         .arg( w ).arg( h ).arg( refW ).arg( refH ) );
    }
    const auto &labels = segMap.labels();

    // segmentId → classId → covered pixel count.
    QHash<quint32, QHash<int, int>> votes;

    OGR_L_ResetReading( layer );
    OGRFeatureH feat = nullptr;
    while ( ( feat = OGR_L_GetNextFeature( layer ) ) != nullptr )
    {
        if ( isCanceled && isCanceled() )
        {
            OGR_F_Destroy( feat );
            GDALClose( vecDs );
            return fail( QStringLiteral( "canceled" ) );
        }
        const int classId = OGR_F_GetFieldAsInteger( feat, fieldIdx );
        OGRGeometryH geom = OGR_F_GetGeometryRef( feat );
        if ( classId <= 0 || !geom )
        {
            OGR_F_Destroy( feat );
            continue;
        }

        OGRGeometryH geomToUse = geom;
        OGRGeometryH clonedGeom = nullptr;
        if ( coordTrans.handle )
        {
            clonedGeom = OGR_G_Clone( geom );
            if ( !clonedGeom )
            {
                OGR_F_Destroy( feat );
                GDALClose( vecDs );
                return fail( QStringLiteral( "labelByMajority: geometry clone failed" ) );
            }
            if ( OGR_G_Transform( clonedGeom, coordTrans.handle ) == OGRERR_NONE )
            {
                geomToUse = clonedGeom;
            }
            else
            {
                // Fail closed: rasterizing an untransformed geometry against
                // the raster grid silently votes wrong pixels (or none).
                OGR_G_DestroyGeometry( clonedGeom );
                OGR_F_Destroy( feat );
                GDALClose( vecDs );
                return fail( QStringLiteral(
                    "labelByMajority: failed to reproject training geometry to the raster CRS" ) );
            }
        }

        const QgsGeometry qg = QgsOgrUtils::ogrGeometryToQgsGeometry( geomToUse );
        if ( clonedGeom )
            OGR_G_DestroyGeometry( clonedGeom );
        OGR_F_Destroy( feat );
        if ( qg.isNull() || qg.isEmpty() )
            continue;

        // EN-30-F18: the coverage rasterizer materializes every pixel as a
        // QSet node — a training polygon spanning tens of millions of pixels
        // blew up memory before any vote was counted. Refuse up front on a
        // georeferenced coverage estimate past the budget (tile the scene or
        // downsample the segment map instead). The estimate is the smaller
        // of the envelope span and area + perimeter (in pixel units): a thin
        // diagonal strip across a scene touches a few thousand pixels, not
        // its whole envelope, so the envelope alone over-refused it.
        {
            constexpr double kMaxCoveragePixels = 100.0e6; // ~0.8 GB of QSet nodes
            const QgsRectangle envelope = qg.boundingBox();
            const double pixelWidth = std::abs( gt[1] );
            const double pixelHeight = std::abs( gt[5] );
            const double envelopePixels =
                std::abs( envelope.width() / gt[1] ) * std::abs( envelope.height() / gt[5] );
            const double shapePixels =
                qg.area() / ( pixelWidth * pixelHeight ) +
                qg.length() / std::min( pixelWidth, pixelHeight ) + 4.0;
            const double coveragePixels =
                ( std::isfinite( shapePixels ) && shapePixels >= 0.0 )
                    ? std::min( envelopePixels, shapePixels )
                    : envelopePixels;
            if ( !( coveragePixels <= kMaxCoveragePixels ) ) // also refuses NaN / inf
            {
                GDALClose( vecDs );
                return fail( QStringLiteral(
                    "labelByMajority: training polygon covers ~%1 pixels (budget %2) —"
                    " tile the scene or downsample the segment map" )
                                 .arg( qulonglong( std::isfinite( coveragePixels )
                                                       ? std::min( coveragePixels, 1.0e18 ) : 0.0 ) )
                                 .arg( qulonglong( kMaxCoveragePixels ) ) );
            }
        }

        // rs_pixel_rasterizer.h contract: callers that train on the coverage
        // MUST pass \a ok and fail closed when it is false (R10-A/AN-7) —
        // without it a MEM-driver/rasterize failure is indistinguishable from
        // "zero coverage" and this polygon's votes silently vanish (#1056
        // failure mode; the training-extraction path already fails closed).
        bool rasterizeOk = true;
        const QSet<quint64> px = RsPixelRasterizer::rasterize( qg, gt, w, h, &rasterizeOk );
        if ( !rasterizeOk )
        {
            GDALClose( vecDs );
            return fail( QStringLiteral(
                "labelByMajority: coverage rasterization failed (MEM driver or "
                "GDALRasterizeGeometries error) — refusing to vote with partial coverage" ) );
        }
        for ( quint64 idx : px )
        {
            if ( idx >= static_cast<quint64>( labels.size() ) )
                continue;
            const quint32 sid = labels[static_cast<qsizetype>( idx )];
            if ( sid != 0 )
                ++votes[sid][classId];
        }
    }
    GDALClose( vecDs );

    for ( auto it = votes.constBegin(); it != votes.constEnd(); ++it )
    {
        const auto &segVotes = it.value();
        int total = 0;
        for ( auto cit = segVotes.constBegin(); cit != segVotes.constEnd(); ++cit )
            total += cit.value();
        if ( total < minLabelPixels )
            continue;
        const int bestClass = majorityKeyWithTieBreak( segVotes );
        if ( bestClass > 0 )
            result.insert( it.key(), bestClass );
    }
    return result;
}
