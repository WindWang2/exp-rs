// src/processing/providers/otb_tools/algorithms/otb_gray_scale_morphological.cpp
#include "otb_gray_scale_morphological.h"

#include <processing/qgsprocessingparameters.h>
#include <qgsrasterlayer.h>

void OtbGrayScaleMorphologicalAlgorithm::initAlgorithm(const QVariantMap &configuration)
{
    Q_UNUSED(configuration);

    addParameter(new QgsProcessingParameterRasterLayer("INPUT", "Input raster"));
    addParameter(new QgsProcessingParameterNumber("RADIUS", "Structuring element radius",
                                                  Qgis::ProcessingNumberParameterType::Integer, 3, false, 1));
    // F-S-processing-11-03 (#2160): buildArgs reads -channel from CHANNEL but
    // the wrapper never declared it — GUI users could not configure the band.
    addParameter(new QgsProcessingParameterNumber("CHANNEL", "Selected channel",
                                                  Qgis::ProcessingNumberParameterType::Integer, 1, false, 1));

    QStringList operators;
    operators << "dilate" << "erode" << "opening" << "closing";
    addParameter(new QgsProcessingParameterEnum("OPERATOR", "Morphological operator", operators, false, 0));

    addParameter(new QgsProcessingParameterRasterDestination("OUTPUT", "Output raster"));
}

QStringList OtbGrayScaleMorphologicalAlgorithm::buildArgs(const QVariantMap &parameters,
                                                           QgsProcessingContext &context,
                                                           QgsProcessingFeedback *feedback)
{
    Q_UNUSED(context);
    Q_UNUSED(feedback);

    QStringList args;
    args << "-in" << rasterLayerSource(parameters.value("INPUT"));
    int radius = parameters.value("RADIUS", 3).toInt();
    args << "-structype" << "ball"
         << "-structype.ball.xradius" << QString::number(radius)
         << "-structype.ball.yradius" << QString::number(radius);
    args << "-channel" << QString::number(parameters.value("CHANNEL", 1).toInt());

    QStringList operators = {"dilate", "erode", "opening", "closing"};
    QString selectedOp = operators.value(parameters.value("OPERATOR").toInt(), "dilate");
    args << "-filter" << selectedOp;

    args << "-out" << parameters.value("OUTPUT").toString();

    return args;
}
