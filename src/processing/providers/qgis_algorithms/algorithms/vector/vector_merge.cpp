// src/processing/providers/qgis_algorithms/algorithms/vector/vector_merge.cpp
#include "vector_merge.h"

#include <processing/qgsprocessingparameters.h>
#include <processing/qgsprocessingoutputs.h>
#include <qgsmaplayer.h>
#include <qgsvectorlayer.h>
#include <qgsfeature.h>
#include <qgsfeatureiterator.h>
#include <qgsfields.h>
#include <qgsprocessingcontext.h>
#include <qgsprocessingfeedback.h>
#include <qgswkbtypes.h>
#include <qgsgeometrycollection.h>

#include <memory>

const QString VectorMergeAlgorithm::INPUT_LAYERS = QStringLiteral( "INPUT_LAYERS" );
const QString VectorMergeAlgorithm::OUTPUT = QStringLiteral( "OUTPUT" );

void VectorMergeAlgorithm::initAlgorithm( const QVariantMap & )
{
    addParameter( new QgsProcessingParameterMultipleLayers( INPUT_LAYERS, QObject::tr( "Input layers" ),
        Qgis::ProcessingSourceType::VectorAnyGeometry ) );
    addParameter( new QgsProcessingParameterFeatureSink( OUTPUT, QObject::tr( "Merged" ) ) );
}

