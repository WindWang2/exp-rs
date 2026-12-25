// study_spatial.cpp — buffer summary + GDAL adapter.
#include "study/study_spatial.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QVector>

#include <cfloat>
#include <cmath>
#include <limits>
#include <new>

#include "gdal.h"
#include "gdal_priv.h"
#include "ogr_spatialref.h"

namespace sicnu::study
{
namespace
{

Diagnostic spatialError( const QString &code, const QString &message )
{
    Diagnostic d;
    d.code = code;
    d.message = message;
    d.severity = sicnu::data::DiagnosticSeverity::Error;
    return d;
}

bool strictIntegerMember( const QJsonObject &json, const QString &member, qint64 &out )
{
    const QJsonValue value = json.value( member );
    if ( !value.isDouble() || !std::isfinite( value.toDouble() )
         || std::floor( value.toDouble() ) != value.toDouble() || value.toDouble() < 0.0 )
        return false;
    out = static_cast<qint64>( value.toDouble() );
    return true;
}

bool strictDoubleMember( const QJsonObject &json, const QString &member, double &out )
{
    const QJsonValue value = json.value( member );
    if ( !value.isDouble() || !std::isfinite( value.toDouble() ) )
        return false;
    out = value.toDouble();
    return true;
}

} // namespace

QJsonObject SpatialDifferenceSummary::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "schema_version" ), kSpatialSummarySchemaVersion );
    json.insert( QStringLiteral( "baseline_path" ), baselinePath );
    json.insert( QStringLiteral( "run_path" ), runPath );
    json.insert( QStringLiteral( "total_pixels" ), static_cast<double>( totalPixels ) );
    json.insert( QStringLiteral( "valid_pixels" ), static_cast<double>( validPixels ) );
    json.insert( QStringLiteral( "changed_pixels" ), static_cast<double>( changedPixels ) );
    json.insert( QStringLiteral( "changed_percent" ), changedPercent );
    json.insert( QStringLiteral( "mean_abs_diff" ), meanAbsDiff );
    json.insert( QStringLiteral( "max_abs_diff" ), maxAbsDiff );
    json.insert( QStringLiteral( "rms_diff" ), rmsDiff );
    return json;
}

Result<SpatialDifferenceSummary> SpatialDifferenceSummary::fromJson( const QJsonObject &json )
{
    const QJsonValue version = json.value( QStringLiteral( "schema_version" ) );
    // Compare in the double domain (X-EN-02-F04): narrowing a huge finite
    // integral double to int is undefined behavior — the floor check above
    // already guarantees integrality, so a direct double comparison is the
    // whole contract.
    if ( !version.isDouble() || std::floor( version.toDouble() ) != version.toDouble()
         || version.toDouble() != static_cast<double>( kSpatialSummarySchemaVersion ) )
        return Result<SpatialDifferenceSummary>::failure( spatialError(
            QStringLiteral( "study.spatial_unsupported_version" ),
            QStringLiteral( "spatial summary requires schema_version %1" )
                .arg( kSpatialSummarySchemaVersion ) ) );
    SpatialDifferenceSummary summary;
    summary.baselinePath = json.value( QStringLiteral( "baseline_path" ) ).toString();
    summary.runPath = json.value( QStringLiteral( "run_path" ) ).toString();
    if ( !strictIntegerMember( json, QStringLiteral( "total_pixels" ), summary.totalPixels )
         || !strictIntegerMember( json, QStringLiteral( "valid_pixels" ), summary.validPixels )
         || !strictIntegerMember( json, QStringLiteral( "changed_pixels" ), summary.changedPixels )
         || !strictDoubleMember( json, QStringLiteral( "changed_percent" ), summary.changedPercent )
         || !strictDoubleMember( json, QStringLiteral( "mean_abs_diff" ), summary.meanAbsDiff )
         || !strictDoubleMember( json, QStringLiteral( "max_abs_diff" ), summary.maxAbsDiff )
         || !strictDoubleMember( json, QStringLiteral( "rms_diff" ), summary.rmsDiff )
         || summary.validPixels > summary.totalPixels
         || summary.changedPixels > summary.validPixels )
        return Result<SpatialDifferenceSummary>::failure( spatialError(
            QStringLiteral( "study.spatial_invalid_type" ),
            QStringLiteral( "spatial summary counts must be non-negative integers and metrics finite numbers" ) ) );
    return Result<SpatialDifferenceSummary>::success( summary );
}

