// src/processing/providers/gdal_tools/algorithms/gdal_sieve.cpp
#include "gdal_sieve.h"

#include <processing/qgsprocessingparameters.h>
#include <qgsrasterlayer.h>

void GdalSieveAlgorithm::initAlgorithm(const QVariantMap &configuration)
{
    addInputRasterLayerParameter("INPUT", "Input raster layer");

    addParameter(new QgsProcessingParameterNumber("THRESHOLD", "Minimum polygon size (pixels)",
                                                   Qgis::ProcessingNumberParameterType::Integer,
                                                   2, false, 0));

    addParameter(new QgsProcessingParameterString("EXTRA", "Additional GDAL arguments",
                                                   QVariant(), false, true));

    addOutputRasterLayerParameter("OUTPUT", "Output sieved raster");
}

QStringList GdalSieveAlgorithm::buildArgs(const QVariantMap &parameters,
                                            QgsProcessingContext &context,
                                            QgsProcessingFeedback *feedback)
{
    Q_UNUSED(context);
    Q_UNUSED(feedback);

    QStringList args;

    // EN-08-F12: a non-numeric or negative THRESHOLD used to fold to 0/absurd
    // through the unchecked toInt() and the tool sieved with an undeclared
    // minimum polygon size. Refuse explicitly (0 is legal — "any size").
    bool thresholdOk = false;
    const int threshold = parameters.value("THRESHOLD", 2).toInt(&thresholdOk);
    if (!thresholdOk || threshold < 0) {
        throw QgsProcessingException(
            QObject::tr("THRESHOLD must be an integer of zero or greater (got '%1')")
                .arg(parameters.value("THRESHOLD", 2).toString()));
    }
    args << "-st" << QString::number(threshold);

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
