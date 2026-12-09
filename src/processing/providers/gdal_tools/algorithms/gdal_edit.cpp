// src/processing/providers/gdal_tools/algorithms/gdal_edit.cpp
#include "gdal_edit.h"

#include <processing/qgsprocessingparameters.h>
#include <qgsrasterlayer.h>

#include <cmath>

void GdalEditAlgorithm::initAlgorithm(const QVariantMap &configuration)
{
    Q_UNUSED(configuration);

    addInputRasterLayerParameter("INPUT", QObject::tr("Input raster (edited in place)"));

    addCrsParameter("TARGET_CRS", QObject::tr("Assign SRS (-a_srs)"));

    addParameter(new QgsProcessingParameterNumber(
        "NODATA", QObject::tr("Assign nodata value (-a_nodata)"),
        Qgis::ProcessingNumberParameterType::Double, QVariant(), true));

    addParameter(new QgsProcessingParameterNumber(
        "X_RES", QObject::tr("Pixel width (-tr)"), Qgis::ProcessingNumberParameterType::Double,
        QVariant(), true));
    addParameter(new QgsProcessingParameterNumber(
        "Y_RES", QObject::tr("Pixel height (-tr)"), Qgis::ProcessingNumberParameterType::Double,
        QVariant(), true));

    addParameter(new QgsProcessingParameterString(
        "UNITS", QObject::tr("Assign raster units (-units)"), QVariant(), false, true));

    addParameter(new QgsProcessingParameterBoolean(
        "READ_ONLY", QObject::tr("Open in read-only mode (-ro)"), false));

    addParameter(new QgsProcessingParameterBoolean(
        "STATS", QObject::tr("Compute raster statistics (-stats)"), false));

    addParameter(new QgsProcessingParameterString(
        "EXTRA", QObject::tr("Additional GDAL arguments"), QVariant(), false, true));
}

QStringList GdalEditAlgorithm::buildArgs(const QVariantMap &parameters,
                                         QgsProcessingContext &context,
                                         QgsProcessingFeedback *feedback)
{
    Q_UNUSED(feedback);

    QStringList args;

    if (parameters.value("READ_ONLY", false).toBool()) {
        args << "-ro";
    }

    // A CRS parameter arrives either as a QgsCoordinateReferenceSystem QVariant
    // (the processing dialog's QgsProcessingCrsWidgetWrapper) or as a string
    // (MCP/CLI). QVariant::toString() on the former yields an empty string, so
    // -a_srs was silently dropped and the edit reported success without
    // assigning the SRS; valueAsString() is the contract-compliant conversion
    // (#2221, same fix as gdaltransform/gdal_warp/ogr2ogr).
    // Null-safe: the parameter map is empty until initAlgorithm() runs (the
    // processing framework always calls it; a bare algorithm object does
    // not), and parameterDefinition() returns nullptr for an unbuilt map
    // (processing review on #2221). Fall back to the string form so the
    // algorithm never dereferences a null definition.
    bool targetCrsOk = false;
    QString targetCrs;
    if (const QgsProcessingParameterDefinition *crsDef =
            parameterDefinition(QStringLiteral("TARGET_CRS"))) {
        targetCrs = crsDef->valueAsString(parameters.value(QStringLiteral("TARGET_CRS")),
                                          context, targetCrsOk);
    } else {
        targetCrs = parameters.value("TARGET_CRS").toString();
    }
    // Gate on the value: the CRS valueAsString string form leaves ok unset
    // (see gdaltransform.cpp), and the definition-less fallback never sets it.
    if (!targetCrs.isEmpty()) {
        args << "-a_srs" << targetCrs;
    }

    if (parameters.contains("NODATA") && !parameters.value("NODATA").isNull()) {
        args << "-a_nodata" << QString::number(parameters.value("NODATA").toDouble(), 'g', 15);
    }

    const bool hasXRes = parameters.contains("X_RES") && !parameters.value("X_RES").isNull();
    const bool hasYRes = parameters.contains("Y_RES") && !parameters.value("Y_RES").isNull();
    if (hasXRes != hasYRes) {
        throw QgsProcessingException(
            QObject::tr("Both X_RES and Y_RES must be specified together for -tr"));
    }
    if (hasXRes && hasYRes) {
        const double xRes = parameters.value("X_RES").toDouble();
        const double yRes = parameters.value("Y_RES").toDouble();
        // gdal_edit rewrites the input geotransform in place. Zero/negative
        // pixel width (or a zero height) is never a valid resolution; a
        // negative height is tolerated because GDAL uses the sign to encode
        // row orientation. Non-finite input must never reach -tr either.
        if (!std::isfinite(xRes) || !std::isfinite(yRes) || xRes <= 0.0 || yRes == 0.0) {
            throw QgsProcessingException(
                QObject::tr("X_RES must be positive and Y_RES must be non-zero"));
        }
        args << "-tr"
             << QString::number(xRes, 'g', 15)
             << QString::number(yRes, 'g', 15);
    }

    const QString units = parameters.value("UNITS").toString();
    if (!units.isEmpty()) {
        args << "-units" << units;
    }

    if (parameters.value("STATS", false).toBool()) {
        args << "-stats";
    }

    if (parameters.contains("EXTRA") && !parameters.value("EXTRA").toString().isEmpty()) {
        args << QProcess::splitCommand(parameters.value("EXTRA").toString());
    }

    args << rasterLayerSource(parameters.value("INPUT"));

    return args;
}