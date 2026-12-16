// src/processing/providers/otb_tools/algorithms/otb_binary_morphological.cpp
#include "otb_binary_morphological.h"

#include <processing/qgsprocessingparameters.h>
#include <qgsrasterlayer.h>

void OtbBinaryMorphologicalAlgorithm::initAlgorithm(const QVariantMap &configuration)
{
    addParameter(new QgsProcessingParameterRasterLayer("INPUT", "Input raster (binary)"));
    addParameter(new QgsProcessingParameterNumber("RADIUS", "Structuring element radius",
                                                   Qgis::ProcessingNumberParameterType::Integer, 3, false, 1));
    // buildArgs forwards -channel; declare it so GUI/CLI callers can actually
    // choose the band instead of the value being silently fixed to 1.
    addParameter(new QgsProcessingParameterNumber("CHANNEL", "Selected channel",
                                                   Qgis::ProcessingNumberParameterType::Integer, 1, false, 1));

    QStringList operators;
    operators << "dilate" << "erode" << "opening" << "closing";
    addParameter(new QgsProcessingParameterEnum("OPERATOR", "Morphological operator", operators, false, 0));

    addParameter(new QgsProcessingParameterRasterDestination("OUTPUT", "Output raster"));
}

QStringList OtbBinaryMorphologicalAlgorithm::buildArgs(const QVariantMap &parameters,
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
