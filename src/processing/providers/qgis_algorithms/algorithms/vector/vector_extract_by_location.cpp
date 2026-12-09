// src/processing/providers/qgis_algorithms/algorithms/vector/vector_extract_by_location.cpp
#include "vector_extract_by_location.h"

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

const QString VectorExtractByLocationAlgorithm::INPUT = QStringLiteral( "INPUT" );
const QString VectorExtractByLocationAlgorithm::INTERSECT = QStringLiteral( "INTERSECT" );
const QString VectorExtractByLocationAlgorithm::PREDICATE = QStringLiteral( "PREDICATE" );
const QString VectorExtractByLocationAlgorithm::OUTPUT = QStringLiteral( "OUTPUT" );

void VectorExtractByLocationAlgorithm::initAlgorithm( const QVariantMap & )
{
    addParameter( new QgsProcessingParameterFeatureSource( INPUT, QObject::tr( "Extract features from" ),
        QList<int>() << static_cast<int>( Qgis::ProcessingSourceType::VectorAnyGeometry ) ) );

    addParameter( new QgsProcessingParameterFeatureSource( INTERSECT, QObject::tr( "By comparing to the features from" ),
        QList<int>() << static_cast<int>( Qgis::ProcessingSourceType::VectorAnyGeometry ) ) );

    // F-S-processing-14-07 (#2160): the enum order must match the sibling
    // location algorithms (select_by_location / spatial_query), where index 1
    // is contains and 2 is within — extract had them swapped, so the same
    // integer meant the opposite predicate on the two surfaces.
    QStringList predicates;
    predicates << QObject::tr( "intersect" )
               << QObject::tr( "contain" )
               << QObject::tr( "are within" )
               << QObject::tr( "equal" )
               << QObject::tr( "touch" )
               << QObject::tr( "overlap" )
               << QObject::tr( "cross" )
               << QObject::tr( "are disjoint" );
    addParameter( new QgsProcessingParameterEnum( PREDICATE, QObject::tr( "Where the features" ),
        predicates, false, 0 ) );

    addParameter( new QgsProcessingParameterFeatureSink( OUTPUT, QObject::tr( "Extracted (location)" ) ) );
}

QVariantMap VectorExtractByLocationAlgorithm::processAlgorithm( const QVariantMap &parameters, QgsProcessingContext &context, QgsProcessingFeedback *feedback )
{
    std::unique_ptr<QgsProcessingFeatureSource> source( parameterAsSource( parameters, INPUT, context ) );
    if ( !source )
        throw QgsProcessingException( invalidSourceError( parameters, INPUT ) );

    std::unique_ptr<QgsProcessingFeatureSource> intersectSource( parameterAsSource( parameters, INTERSECT, context ) );
    if ( !intersectSource )
        throw QgsProcessingException( invalidSourceError( parameters, INTERSECT ) );

    int predicateIdx = parameterAsEnum( parameters, PREDICATE, context );

    QString dest;
    std::unique_ptr<QgsFeatureSink> sink( parameterAsSink( parameters, OUTPUT, context, dest,
        source->fields(), source->wkbType(), source->sourceCrs() ) );
    if ( !sink )
        throw QgsProcessingException( invalidSinkError( parameters, OUTPUT ) );

    // Build spatial index on intersect layer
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
                    if ( feedback )
                        feedback->reportError( QObject::tr( "Failed to transform intersect feature %1 geometry" ).arg( intersectFeat.id() ) );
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

        auto candidateIds = spatialIndex.intersects( feat.geometry().boundingBox() );

        const auto geometryForId = [&intersectGeometries]( QgsFeatureId fid ) -> const QgsGeometry & {
            const auto geomIt = intersectGeometries.find( fid );
            if ( geomIt == intersectGeometries.end() )
                throw QgsProcessingException( QObject::tr( "Spatial index returned an unknown intersect feature id" ) );
            return geomIt->second;
        };
        const auto predicateResult = [this]( QgsGeometry inputGeom, const QgsGeometry &otherGeom, int idx ) -> bool {
            bool result = false;
            switch ( idx )
            {
                case 0: result = inputGeom.intersects( otherGeom ); break;
                case 1: result = inputGeom.contains( otherGeom ); break;
                case 2: result = inputGeom.within( otherGeom ); break;
                case 3: result = inputGeom.equals( otherGeom ); break;
                case 4: result = inputGeom.touches( otherGeom ); break;
                case 5: result = inputGeom.overlaps( otherGeom ); break;
                case 6: result = inputGeom.crosses( otherGeom ); break;
                case 7: result = !inputGeom.intersects( otherGeom ); break;
            }
            if ( !result && !inputGeom.lastError().isEmpty() )
                throw QgsProcessingException( QObject::tr( "Location predicate evaluation failed: %1" ).arg( inputGeom.lastError() ) );
            return result;
        };

        bool match = false;
        if ( predicateIdx == 7 ) // disjoint
        {
            match = true;
            for ( QgsFeatureId fid : candidateIds )
            {
                if ( !predicateResult( feat.geometry(), geometryForId( fid ), 7 ) )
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
                match = predicateResult( feat.geometry(), geometryForId( fid ), predicateIdx );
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
