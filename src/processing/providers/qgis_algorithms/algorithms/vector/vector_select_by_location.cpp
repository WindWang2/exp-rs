// src/processing/providers/qgis_algorithms/algorithms/vector/vector_select_by_location.cpp
#include "vector_select_by_location.h"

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

const QString VectorSelectByLocationAlgorithm::INPUT = QStringLiteral( "INPUT" );
const QString VectorSelectByLocationAlgorithm::INTERSECT = QStringLiteral( "INTERSECT" );
const QString VectorSelectByLocationAlgorithm::PREDICATE = QStringLiteral( "PREDICATE" );
const QString VectorSelectByLocationAlgorithm::OUTPUT = QStringLiteral( "OUTPUT" );

void VectorSelectByLocationAlgorithm::initAlgorithm( const QVariantMap & )
{
    addParameter( new QgsProcessingParameterFeatureSource( INPUT, QObject::tr( "Select features from" ),
        QList<int>() << static_cast<int>( Qgis::ProcessingSourceType::VectorAnyGeometry ) ) );

    addParameter( new QgsProcessingParameterFeatureSource( INTERSECT, QObject::tr( "By comparing to the features from" ),
        QList<int>() << static_cast<int>( Qgis::ProcessingSourceType::VectorAnyGeometry ) ) );

    QStringList predicates;
    predicates << QObject::tr( "intersects" )
               << QObject::tr( "contains" )
               << QObject::tr( "within" )
               << QObject::tr( "equals" )
               << QObject::tr( "touches" )
               << QObject::tr( "overlaps" )
               << QObject::tr( "crosses" )
               << QObject::tr( "disjoint" );
    addParameter( new QgsProcessingParameterEnum( PREDICATE, QObject::tr( "Where the features" ),
        predicates, false, 0 ) );

    addParameter( new QgsProcessingParameterFeatureSink( OUTPUT, QObject::tr( "Selected (location)" ) ) );
}

QVariantMap VectorSelectByLocationAlgorithm::processAlgorithm( const QVariantMap &parameters, QgsProcessingContext &context, QgsProcessingFeedback *feedback )
{
    std::unique_ptr<QgsProcessingFeatureSource> source( parameterAsSource( parameters, INPUT, context ) );
    if ( !source )
        throw QgsProcessingException( invalidSourceError( parameters, INPUT ) );

    std::unique_ptr<QgsProcessingFeatureSource> intersectSource( parameterAsSource( parameters, INTERSECT, context ) );
    if ( !intersectSource )
        throw QgsProcessingException( invalidSourceError( parameters, INTERSECT ) );

    int predicateIdx = parameterAsEnum( parameters, PREDICATE, context );
    if ( predicateIdx < 0 || predicateIdx > 7 )
        throw QgsProcessingException( QObject::tr( "Unsupported spatial predicate index: %1" ).arg( predicateIdx ) );

    QString dest;
    std::unique_ptr<QgsFeatureSink> sink( parameterAsSink( parameters, OUTPUT, context, dest,
        source->fields(), source->wkbType(), source->sourceCrs() ) );
    if ( !sink )
        throw QgsProcessingException( invalidSinkError( parameters, OUTPUT ) );

    // Build spatial index on intersect layer for efficiency
    QgsSpatialIndex spatialIndex;
    std::map<QgsFeatureId, QgsGeometry> intersectGeometries;
    QgsFeatureIterator intersectIt = intersectSource->getFeatures();
    QgsFeature intersectFeat;
    const bool needsTransform = intersectSource->sourceCrs().isValid() && source->sourceCrs().isValid() &&
                                intersectSource->sourceCrs() != source->sourceCrs();
    QgsCoordinateTransform ct;
    if ( needsTransform )
    {
        ct = QgsCoordinateTransform( intersectSource->sourceCrs(), source->sourceCrs(), context.transformContext() );
    }

    while ( intersectIt.nextFeature( intersectFeat ) )
    {
        if ( feedback->isCanceled() )
            break;
        if ( intersectFeat.hasGeometry() )
        {
            QgsGeometry g = intersectFeat.geometry();
            if ( needsTransform )
            {
                try
                {
                    g.transform( ct );
                    intersectFeat.setGeometry( g );
                }
                catch ( const QgsCsException & )
                {
                    // swarm-review PROC-F-3: a swallowed transform failure let the
                    // geometry keep its SOURCE CRS and silently corrupt every
                    // downstream spatial computation. Report and skip the feature
                    // (same policy as vector_extract_by_location).
                    if ( feedback )
                        feedback->reportError( QObject::tr( "Failed to transform feature %1 geometry" ).arg( intersectFeat.id() ) );
                    continue;
                }
            }
            spatialIndex.addFeature( intersectFeat );
            intersectGeometries[intersectFeat.id()] = g;
        }
    }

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

        // Quick bounding-box filter using spatial index
        auto candidateIds = spatialIndex.intersects( feat.geometry().boundingBox() );

        bool match = false;
        if ( predicateIdx == 7 ) // disjoint: matches if NO spatial relationship exists
        {
            match = true;
            for ( QgsFeatureId fid : candidateIds )
            {
                const auto geomIt = intersectGeometries.find( fid );
                if ( geomIt == intersectGeometries.end() )
                    throw QgsProcessingException( QObject::tr( "Spatial index returned an unknown intersect feature id" ) );
                const QgsGeometry &interGeom = geomIt->second;
                if ( feat.geometry().intersects( interGeom ) )
                {
                    match = false;
                    break;
                }
            }
        }
        else
        {
            for ( QgsFeatureId fid : candidateIds )
            {
                const auto geomIt = intersectGeometries.find( fid );
                if ( geomIt == intersectGeometries.end() )
                    throw QgsProcessingException( QObject::tr( "Spatial index returned an unknown intersect feature id" ) );
                const QgsGeometry &interGeom = geomIt->second;
                switch ( predicateIdx )
                {
                    case 0: match = feat.geometry().intersects( interGeom ); break;
                    case 1: match = feat.geometry().contains( interGeom ); break;
                    case 2: match = feat.geometry().within( interGeom ); break;
                    case 3: match = feat.geometry().equals( interGeom ); break;
                    case 4: match = feat.geometry().touches( interGeom ); break;
                    case 5: match = feat.geometry().overlaps( interGeom ); break;
                    case 6: match = feat.geometry().crosses( interGeom ); break;
                }
                if ( match )
                    break;
            }
        }

        if ( match )
            if ( !sink->addFeature( feat, QgsFeatureSink::FastInsert ) )
                throw QgsProcessingException( writeFeatureError( sink.get(), parameters, QString() ) );
    }

    return QVariantMap{{OUTPUT, dest}};
}
