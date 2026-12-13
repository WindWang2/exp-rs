// src/processing/providers/qgis_algorithms/algorithms/vector/vector_buffer.cpp
#include "vector_buffer.h"

#include <processing/qgsprocessingparameters.h>
#include <processing/qgsprocessingoutputs.h>
#include <qgsvectorlayer.h>
#include <qgsfeature.h>
#include <qgsfeatureiterator.h>
#include <qgsgeometry.h>
#include <qgsfields.h>
#include <qgsprocessingcontext.h>
#include <qgsprocessingfeedback.h>
#include <qgswkbtypes.h>

const QString VectorBufferAlgorithm::INPUT = QStringLiteral( "INPUT" );
const QString VectorBufferAlgorithm::DISTANCE = QStringLiteral( "DISTANCE" );
const QString VectorBufferAlgorithm::CAP_STYLE = QStringLiteral( "CAP_STYLE" );
const QString VectorBufferAlgorithm::SEGMENTS = QStringLiteral( "SEGMENTS" );
const QString VectorBufferAlgorithm::OUTPUT = QStringLiteral( "OUTPUT" );

void VectorBufferAlgorithm::initAlgorithm( const QVariantMap & )
{
    addParameter( new QgsProcessingParameterFeatureSource( INPUT, QObject::tr( "Input layer" ),
        QList<int>() << static_cast<int>( Qgis::ProcessingSourceType::VectorAnyGeometry ) ) );

    addParameter( new QgsProcessingParameterDistance( DISTANCE, QObject::tr( "Distance" ),
        100.0, INPUT, false ) );

    QStringList capStyles;
    capStyles << QObject::tr( "Round" ) << QObject::tr( "Flat" ) << QObject::tr( "Square" );
    addParameter( new QgsProcessingParameterEnum( CAP_STYLE, QObject::tr( "Cap style" ),
        capStyles, false, 0 ) );

    addParameter( new QgsProcessingParameterNumber( SEGMENTS, QObject::tr( "Segments" ),
        Qgis::ProcessingNumberParameterType::Integer, 25, false, 1 ) );

    addParameter( new QgsProcessingParameterFeatureSink( OUTPUT, QObject::tr( "Buffered" ) ) );
}

QVariantMap VectorBufferAlgorithm::processAlgorithm( const QVariantMap &parameters, QgsProcessingContext &context, QgsProcessingFeedback *feedback )
{
    std::unique_ptr<QgsProcessingFeatureSource> source( parameterAsSource( parameters, INPUT, context ) );
    if ( !source )
        throw QgsProcessingException( invalidSourceError( parameters, INPUT ) );

    double distance = parameterAsDouble( parameters, DISTANCE, context );
    int capStyle = parameterAsEnum( parameters, CAP_STYLE, context );
    int segments = parameterAsInt( parameters, SEGMENTS, context );

    QString dest;
    std::unique_ptr<QgsFeatureSink> sink( parameterAsSink( parameters, OUTPUT, context, dest,
        source->fields(), Qgis::WkbType::MultiPolygon, source->sourceCrs() ) );
    if ( !sink )
        throw QgsProcessingException( invalidSinkError( parameters, OUTPUT ) );

    QgsFeatureIterator it = source->getFeatures();
    QgsFeature feat;
    long long total = source->featureCount();
    long long current = 0;
    long long noGeometryCount = 0;
    long long emptyBufferCount = 0;

    while ( it.nextFeature( feat ) )
    {
        if ( feedback->isCanceled() )
            break;

        current++;
        if ( total > 0 )
            feedback->setProgress( 100.0 * current / total );

        if ( !feat.hasGeometry() )
        {
            ++noGeometryCount;
            continue;
        }

        Qgis::EndCapStyle endCap = Qgis::EndCapStyle::Round;
        if ( capStyle == 1 )
            endCap = Qgis::EndCapStyle::Flat;
        else if ( capStyle == 2 )
            endCap = Qgis::EndCapStyle::Square;

        QgsFeature outputFeat = feat;
        const QgsGeometry buffered = feat.geometry().buffer( distance, segments, endCap, Qgis::JoinStyle::Round, 2.0 );
        if ( buffered.isNull() )
            throw QgsProcessingException( QObject::tr( "Buffer operation failed for feature %1: %2" )
                                              .arg( feat.id() )
                                              .arg( buffered.lastError() ) );
        if ( buffered.isEmpty() )
        {
            // A large negative polygon buffer can legitimately collapse to
            // empty; count it instead of silently dropping the feature.
            ++emptyBufferCount;
            continue;
        }
        outputFeat.setGeometry( buffered );
        if ( !sink->addFeature( outputFeat, QgsFeatureSink::FastInsert ) )
            throw QgsProcessingException( writeFeatureError( sink.get(), parameters, QString() ) );
    }

    if ( noGeometryCount > 0 )
        feedback->pushWarning( QObject::tr( "%1 input feature(s) had no geometry and were skipped" ).arg( noGeometryCount ) );
    if ( emptyBufferCount > 0 )
        feedback->pushWarning( QObject::tr( "%1 buffer operation(s) collapsed to empty geometry and were skipped" ).arg( emptyBufferCount ) );

    return QVariantMap{{OUTPUT, dest}};
}
