// src/processing/providers/gdal_tools/algorithms/gdal_dem.cpp
#include "gdal_dem.h"

#include <processing/qgsprocessingparameters.h>
#include <qgsrasterlayer.h>

#include <cmath>
#include <limits>

void GdalDemAlgorithm::initAlgorithm(const QVariantMap &configuration)
{
    addInputRasterLayerParameter("INPUT", "Input raster layer");

    QStringList modes;
    modes << "hillshade" << "slope" << "aspect" << "TRI" << "TPI" << "roughness";
    addParameter(new QgsProcessingParameterEnum("MODE", "Analysis mode", modes, false, 0));
    // Horizontal-to-vertical scale (-s) and vertical exaggeration (-z).
    // Without -s a geographic (degree) DEM is treated as if its horizontal
    // units were metres, so slope/aspect/hillshade are wrong by ~1e5.
    // EN-08-F12: both must be strictly positive (0 divides by zero inside
    // gdal_dem) — the advertised minimum says so instead of 0.0.
    constexpr double kSmallestPositive = std::numeric_limits<double>::min();
    addParameter(new QgsProcessingParameterNumber(
      "SCALE", "Ratio of vertical units to horizontal units (-s)",
      Qgis::ProcessingNumberParameterType::Double, 1.0, false, kSmallestPositive));
    addParameter(new QgsProcessingParameterNumber(
      "ZFACTOR", "Vertical exaggeration (-z)",
      Qgis::ProcessingNumberParameterType::Double, 1.0, false, kSmallestPositive));

    addOutputRasterLayerParameter("OUTPUT", "Output raster layer");
}

QStringList GdalDemAlgorithm::buildArgs(const QVariantMap &parameters,
                                         QgsProcessingContext &context,
                                         QgsProcessingFeedback *feedback)
{
    Q_UNUSED(context);
    Q_UNUSED(feedback);

    QStringList args;

    QStringList modes;
    modes << "hillshade" << "slope" << "aspect" << "TRI" << "TPI" << "roughness";
    int modeIndex = parameters.value("MODE").toInt();
    QString mode = modes.value(modeIndex, "hillshade");
    args << mode;

    // EN-08-F12: a provided SCALE/ZFACTOR outside its domain used to be
    // silently DROPPED (the flag-skip gate doubled as validation), so the
    // product was written at the un-exaggerated default while the run
    // reported success with the requested value. Explicit garbage now
    // refuses; 1.0 legitimately skips the flag (it IS the default).
    const double scale = parameters.value("SCALE", 1.0).toDouble();
    if (parameters.contains("SCALE") && !parameters.value("SCALE").toString().isEmpty()
        && (!std::isfinite(scale) || scale <= 0.0))
        throw QgsProcessingException(
            QObject::tr("SCALE must be a finite value greater than zero (got '%1')")
                .arg(parameters.value("SCALE").toString()));
    if (std::isfinite(scale) && scale > 0.0 && scale != 1.0)
        args << "-s" << QString::number(scale, 'g', 15);
    const double zFactor = parameters.value("ZFACTOR", 1.0).toDouble();
    if (parameters.contains("ZFACTOR") && !parameters.value("ZFACTOR").toString().isEmpty()
        && (!std::isfinite(zFactor) || zFactor <= 0.0))
        throw QgsProcessingException(
            QObject::tr("ZFACTOR must be a finite value greater than zero (got '%1')")
                .arg(parameters.value("ZFACTOR").toString()));
    if (std::isfinite(zFactor) && zFactor > 0.0 && zFactor != 1.0)
        args << "-z" << QString::number(zFactor, 'g', 15);

    args << rasterLayerSource(parameters.value("INPUT"));
    args << parameters.value("OUTPUT").toString();

    return args;
}
