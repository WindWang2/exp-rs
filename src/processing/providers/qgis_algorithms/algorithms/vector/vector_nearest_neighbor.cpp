// src/processing/providers/qgis_algorithms/algorithms/vector/vector_nearest_neighbor.cpp
#include "vector_nearest_neighbor.h"

#include <processing/qgsprocessingparameters.h>
#include <processing/qgsprocessingoutputs.h>
#include <qgsvectorlayer.h>
#include <qgsfeature.h>
#include <qgsfeatureiterator.h>
#include <qgsgeometry.h>
#include <qgsfields.h>
#include <qgsprocessingcontext.h>
#include <qgsprocessingfeedback.h>
#include <qgsspatialindex.h>
#include <qgswkbtypes.h>
#include <qgsdistancearea.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

const QString VectorNearestNeighborAlgorithm::INPUT = QStringLiteral( "INPUT" );
const QString VectorNearestNeighborAlgorithm::REFERENCE_LAYER = QStringLiteral( "REFERENCE_LAYER" );
const QString VectorNearestNeighborAlgorithm::MAX_DISTANCE = QStringLiteral( "MAX_DISTANCE" );
const QString VectorNearestNeighborAlgorithm::K_NEIGHBORS = QStringLiteral( "K_NEIGHBORS" );
const QString VectorNearestNeighborAlgorithm::OUTPUT = QStringLiteral( "OUTPUT" );

void VectorNearestNeighborAlgorithm::initAlgorithm( const QVariantMap & )
{
    addParameter( new QgsProcessingParameterFeatureSource( INPUT, QObject::tr( "Input layer" ),
        QList<int>() << static_cast<int>( Qgis::ProcessingSourceType::VectorAnyGeometry ) ) );

    addParameter( new QgsProcessingParameterFeatureSource( REFERENCE_LAYER, QObject::tr( "Reference layer (nearest features from)" ),
        QList<int>() << static_cast<int>( Qgis::ProcessingSourceType::VectorAnyGeometry ) ) );

    addParameter( new QgsProcessingParameterNumber( K_NEIGHBORS, QObject::tr( "Number of neighbors" ),
        Qgis::ProcessingNumberParameterType::Integer, 1, false, 1 ) );

    addParameter( new QgsProcessingParameterNumber( MAX_DISTANCE, QObject::tr( "Maximum search distance (0 = unlimited)" ),
        Qgis::ProcessingNumberParameterType::Double, 0.0, true, 0.0 ) );

    addParameter( new QgsProcessingParameterFeatureSink( OUTPUT, QObject::tr( "Nearest neighbor" ) ) );
}

