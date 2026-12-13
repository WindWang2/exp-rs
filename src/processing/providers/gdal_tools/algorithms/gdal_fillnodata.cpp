// src/processing/providers/gdal_tools/algorithms/gdal_fillnodata.cpp
#include "gdal_fillnodata.h"

#include <processing/qgsprocessingparameters.h>
#include <qgsrasterlayer.h>

#include <cmath>

void GdalFillNodataAlgorithm::initAlgorithm(const QVariantMap &configuration)
{
    addInputRasterLayerParameter("INPUT", "Input raster layer");

    addParameter(new QgsProcessingParameterNumber("MAX_DISTANCE", "Maximum search distance (pixels)",
                                                   Qgis::ProcessingNumberParameterType::Double,
                                                   QVariant(), false, 0.0));

    addParameter(new QgsProcessingParameterNumber("SMOOTH_ITERATIONS", "Number of smoothing iterations",
                                                   Qgis::ProcessingNumberParameterType::Integer,
                                                   0, false, 0));

    addParameter(new QgsProcessingParameterString("EXTRA", "Additional GDAL arguments",
                                                   QVariant(), false, true));

    addOutputRasterLayerParameter("OUTPUT", "Output filled raster");
}

QStringList GdalFillNodataAlgorithm::buildArgs(const QVariantMap &parameters,
                                                 QgsProcessingContext &context,
                                                 QgsProcessingFeedback *feedback)
{
    Q_UNUSED(context);
    Q_UNUSED(feedback);

    QStringList args;

    if (parameters.contains("MAX_DISTANCE") && !parameters.value("MAX_DISTANCE").isNull()
        && !parameters.value("MAX_DISTANCE").toString().isEmpty()) {
        const double maxDist = parameters.value("MAX_DISTANCE").toDouble();
        if (!std::isfinite(maxDist) || maxDist < 0.0) {
            throw QgsProcessingException(QObject::tr("MAX_DISTANCE must be a finite, non-negative value"));
        }
        // Zero is an explicit user choice and must reach the tool; omitting
        // -md silently reverts gdal_fillnodata to its own default (100 px).
        args << "-md" << QString::number(maxDist, 'g', 15);
    }

    if (parameters.contains("SMOOTH_ITERATIONS") && !parameters.value("SMOOTH_ITERATIONS").toString().isEmpty()) {
        int smoothIters = parameters.value("SMOOTH_ITERATIONS").toInt();
        if (smoothIters > 0) {
            args << "-si" << QString::number(smoothIters);
        }
    }

    // Options precede the positional srcfile/dstfile: trailing options are
    // documented nowhere and a C++-ported GDAL argument parser can treat them
    // as extra positional arguments.
    if (parameters.contains("EXTRA") && !parameters.value("EXTRA").toString().isEmpty()) {
        args << QProcess::splitCommand(parameters.value("EXTRA").toString());
    }

    args << rasterLayerSource(parameters.value("INPUT"));

    args << parameters.value("OUTPUT").toString();

    return args;
}