SpatialDifferenceSummary summarizeBufferDifference( const QString &baselinePath,
                                                    const QString &runPath,
                                                    const float *baseline,
                                                    const float *run, qint64 count,
                                                    double epsilon )
{
    SpatialDifferenceSummary summary;
    summary.baselinePath = baselinePath;
    summary.runPath = runPath;
    summary.totalPixels = count;

    double absSum = 0.0;
    double squaredSum = 0.0;
    for ( qint64 i = 0; i < count; ++i )
    {
        const float a = baseline[i];
        const float b = run[i];
        // NaN marks invalid — the pixel carries no evidence in either raster.
        if ( !std::isfinite( a ) || !std::isfinite( b ) )
            continue;
        ++summary.validPixels;
        const double diff = std::fabs( static_cast<double>( a ) - static_cast<double>( b ) );
        absSum += diff;
        squaredSum += diff * diff;
        if ( diff > summary.maxAbsDiff )
            summary.maxAbsDiff = diff;
        if ( diff > epsilon )
            ++summary.changedPixels;
    }
    if ( summary.validPixels > 0 )
    {
        const double n = static_cast<double>( summary.validPixels );
        summary.meanAbsDiff = absSum / n;
        summary.rmsDiff = std::sqrt( squaredSum / n );
        summary.changedPercent =
            100.0 * static_cast<double>( summary.changedPixels ) / n;
    }
    return summary;
}

GdalRasterDifferenceSummarizer::GdalRasterDifferenceSummarizer( double epsilon )
    : m_epsilon( epsilon )
{
}