QVariantMap VectorNearestNeighborAlgorithm::processAlgorithm( const QVariantMap &parameters, QgsProcessingContext &context, QgsProcessingFeedback *feedback )
{
    std::unique_ptr<QgsProcessingFeatureSource> source( parameterAsSource( parameters, INPUT, context ) );
    if ( !source )
        throw QgsProcessingException( invalidSourceError( parameters, INPUT ) );

    std::unique_ptr<QgsProcessingFeatureSource> refSource( parameterAsSource( parameters, REFERENCE_LAYER, context ) );
    if ( !refSource )
        throw QgsProcessingException( invalidSourceError( parameters, REFERENCE_LAYER ) );

    int kNeighbors = parameterAsInt( parameters, K_NEIGHBORS, context );
    double maxDistance = parameterAsDouble( parameters, MAX_DISTANCE, context );

    if ( kNeighbors < 1 )
        throw QgsProcessingException( QObject::tr( "Number of neighbors must be at least 1" ) );

    // Create output fields: original fields + distance + neighbor_id.
    // A source column of the same name used to shadow the appended field,
    // and the attribute copy below then overwrote the computed distance
    // with the input value. Unique names plus index writes keep both.
    QgsFields outputFields = source->fields();
    const auto uniqueFieldName = [&outputFields]( const QString &base ) {
        QString name = base;
        int suffix = 2;
        while ( outputFields.indexOf( name ) >= 0 )
        {
            name = QStringLiteral( "%1_%2" ).arg( base ).arg( suffix );
            ++suffix;
        }
        return name;
    };
    const QString distanceName = uniqueFieldName( QStringLiteral( "distance" ) );
    const QString neighborName = uniqueFieldName( QStringLiteral( "neighbor_id" ) );
    const int distanceIndex = outputFields.count();
    outputFields.append( QgsField( distanceName, QMetaType::Type::Double ) );
    outputFields.append( QgsField( neighborName, QMetaType::Type::LongLong ) );

    QString dest;
    // F-S-processing-14-04 (#2160): the output carries the REFERENCE features'
    // own geometry; a hardcoded Point sink rejected every line/polygon
    // reference layer at addFeature. Type it like the reference layer.
    std::unique_ptr<QgsFeatureSink> sink( parameterAsSink( parameters, OUTPUT, context, dest,
        outputFields, refSource->wkbType(), source->sourceCrs() ) );
    if ( !sink )
        throw QgsProcessingException( invalidSinkError( parameters, OUTPUT ) );

    // Build spatial index and store geometries of reference layer
    QgsSpatialIndex refIndex;
    std::map<QgsFeatureId, QgsGeometry> refGeometries;
    std::map<QgsFeatureId, QgsPointXY> refCentroids;
    QgsFeatureIterator refIt = refSource->getFeatures();
    QgsFeature refFeat;
    const bool needsTransform = refSource->sourceCrs().isValid() && source->sourceCrs().isValid() &&
                                refSource->sourceCrs() != source->sourceCrs();
    QgsCoordinateTransform ct;
    if ( needsTransform )
    {
        ct = QgsCoordinateTransform( refSource->sourceCrs(), source->sourceCrs(), context.transformContext() );
    }

    while ( refIt.nextFeature( refFeat ) )
    {
        if ( feedback->isCanceled() )
            break;
        if ( refFeat.hasGeometry() )
        {
            if ( needsTransform )
            {
                try
                {
                    QgsGeometry g = refFeat.geometry();
                    g.transform( ct );
                    refFeat.setGeometry( g );
                }
                catch ( const QgsCsException & )
                {
                    // swarm-review PROC-F-3: a swallowed transform failure let the
                    // geometry keep its SOURCE CRS and silently corrupt every
                    // downstream spatial computation. Report and skip the feature
                    // (same policy as vector_extract_by_location).
                    if ( feedback )
                        feedback->reportError( QObject::tr( "Failed to transform feature %1 geometry" ).arg( refFeat.id() ) );
                    continue;
                }
            }
            refIndex.addFeature( refFeat );
            refGeometries[refFeat.id()] = refFeat.geometry();
            // Centroids do not change while scanning input features; caching
            // them avoids recomputing every reference centroid for every input.
            refCentroids.emplace( refFeat.id(), refFeat.geometry().centroid().asPoint() );
        }
    }

    QgsDistanceArea distanceArea;
    const bool geographicDistances = source->sourceCrs().isValid() && source->sourceCrs().isGeographic();
    bool ellipsoidalDistances = false;
    if ( geographicDistances )
    {
        distanceArea.setSourceCrs( source->sourceCrs(), context.transformContext() );
        ellipsoidalDistances = distanceArea.setEllipsoid( source->sourceCrs().ellipsoidAcronym() );
        if ( ellipsoidalDistances && feedback )
            feedback->pushInfo( QObject::tr( "Input CRS is geographic; distances and MAX_DISTANCE are measured in meters on the CRS ellipsoid." ) );
        else if ( feedback )
            feedback->pushWarning( QObject::tr( "Input CRS is geographic but no ellipsoid is available; distances are planar degrees." ) );
    }
    const auto measureDistance = [&distanceArea, ellipsoidalDistances]( const QgsPointXY &a, const QgsPointXY &b ) {
        if ( ellipsoidalDistances )
            return distanceArea.measureLine( a, b );
        const double dx = a.x() - b.x();
        const double dy = a.y() - b.y();
        return std::sqrt( dx * dx + dy * dy );
    };

    QgsFeatureIterator it = source->getFeatures();
    QgsFeature feat;
    long long total = source->featureCount();
    long long current = 0;

    while ( it.nextFeature( feat ) )
    {
        if ( feedback->isCanceled() )
            break;

        current++;
        if ( total > 0 )
            feedback->setProgress( 100.0 * current / total );

        if ( !feat.hasGeometry() )
            continue;

        QgsPointXY sourcePoint = feat.geometry().centroid().asPoint();

        // Use spatial index for candidate search
        QgsRectangle searchRect;
        if ( maxDistance > 0 && !ellipsoidalDistances )
        {
            searchRect = QgsRectangle( sourcePoint.x() - maxDistance, sourcePoint.y() - maxDistance,
                                       sourcePoint.x() + maxDistance, sourcePoint.y() + maxDistance );
        }
        else
        {
            // Use a very large search area
            searchRect = QgsRectangle( -1e15, -1e15, 1e15, 1e15 );
        }

        auto candidateIds = refIndex.intersects( searchRect );

        // Calculate distances to all candidates
        struct NeighborDist
        {
            QgsFeatureId id;
            double distance;
        };
        std::vector<NeighborDist> distances;

        for ( QgsFeatureId fid : candidateIds )
        {
            const auto centroidIt = refCentroids.find( fid );
            if ( centroidIt == refCentroids.end() )
                continue;
            const QgsPointXY refPoint = centroidIt->second;
            const double dist = measureDistance( sourcePoint, refPoint );

            if ( maxDistance > 0 && dist > maxDistance )
                continue;

            distances.push_back( {fid, dist} );
        }

        // Sort by distance
        std::sort( distances.begin(), distances.end(),
            []( const NeighborDist &a, const NeighborDist &b ) { return a.distance < b.distance; } );

        // Output up to k nearest neighbors
        int count = 0;
        for ( const auto &nd : distances )
        {
            if ( count >= kNeighbors )
                break;

            QgsFeature outputFeat;
            outputFeat.setFields( outputFields, /*initAttributes=*/true );
            outputFeat.setGeometry( refGeometries[nd.id] );

            // Copy input attributes by index, then write the computed
            // columns by index so a source field named "distance" cannot
            // clobber them.
            for ( int i = 0; i < source->fields().count(); i++ )
                outputFeat.setAttribute( i, feat.attribute( i ) );
            outputFeat.setAttribute( distanceIndex, nd.distance );
            outputFeat.setAttribute( distanceIndex + 1, static_cast<qlonglong>( nd.id ) );

            if ( !sink->addFeature( outputFeat, QgsFeatureSink::FastInsert ) )
                throw QgsProcessingException( writeFeatureError( sink.get(), parameters, QString() ) );
            count++;
        }
    }

    return QVariantMap{{OUTPUT, dest}};
}