QVariantMap VectorMergeAlgorithm::processAlgorithm( const QVariantMap &parameters, QgsProcessingContext &context, QgsProcessingFeedback *feedback )
{
    QList<QgsMapLayer *> mapLayers = parameterAsLayerList( parameters, INPUT_LAYERS, context );
    if ( mapLayers.isEmpty() )
    {
        if ( QgsVectorLayer *singleVl = parameterAsVectorLayer( parameters, INPUT_LAYERS, context ) )
            mapLayers.append( singleVl );
    }

    // Extract valid QgsVectorLayer pointers
    QList<QgsVectorLayer *> layers;
    for ( QgsMapLayer *layer : mapLayers )
    {
        if ( feedback->isCanceled() )
            break;

        QgsVectorLayer *vl = qobject_cast<QgsVectorLayer *>( layer );
        if ( vl && vl->isValid() && vl->geometryType() != Qgis::GeometryType::Null )
            layers.append( vl );
    }

    if ( layers.isEmpty() )
        throw QgsProcessingException( QObject::tr( "No valid input layers found" ) );

    // Build the union of input fields. Same-name fields keep one output
    // column; conflicting types promote that column to string rather than
    // silently dropping later layers' attributes or writing unconverted
    // values into the first layer's type (F-S-processing-14-09 / #2160).
    QgsFields outputFields;
    for ( QgsVectorLayer *vl : layers )
    {
        for ( const QgsField &sourceField : vl->fields() )
        {
            bool found = false;
            for ( QgsField &destField : outputFields )
            {
                if ( destField.name().compare( sourceField.name(), Qt::CaseInsensitive ) != 0 )
                    continue;

                found = true;
                if ( destField.type() != sourceField.type() )
                {
                    feedback->pushWarning( QObject::tr(
                        "%1 field in layer %2 has different data type than the destination layer (%3 instead of %4). "
                        "%1 field will be converted to string type." )
                        .arg( sourceField.name(), vl->name(), sourceField.typeName(), destField.typeName() ) );
                    destField.setType( QMetaType::Type::QString );
                    destField.setSubType( QMetaType::Type::UnknownType );
                    destField.setLength( 0 );
                    destField.setPrecision( 0 );
                }
                else if ( destField.type() == QMetaType::Type::QString && destField.length() < sourceField.length() )
                {
                    destField.setLength( sourceField.length() );
                }
                else if ( destField.type() == QMetaType::Type::Double && destField.precision() < sourceField.precision() )
                {
                    destField.setPrecision( sourceField.precision() );
                }
                break;
            }
            if ( !found )
                outputFields.append( sourceField );
        }
    }

    // Use the first layer to set up the sink geometry/CRS.
    QString dest;
    const Qgis::WkbType sinkWkbType = layers.first()->wkbType();
    const Qgis::GeometryType sinkGeometryClass = QgsWkbTypes::geometryType( sinkWkbType );
    std::unique_ptr<QgsFeatureSink> sink( parameterAsSink( parameters, OUTPUT, context, dest,
        outputFields, sinkWkbType, layers.first()->crs() ) );
    if ( !sink )
        throw QgsProcessingException( invalidSinkError( parameters, OUTPUT ) );

    // Copy features from all input layers
    long long totalFeatures = 0;
    for ( QgsVectorLayer *vl : layers )
        totalFeatures += vl->featureCount();

    long long current = 0;
    const QgsCoordinateReferenceSystem targetCrs = layers.first()->crs();
    for ( QgsVectorLayer *vl : layers )
    {
        if ( feedback->isCanceled() )
            break;

        const bool needsTransform = vl->crs().isValid() && targetCrs.isValid() &&
                                    vl->crs() != targetCrs;
        QgsCoordinateTransform ct;
        if ( needsTransform )
        {
            ct = QgsCoordinateTransform( vl->crs(), targetCrs, context.transformContext() );
        }

        QgsFeatureIterator it = vl->getFeatures();
        QgsFeature feat;
        const QgsFields inFields = vl->fields();
        while ( it.nextFeature( feat ) )
        {
            if ( feedback->isCanceled() )
                break;

            current++;
            if ( totalFeatures > 0 )
                feedback->setProgress( 100.0 * current / totalFeatures );

            QgsFeature outFeat( outputFields );
            QgsGeometry g = feat.geometry();
            if ( needsTransform && feat.hasGeometry() )
            {
                try
                {
                    g.transform( ct );
                }
                catch ( const QgsCsException & )
                {
                    // swarm-review PROC-F-3: a swallowed transform failure let the
                    // geometry keep its SOURCE CRS and silently corrupt every
                    // downstream spatial computation. Report and skip the feature
                    // (same policy as vector_extract_by_location).
                    if ( feedback )
                        feedback->reportError( QObject::tr( "Failed to transform feature %1 geometry" ).arg( feat.id() ) );
                    continue;
                }
            }
            // A GeometryCollection sink is the Unknown-CLASS sink the #1043
            // guard below exempts, but providers still store only collection
            // geometries in it (the memory provider refuses a bare Point).
            // Wrap a non-collection member into a one-part collection so
            // "stores every class" holds for what the sink actually accepts.
            if ( !g.isNull()
                 && QgsWkbTypes::flatType( sinkWkbType ) == Qgis::WkbType::GeometryCollection
                 && QgsWkbTypes::flatType( g.wkbType() ) != Qgis::WkbType::GeometryCollection )
            {
                auto collection = std::make_unique<QgsGeometryCollection>();
                collection->addGeometry( g.constGet()->clone() );
                g = QgsGeometry( std::move( collection ) );
            }
            outFeat.setGeometry( g );
            const QgsAttributes inAttrs = feat.attributes();
            QgsAttributes outAttrs;
            outAttrs.reserve( outputFields.count() );
            for ( const QgsField &destField : outputFields )
            {
                const int sourceIndex = inFields.lookupField( destField.name() );
                QVariant value;
                if ( sourceIndex >= 0 && sourceIndex < inAttrs.count() )
                    value = inAttrs.at( sourceIndex );
                outAttrs.append( value );
            }
            outFeat.setAttributes( outAttrs );
            // #1043: the sink is typed from the FIRST layer — a feature whose
            // geometry CLASS differs (point vs polygon vs line) cannot be
            // stored there. Memory sinks accept anything and report success,
            // so the addFeature() check alone never fires for them; the
            // merge would silently publish a mixed-class output under a
            // typed contract. Refuse it loudly instead. An Unknown-class
            // sink (Geometry-typed memory layer, generic GPKG geometry
            // table) legally stores every class and is exempt; multiplicity
            // variants (point↔multipoint) share one class and stay
            // accepted, matching what the sink actually stores.
            if ( sinkGeometryClass != Qgis::GeometryType::Unknown
                 && outFeat.hasGeometry() && outFeat.geometry().type() != sinkGeometryClass )
                throw QgsProcessingException( QObject::tr( "Could not write feature: geometry type %1 cannot be stored in the %2 output" )
                                                  .arg( QgsWkbTypes::displayString( outFeat.geometry().wkbType() ),
                                                        QgsWkbTypes::displayString( sinkWkbType ) ) );
            if ( !sink->addFeature( outFeat, QgsFeatureSink::FastInsert ) )
                throw QgsProcessingException( writeFeatureError( sink.get(), parameters, QString() ) );
        }
    }

    feedback->setProgress( 100 );
    return QVariantMap{{OUTPUT, dest}};
}