Result<SpatialDifferenceSummary> GdalRasterDifferenceSummarizer::summarize(
    const QString &baselinePath, const QString &runPath ) const
{
    GDALAllRegister();

    // RAII close guard (the house GDAL pattern uses raw datasets).
    struct DatasetGuard
    {
        GDALDataset *dataset = nullptr;
        ~DatasetGuard()
        {
            if ( dataset )
                GDALClose( dataset );
        }
    };

    DatasetGuard baselineGuard;
    baselineGuard.dataset = GDALDataset::Open( baselinePath.toUtf8().constData(),
                                               GDAL_OF_READONLY | GDAL_OF_RASTER );
    if ( !baselineGuard.dataset )
        return Result<SpatialDifferenceSummary>::failure( spatialError(
            QStringLiteral( "study.spatial_unreadable" ),
            QStringLiteral( "cannot open baseline raster %1" ).arg( baselinePath ) ) );
    DatasetGuard runGuard;
    runGuard.dataset = GDALDataset::Open( runPath.toUtf8().constData(),
                                          GDAL_OF_READONLY | GDAL_OF_RASTER );
    if ( !runGuard.dataset )
        return Result<SpatialDifferenceSummary>::failure( spatialError(
            QStringLiteral( "study.spatial_unreadable" ),
            QStringLiteral( "cannot open run raster %1" ).arg( runPath ) ) );
    GDALDataset *baseline = baselineGuard.dataset;
    GDALDataset *run = runGuard.dataset;

    // Grid equality: dimensions, geotransform and CRS. A study compares the
    // SAME frame under DIFFERENT parameters — anything else is a registration
    // problem and is refused, not papered over.
    if ( baseline->GetRasterXSize() != run->GetRasterXSize()
         || baseline->GetRasterYSize() != run->GetRasterYSize() )
        return Result<SpatialDifferenceSummary>::failure( spatialError(
            QStringLiteral( "study.spatial_mismatch" ),
            QStringLiteral( "raster dimensions differ (%1x%2 vs %3x%4)" )
                .arg( baseline->GetRasterXSize() )
                .arg( baseline->GetRasterYSize() )
                .arg( run->GetRasterXSize() )
                .arg( run->GetRasterYSize() ) ) );

    double baselineGeotransform[6] = {};
    double runGeotransform[6] = {};
    const bool baselineHasGeotransform =
        baseline->GetGeoTransform( baselineGeotransform ) == CE_None;
    const bool runHasGeotransform = run->GetGeoTransform( runGeotransform ) == CE_None;
    if ( baselineHasGeotransform != runHasGeotransform
         || ( baselineHasGeotransform
              && !std::equal( baselineGeotransform, baselineGeotransform + 6,
                              runGeotransform ) ) )
        return Result<SpatialDifferenceSummary>::failure(
            spatialError( QStringLiteral( "study.spatial_mismatch" ),
                          QStringLiteral( "raster geotransforms differ" ) ) );

    const OGRSpatialReference *baselineCrs = baseline->GetSpatialRef();
    const OGRSpatialReference *runCrs = run->GetSpatialRef();
    const bool bothCrs = baselineCrs && runCrs;
    const bool noCrs = !baselineCrs && !runCrs;
    if ( !noCrs
         && ( !bothCrs || !baselineCrs->IsSame( const_cast<OGRSpatialReference *>( runCrs ) ) ) )
        return Result<SpatialDifferenceSummary>::failure(
            spatialError( QStringLiteral( "study.spatial_mismatch" ),
                          QStringLiteral( "raster CRS differ" ) ) );

    GDALRasterBand *baselineBand = baseline->GetRasterBand( 1 );
    GDALRasterBand *runBand = run->GetRasterBand( 1 );
    if ( !baselineBand || !runBand )
        return Result<SpatialDifferenceSummary>::failure(
            spatialError( QStringLiteral( "study.spatial_unreadable" ),
                          QStringLiteral( "rasters must have at least one band" ) ) );

    const int width = baseline->GetRasterXSize();
    const int height = baseline->GetRasterYSize();
    const qint64 count = static_cast<qint64>( width ) * height;
    if ( count > kMaxSpatialComparePixels )
        return Result<SpatialDifferenceSummary>::failure(
            spatialError( QStringLiteral( "study.spatial_too_large" ),
                          QStringLiteral( "raster holds %1 pixels; whole-raster"
                                          " comparison caps at %2 — tile the input"
                                          " instead" )
                              .arg( count )
                              .arg( kMaxSpatialComparePixels ) ) );

    QVector<float> baselineBuffer;
    QVector<float> runBuffer;
    try
    {
        baselineBuffer.resize( count );
        runBuffer.resize( count );
    }
    catch ( const std::bad_alloc & )
    {
        return Result<SpatialDifferenceSummary>::failure(
            spatialError( QStringLiteral( "study.spatial_too_large" ),
                          QStringLiteral( "not enough memory to compare the rasters" ) ) );
    }
    if ( baselineBand->RasterIO( GF_Read, 0, 0, width, height, baselineBuffer.data(), width,
                                 height, GDT_Float32, 0, 0, nullptr )
             != CE_None
         || runBand->RasterIO( GF_Read, 0, 0, width, height, runBuffer.data(), width, height,
                               GDT_Float32, 0, 0, nullptr )
             != CE_None )
        return Result<SpatialDifferenceSummary>::failure(
            spatialError( QStringLiteral( "study.spatial_unreadable" ),
                          QStringLiteral( "cannot read raster pixels" ) ) );

    // Nodata is no evidence: mask it before summarizing.
    int baselineHasNodata = 0;
    int runHasNodata = 0;
    const double baselineNodata = baselineBand->GetNoDataValue( &baselineHasNodata );
    const double runNodata = runBand->GetNoDataValue( &runHasNodata );
    // RasterIO above forced every sample through Float32. A nodata marker that
    // cannot survive that same conversion exactly can never be equal to a
    // decoded sample, so comparing it in double would leave the marker
    // unmasked and fabricate a huge difference.
    const auto nodataAsFloat = []( double value, float &out ) {
        if ( !std::isfinite( value ) || value < -FLT_MAX || value > FLT_MAX )
            return false;
        out = static_cast<float>( value );
        return static_cast<double>( out ) == value;
    };
    float baselineNodataFloat = 0.0f;
    float runNodataFloat = 0.0f;
    const bool useBaselineNodata = baselineHasNodata != 0
                                   && nodataAsFloat( baselineNodata, baselineNodataFloat );
    const bool useRunNodata = runHasNodata != 0
                              && nodataAsFloat( runNodata, runNodataFloat );
    for ( qint64 i = 0; i < count; ++i )
    {
        if ( useBaselineNodata && baselineBuffer.at( i ) == baselineNodataFloat )
            baselineBuffer[i] = std::numeric_limits<float>::quiet_NaN();
        if ( useRunNodata && runBuffer.at( i ) == runNodataFloat )
            runBuffer[i] = std::numeric_limits<float>::quiet_NaN();
    }

    return Result<SpatialDifferenceSummary>::success( summarizeBufferDifference(
        baselinePath, runPath, baselineBuffer.constData(), runBuffer.constData(), count,
        m_epsilon ) );
}

} // namespace sicnu::study
