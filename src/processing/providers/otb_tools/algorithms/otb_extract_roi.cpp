// src/processing/providers/otb_tools/algorithms/otb_extract_roi.cpp
#include "otb_extract_roi.h"

#include <processing/qgsprocessingparameters.h>
#include <qgscoordinatereferencesystem.h>
#include <qgsexception.h>
#include <qgsrasterlayer.h>
#include <qgsrectangle.h>

void OtbExtractRoiAlgorithm::initAlgorithm(const QVariantMap &configuration)
{
    addParameter(new QgsProcessingParameterRasterLayer("INPUT", "Input raster"));
    addParameter(new QgsProcessingParameterExtent("EXTENT", "Region of interest extent"));
    addParameter(new QgsProcessingParameterRasterDestination("OUTPUT", "Output raster"));
}

QStringList OtbExtractRoiAlgorithm::buildArgs(const QVariantMap &parameters,
                                               QgsProcessingContext &context,
                                               QgsProcessingFeedback *feedback)
{
    Q_UNUSED(context);
    Q_UNUSED(feedback);

    QStringList args;
    args << "-in" << rasterLayerSource(parameters.value("INPUT"));

    if (parameters.contains("EXTENT") && !parameters.value("EXTENT").isNull()) {
        const QVariant value = parameters.value("EXTENT");
        // OTB's -mode.extent.unit phy expects the IMAGE's coordinates: the
        // extent parameter is expressed in the project/CRS-suffixed frame, so
        // transform it into the input raster's CRS before formatting.
        QgsRasterLayer *inputLayer = QgsProcessingParameters::parameterAsRasterLayer(
          parameterDefinition("INPUT"), parameters.value("INPUT"), context);
        const QgsCoordinateReferenceSystem rasterCrs =
          inputLayer ? inputLayer->crs() : QgsCoordinateReferenceSystem();
        QgsRectangle rect;
        if (rasterCrs.isValid()) {
            rect = QgsProcessingParameters::parameterAsExtent(
              parameterDefinition("EXTENT"), value, context, rasterCrs);
        }
        if (rect.isNull() || rect.isEmpty() || !rect.isFinite()) {
            // No raster CRS resolvable (e.g. a fixture path): a bare numeric
            // extent keeps the documented positional mapping, but a
            // CRS-suffixed value that cannot be transformed must refuse
            // rather than silently run the FULL image.
            const QStringList parts = value.toString().split( ',' );
            bool numeric = parts.size() == 4;
            if ( numeric )
            {
                for ( const QString &part : parts )
                {
                    bool ok = false;
                    part.trimmed().toDouble( &ok );
                    if ( !ok )
                    {
                        numeric = false;
                        break;
                    }
                }
            }
            if ( !numeric )
                throw QgsProcessingException(
                  QStringLiteral("EXTENT could not be resolved in the raster CRS (got '%1')")
                    .arg(value.toString()));
            rect = QgsRectangle( parts[0].trimmed().toDouble(), parts[2].trimmed().toDouble(),
                                 parts[1].trimmed().toDouble(), parts[3].trimmed().toDouble() );
        }
        args << "-mode" << "extent"
             << "-mode.extent.unit" << "phy"
             << "-mode.extent.ulx" << QString::number(rect.xMinimum(), 'f', 6)
             << "-mode.extent.uly" << QString::number(rect.yMaximum(), 'f', 6)
             << "-mode.extent.lrx" << QString::number(rect.xMaximum(), 'f', 6)
             << "-mode.extent.lry" << QString::number(rect.yMinimum(), 'f', 6);
    }

    args << "-out" << parameters.value("OUTPUT").toString();

    return args;
}
