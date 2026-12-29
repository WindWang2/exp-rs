// src/processing/providers/gdal_tools/algorithms/gdal_proximity.cpp
#include "gdal_proximity.h"

#include <processing/qgsprocessingparameters.h>
#include <qgsrasterlayer.h>

#include <cmath>

void GdalProximityAlgorithm::initAlgorithm(const QVariantMap &configuration)
{
    addInputRasterLayerParameter("INPUT", "Input raster layer");

    addParameter(new QgsProcessingParameterNumber("MAX_DISTANCE", "Maximum distance (pixels)",
                                                   Qgis::ProcessingNumberParameterType::Double,
                                                   QVariant(), false, 0.0));

    addParameter(new QgsProcessingParameterString("TARGET_VALUE", "Target pixel value",
                                                   QVariant(), false, true));

    addParameter(new QgsProcessingParameterString("EXTRA", "Additional GDAL arguments",
                                                   QVariant(), false, true));

    addOutputRasterLayerParameter("OUTPUT", "Output proximity raster");
}

QStringList GdalProximityAlgorithm::buildArgs(const QVariantMap &parameters,
                                                QgsProcessingContext &context,
                                                QgsProcessingFeedback *feedback)
{
    Q_UNUSED(context);
    Q_UNUSED(feedback);

    // Options precede the positional srcfile/dstfile: trailing options are
    // documented nowhere and a C++-ported GDAL argument parser can treat them
    // as extra positional arguments (the whole option block used to follow
    // INPUT/OUTPUT here).
    QStringList args;

    if (parameters.contains("MAX_DISTANCE") && !parameters.value("MAX_DISTANCE").toString().isEmpty()) {
        bool ok = false;
        const double maxDist = parameters.value("MAX_DISTANCE").toDouble(&ok);
        // EN-08-F12: non-numeric or negative MAX_DISTANCE used to fall into
        // the `> 0` flag gate and vanish silently — the run then measured to
        // the GDAL default with no trace of the requested value. Explicit
        // garbage now refuses; 0 stays legal (it equals the GDAL default).
        if (!ok || !std::isfinite(maxDist) || maxDist < 0.0) {
            throw QgsProcessingException(
                QObject::tr("MAX_DISTANCE must be a finite value of zero or greater (got '%1')")
                    .arg(parameters.value("MAX_DISTANCE").toString()));
        }
        if (maxDist > 0) {
            args << "-maxdist" << QString::number(maxDist);
        }
    }

    if (parameters.contains("TARGET_VALUE") && !parameters.value("TARGET_VALUE").toString().isEmpty()) {
        args << "-values" << parameters.value("TARGET_VALUE").toString();
    }

    if (parameters.contains("EXTRA") && !parameters.value("EXTRA").toString().isEmpty()) {
        args << QProcess::splitCommand(parameters.value("EXTRA").toString());
    }

    args << rasterLayerSource(parameters.value("INPUT"));

    args << parameters.value("OUTPUT").toString();

    return args;
}
