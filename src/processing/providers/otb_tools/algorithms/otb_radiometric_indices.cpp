// src/processing/providers/otb_tools/algorithms/otb_radiometric_indices.cpp
#include "otb_radiometric_indices.h"

#include <processing/qgsprocessingparameters.h>
#include <qgsrasterlayer.h>

void OtbRadiometricIndicesAlgorithm::initAlgorithm(const QVariantMap &configuration)
{
    addParameter(new QgsProcessingParameterRasterLayer("INPUT", "Input raster"));
    addParameter(new QgsProcessingParameterString("LIST", "Indices list (e.g. NDVI)", "NDVI", false, false));
    // F-S-processing-11-02 (#2160): buildArgs consumed BLUE_CHANNEL..
    // MIR_CHANNEL (fixed 1..5 mapping broke non-BGRN band orders) without
    // declaring any of them — GUI users could not remap the bands.
    addParameter(new QgsProcessingParameterNumber("BLUE_CHANNEL", "Blue band index (1-based)",
                                                  Qgis::ProcessingNumberParameterType::Integer, 1, false, 1));
    addParameter(new QgsProcessingParameterNumber("GREEN_CHANNEL", "Green band index (1-based)",
                                                  Qgis::ProcessingNumberParameterType::Integer, 2, false, 1));
    addParameter(new QgsProcessingParameterNumber("RED_CHANNEL", "Red band index (1-based)",
                                                  Qgis::ProcessingNumberParameterType::Integer, 3, false, 1));
    addParameter(new QgsProcessingParameterNumber("NIR_CHANNEL", "NIR band index (1-based)",
                                                  Qgis::ProcessingNumberParameterType::Integer, 4, false, 1));
    addParameter(new QgsProcessingParameterNumber("MIR_CHANNEL", "MIR band index (1-based)",
                                                  Qgis::ProcessingNumberParameterType::Integer, 5, false, 1));
    addParameter(new QgsProcessingParameterRasterDestination("OUTPUT", "Output raster (indices)"));
}

QStringList OtbRadiometricIndicesAlgorithm::buildArgs(const QVariantMap &parameters,
                                                      QgsProcessingContext &context,
                                                      QgsProcessingFeedback *feedback)
{
    Q_UNUSED(context);
    Q_UNUSED(feedback);

    QStringList args;
    args << "-in" << rasterLayerSource(parameters.value("INPUT"));

    QString list = parameters.value("LIST", "NDVI").toString().trimmed();
    if (!list.isEmpty()) {
        if (!list.contains(":")) {
            // Default to Vegetation category for common indices
            if (list.compare("NDWI", Qt::CaseInsensitive) == 0 ||
                list.compare("NDTI", Qt::CaseInsensitive) == 0) {
                list = "Water:" + list.toUpper();
            } else {
                list = "Vegetation:" + list.toUpper();
            }
        }
        args << "-list" << list;
    }

    int blue = parameters.value("BLUE_CHANNEL", 1).toInt();
    int green = parameters.value("GREEN_CHANNEL", 2).toInt();
    int red = parameters.value("RED_CHANNEL", 3).toInt();
    int nir = parameters.value("NIR_CHANNEL", 4).toInt();
    int mir = parameters.value("MIR_CHANNEL", 5).toInt();
    args << "-channels.blue" << QString::number(blue)
         << "-channels.green" << QString::number(green)
         << "-channels.red" << QString::number(red)
         << "-channels.nir" << QString::number(nir)
         << "-channels.mir" << QString::number(mir);

    args << "-out" << parameters.value("OUTPUT").toString();

    return args;
}
