// src/processing/providers/gdal_tools/algorithms/gdal_retile.cpp
#include "gdal_retile.h"

#include <processing/qgsprocessingparameters.h>
#include <qgsrasterlayer.h>

void GdalRetileAlgorithm::initAlgorithm(const QVariantMap &configuration)
{
    addInputRasterLayerParameter("INPUT", "Input raster layer");
    addParameter(new QgsProcessingParameterString("TILE_SIZE", "Tile size (e.g. 256x256)",
                                                    "256x256", false));
    addParameter(new QgsProcessingParameterFolderDestination("OUTPUT_DIR", "Output directory"));
}

QStringList GdalRetileAlgorithm::buildArgs(const QVariantMap &parameters,
                                             QgsProcessingContext &context,
                                             QgsProcessingFeedback *feedback)
{
    Q_UNUSED(context);
    Q_UNUSED(feedback);

    QStringList args;

    QString tileSize = parameters.value("TILE_SIZE", "256x256").toString();
    QStringList parts = tileSize.split("x");
    // F-S-processing-08-03 (#2160): a malformed TILE_SIZE used to fall back
    // to the GDAL default silently.
    // EN-08-F12: a syntactically numeric but non-positive tile ("0x256")
    // slipped past that check and produced a nonsense -ps grid; dimensions
    // must be >= 1.
    bool numeric = parts.size() == 2;
    if (numeric) {
        for (const QString &part : parts) {
            bool ok = false;
            const int dim = part.trimmed().toInt(&ok);
            if (!ok || dim < 1) { numeric = false; break; }
        }
    }
    if (!numeric)
        throw QgsProcessingException(
            QStringLiteral("TILE_SIZE must be 'WxH' with positive dimensions (got '%1')").arg(tileSize));
    {
        args << "-ps" << parts[0] << parts[1];
    }

    args << "-targetDir" << parameters.value("OUTPUT_DIR").toString();
    args << rasterLayerSource(parameters.value("INPUT"));

    return args;
}
