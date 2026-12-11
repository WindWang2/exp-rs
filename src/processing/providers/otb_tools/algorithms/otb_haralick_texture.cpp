// src/processing/providers/otb_tools/algorithms/otb_haralick_texture.cpp
#include "otb_haralick_texture.h"

#include <processing/qgsprocessingparameters.h>
#include <qgsrasterlayer.h>

void OtbHaralickTextureAlgorithm::initAlgorithm(const QVariantMap &configuration)
{
    addParameter(new QgsProcessingParameterRasterLayer("INPUT", "Input raster"));
    addParameter(new QgsProcessingParameterNumber("RADIUS", "Texture radius",
                                                   Qgis::ProcessingNumberParameterType::Integer, 3, false, 1));
    // F-S-processing-11-03 (#2160): buildArgs reads -channel from CHANNEL but
    // the wrapper never declared it — GUI users could not configure the band.
    addParameter(new QgsProcessingParameterNumber("CHANNEL", "Selected channel",
                                                  Qgis::ProcessingNumberParameterType::Integer, 1, false, 1));
    // OTB requires -texture: without it HaralickTextureExtraction refuses the
    // command line. simple = 8 classical features on the raw image.
    addParameter(new QgsProcessingParameterEnum(
      "TEXTURE", "Texture set", QStringList{ QStringLiteral( "simple" ),
                                            QStringLiteral( "advanced" ),
                                            QStringLiteral( "standard" ) },
      false, 0));
    addParameter(new QgsProcessingParameterRasterDestination("OUTPUT", "Output raster (textures)"));
}

QStringList OtbHaralickTextureAlgorithm::buildArgs(const QVariantMap &parameters,
                                                   QgsProcessingContext &context,
                                                   QgsProcessingFeedback *feedback)
{
    Q_UNUSED(context);
    Q_UNUSED(feedback);

    QStringList args;
    args << "-in" << rasterLayerSource(parameters.value("INPUT"));
    int radius = parameters.value("RADIUS", 3).toInt();
    args << "-parameters.xrad" << QString::number(radius);
    args << "-parameters.yrad" << QString::number(radius);
    args << "-channel" << QString::number(parameters.value("CHANNEL", 1).toInt());
    static const QStringList textures{ QStringLiteral( "simple" ), QStringLiteral( "advanced" ),
                                       QStringLiteral( "standard" ) };
    const int textureIndex = parameters.value("TEXTURE", 0).toInt();
    args << "-texture" << textures.value(textureIndex, QStringLiteral( "simple" ));
    args << "-out" << parameters.value("OUTPUT").toString();

    return args;
}
