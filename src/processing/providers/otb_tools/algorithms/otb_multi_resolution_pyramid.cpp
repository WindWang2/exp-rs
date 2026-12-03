// src/processing/providers/otb_tools/algorithms/otb_multi_resolution_pyramid.cpp
#include "otb_multi_resolution_pyramid.h"

#include <processing/qgsprocessingparameters.h>
#include <qgsrasterlayer.h>

void OtbMultiResolutionPyramidAlgorithm::initAlgorithm(const QVariantMap &configuration)
{
    Q_UNUSED(configuration);

    addParameter(new QgsProcessingParameterRasterLayer("INPUT", "Input raster"));
    addParameter(new QgsProcessingParameterNumber("LEVELS", "Number of resolution levels",
                                                  Qgis::ProcessingNumberParameterType::Integer, 5, false, 1, 20));

    // F-S-processing-11-04 (#2160): the wrapper used to ADVERTISE a
    // resampling METHOD it never forwarded, while consuming an undeclared
    // SFACTOR. The OTB application exposes no resampling choice, so the dead
    // METHOD is removed and the real SFACTOR parameter is declared.
    addParameter(new QgsProcessingParameterNumber("SFACTOR", "Scale factor between levels",
                                                  Qgis::ProcessingNumberParameterType::Integer, 2, false, 1));

    addParameter(new QgsProcessingParameterRasterDestination("OUTPUT", "Output raster (pyramid)"));
}

QStringList OtbMultiResolutionPyramidAlgorithm::buildArgs(const QVariantMap &parameters,
                                                           QgsProcessingContext &context,
                                                           QgsProcessingFeedback *feedback)
{
    Q_UNUSED(context);
    Q_UNUSED(feedback);

    QStringList args;
    args << "-in" << rasterLayerSource(parameters.value("INPUT"));
    args << "-level" << QString::number(parameters.value("LEVELS", 5).toInt());
    args << "-sfactor" << QString::number(parameters.value("SFACTOR", 2).toInt());
    args << "-out" << parameters.value("OUTPUT").toString();

    return args;
}
