// src/processing/providers/gdal_tools/algorithms/gdal_warp.cpp
#include "gdal_warp.h"

#include <processing/qgsprocessingparameters.h>
#include <qgscoordinatereferencesystem.h>
#include <qgsexception.h>
#include <qgsrasterlayer.h>
#include <qgsrectangle.h>

void GdalWarpAlgorithm::initAlgorithm(const QVariantMap &configuration)
{
    addInputRasterLayerParameter("INPUT", "Input raster layer");
    addCrsParameter("TARGET_CRS", "Target CRS (leave empty to skip reprojection)");
    addExtentParameter("EXTENT");
    addParameter(new QgsProcessingParameterString("EXTRA", "Additional arguments", QVariant(), false, true));
    addOutputRasterLayerParameter("OUTPUT", "Output raster layer");
}

QStringList GdalWarpAlgorithm::buildArgs(const QVariantMap &parameters,
                                          QgsProcessingContext &context,
                                          QgsProcessingFeedback *feedback)
{
    Q_UNUSED(feedback);

    QStringList args;
    args << QStringLiteral( "-overwrite" );

    // A CRS parameter arrives either as a QgsCoordinateReferenceSystem QVariant
    // (the processing dialog's QgsProcessingCrsWidgetWrapper) or as a string
    // (MCP/CLI). QVariant::toString() on the former yields an empty string, so
    // -t_srs was silently dropped and the output kept the source CRS while the
    // run reported a successful reprojection; valueAsString() is the
    // contract-compliant conversion (#2221).
    bool targetCrsOk = false;
    const QString targetCrs = parameterDefinition(QStringLiteral("TARGET_CRS"))
                                  ->valueAsString(parameters.value(QStringLiteral("TARGET_CRS")), context, targetCrsOk);
    // Gate on the value: the CRS valueAsString string form leaves ok unset
    // (see gdaltransform.cpp) — an ok-gated call drops every string CRS.
    if (!targetCrs.isEmpty()) {
        args << "-t_srs" << targetCrs;
    }

    if (parameters.contains("EXTENT") && !parameters.value("EXTENT").toString().isEmpty()) {
        // The extent may carry a CRS suffix; transform it into the warp's
        // destination CRS (explicit TARGET_CRS, else the input raster's CRS)
        // before formatting -te. A raw comma split used to drop CRS-carrying
        // values or clip in the wrong coordinate system.
        const QVariant extentValue = parameters.value("EXTENT");
        QgsCoordinateReferenceSystem destCrs(targetCrs);
        if (!destCrs.isValid()) {
            QgsRasterLayer *inputLayer = QgsProcessingParameters::parameterAsRasterLayer(
              parameterDefinition("INPUT"), parameters.value("INPUT"), context);
            if (inputLayer)
                destCrs = inputLayer->crs();
        }
        QgsRectangle rect;
        if (destCrs.isValid()) {
            rect = QgsProcessingParameters::parameterAsExtent(
              parameterDefinition("EXTENT"), extentValue, context, destCrs);
        }
        if (rect.isNull() || !rect.isFinite()) {
            // No resolvable destination CRS: a bare numeric extent keeps the
            // legacy positional mapping; a CRS-carrying value cannot be
            // transformed and must refuse.
            const QStringList parts = extentValue.toString().split( ',' );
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
                    QStringLiteral("EXTENT could not be resolved/transformed (got '%1')")
                        .arg(extentValue.toString()));
            args << "-te" << parts[0].trimmed() << parts[2].trimmed()
                 << parts[1].trimmed() << parts[3].trimmed();
        }
        else
        {
            args << "-te" << QString::number(rect.xMinimum(), 'g', 15)
                 << QString::number(rect.yMinimum(), 'g', 15)
                 << QString::number(rect.xMaximum(), 'g', 15)
                 << QString::number(rect.yMaximum(), 'g', 15);
        }
    }

    if (parameters.contains("EXTRA") && !parameters.value("EXTRA").toString().isEmpty()) {
        args << QProcess::splitCommand(parameters.value("EXTRA").toString());
    }

    args << rasterLayerSource(parameters.value("INPUT"));
    args << parameters.value("OUTPUT").toString();

    return args;
}
