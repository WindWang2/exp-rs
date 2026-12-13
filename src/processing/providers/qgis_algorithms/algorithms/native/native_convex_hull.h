// native_convex_hull.h
#pragma once

#include <processing/qgsprocessingalgorithm.h>
#include "processing/algorithm_help_catalog.h"
#include <processing/qgsprocessingparameters.h>
#include <processing/qgsprocessingoutputs.h>
#include <qgsfeature.h>
#include <qgsfeatureiterator.h>
#include <qgsgeometry.h>
#include <qgsfields.h>
#include <qgsprocessingcontext.h>
#include <qgsprocessingfeedback.h>
#include <qgswkbtypes.h>

class QgsConvexHullAlgorithm : public QgsProcessingAlgorithm
{
public:
    QgsConvexHullAlgorithm() = default;
    QString name() const override { return QStringLiteral( "convexhull" ); }
    QString displayName() const override { return QObject::tr( "Convex Hull" ); }
    QString group() const override { return QObject::tr( "Vector geometry" ); }
    QString groupId() const override { return QStringLiteral( "vectorgeometry" ); }
    QStringList tags() const override { return { QObject::tr( "convex" ), QObject::tr( "hull" ), QObject::tr( "envelope" ) }; }
    QString shortDescription() const override
    {
        return SicnuAlgorithmHelp::shortDescription( name(), displayName() );
    }
    QString shortHelpString() const override
    {
        return SicnuAlgorithmHelp::shortHelpString( name(), displayName(), QString(), tags() );
    }

    QgsProcessingAlgorithm *createInstance() const override { return new QgsConvexHullAlgorithm(); }

protected:
    void initAlgorithm( const QVariantMap & ) override
    {
        addParameter( new QgsProcessingParameterFeatureSource( QStringLiteral( "INPUT" ), QObject::tr( "Input layer" ),
            QList<int>() << static_cast<int>( Qgis::ProcessingSourceType::VectorAnyGeometry ) ) );
        addParameter( new QgsProcessingParameterFeatureSink( QStringLiteral( "OUTPUT" ), QObject::tr( "Convex Hull" ) ) );
    }

    QVariantMap processAlgorithm( const QVariantMap &parameters, QgsProcessingContext &context, QgsProcessingFeedback *feedback ) override
    {
        std::unique_ptr<QgsProcessingFeatureSource> source( parameterAsSource( parameters, QStringLiteral( "INPUT" ), context ) );
        if ( !source )
            throw QgsProcessingException( invalidSourceError( parameters, QStringLiteral( "INPUT" ) ) );

        QString dest;
        // F-S-processing-12-04 (#2160): the sink type follows the geometry the
        // per-feature hull can actually produce. A MULTIPOINT feature's hull
        // is a POLYGON, but the sink inherited MultiPoint and the writer
        // rejected/mangled it; every other input type keeps its own hull type
        // (hull of a polygon is a polygon, of a single part it stays that
        // part) — mirror upstream QGIS semantics.
        const Qgis::WkbType inputType = source->wkbType();
        const Qgis::WkbType outputType =
            QgsWkbTypes::flatType( inputType ) == Qgis::WkbType::MultiPoint
                ? Qgis::WkbType::Polygon
                : inputType;
        std::unique_ptr<QgsFeatureSink> sink( parameterAsSink( parameters, QStringLiteral( "OUTPUT" ), context, dest,
            source->fields(), outputType, source->sourceCrs() ) );
        if ( !sink )
            throw QgsProcessingException( invalidSinkError( parameters, QStringLiteral( "OUTPUT" ) ) );

        QgsFeatureIterator it = source->getFeatures();
        QgsFeature feat;
        long long total = source->featureCount();
        long long current = 0;

        while ( it.nextFeature( feat ) )
        {
            if ( feedback->isCanceled() ) break;
            current++;
            if ( total > 0 ) feedback->setProgress( 100.0 * current / total );

            // Upstream parity (qgsalgorithmconvexhull.cpp): a feature WITHOUT
            // usable geometry is still emitted unchanged — dropping it loses
            // the attribute row and desynchronizes the output count from the
            // input layer.
            if ( feat.hasGeometry() && !feat.geometry().isEmpty() )
            {
                QgsFeature outputFeat = feat;
                outputFeat.setGeometry( feat.geometry().convexHull() );
                if (!sink->addFeature( outputFeat, QgsFeatureSink::FastInsert ))
                    throw QgsProcessingException(writeFeatureError(sink.get(), parameters, QString()));
            }
            else
            {
                if (!sink->addFeature( feat, QgsFeatureSink::FastInsert ))
                    throw QgsProcessingException(writeFeatureError(sink.get(), parameters, QString()));
            }
        }

        return QVariantMap{{QStringLiteral( "OUTPUT" ), dest}};
    }
};
