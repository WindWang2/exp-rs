#include "gdal_rasterize.h"

#include <gdal.h>
#include <processing/qgsprocessingparameters.h>
#include <qgscoordinatereferencesystem.h>
#include <qgsexception.h>
#include <qgsrectangle.h>
#include <qgsvectorlayer.h>
#include <algorithm>

#include "processing/gdal/gdal_dataset_wrapper.h" // ensureGdalInit

void GdalRasterizeAlgorithm::initAlgorithm(const QVariantMap &configuration)
{
    addInputVectorLayerParameter("INPUT", "Input vector layer");

    addParameter(new QgsProcessingParameterRasterLayer("RASTER_TEMPLATE", "Raster template (optional)",
                                                        QVariant(), true));

    addParameter(new QgsProcessingParameterString("FIELD", "Attribute field for burn value",
                                                   QVariant(), false, true));

    addParameter(new QgsProcessingParameterNumber("BURN_VALUE", "Fixed burn value",
                                                   Qgis::ProcessingNumberParameterType::Double,
                                                   1.0, false, 0.0));

    addParameter(new QgsProcessingParameterExtent("EXTENT", "Output extent (used when no template)"));

    addParameter(new QgsProcessingParameterNumber("WIDTH", "Output raster width (pixels)",
                                                   Qgis::ProcessingNumberParameterType::Integer,
                                                   0, false, 0));

    addParameter(new QgsProcessingParameterNumber("HEIGHT", "Output raster height (pixels)",
                                                   Qgis::ProcessingNumberParameterType::Integer,
                                                   0, false, 0));

    addParameter(new QgsProcessingParameterString("EXTRA", "Additional GDAL arguments",
                                                   QVariant(), false, true));

    addOutputRasterLayerParameter("OUTPUT", "Output raster layer");
}

QStringList GdalRasterizeAlgorithm::buildArgs(const QVariantMap &parameters,
                                                QgsProcessingContext &context,
                                                QgsProcessingFeedback *feedback)
{
    Q_UNUSED(context);
    Q_UNUSED(feedback);

    QStringList args;

    // Burn value: either from field or fixed value
    if (parameters.contains("FIELD") && !parameters.value("FIELD").toString().isEmpty()) {
        args << "-a" << parameters.value("FIELD").toString();
    } else {
        double burnValue = parameters.value("BURN_VALUE", 1.0).toDouble();
        args << "-burn" << QString::number(burnValue);
    }

    // Template raster. The direct GDAL C API probe below needs registered
    // drivers: every other GDAL entry point in the repository goes through
    // ensureGdalInit() (thread-safe, once per process) instead of assuming
    // some earlier caller registered them.
    ensureGdalInit();
    if (parameters.contains("RASTER_TEMPLATE") && !parameters.value("RASTER_TEMPLATE").toString().isEmpty()) {
        QString tmplSource = rasterLayerSource(parameters.value("RASTER_TEMPLATE"));
        GDALDatasetH hTmpl = GDALOpen(tmplSource.toUtf8().constData(), GA_ReadOnly);
        if (hTmpl) {
            int tw = GDALGetRasterXSize(hTmpl);
            int th = GDALGetRasterYSize(hTmpl);
            double gt[6];
            if (GDALGetGeoTransform(hTmpl, gt) == CE_None) {
                // Rotation-aware bounding box: transform the 4 corners
                double x0 = gt[0];
                double y0 = gt[3];
                double x1 = gt[0] + tw * gt[1];
                double y1 = gt[3] + tw * gt[4];
                double x2 = gt[0] + tw * gt[1] + th * gt[2];
                double y2 = gt[3] + tw * gt[4] + th * gt[5];
                double x3 = gt[0] + th * gt[2];
                double y3 = gt[3] + th * gt[5];
                double minX = std::min({x0, x1, x2, x3});
                double maxX = std::max({x0, x1, x2, x3});
                double minY = std::min({y0, y1, y2, y3});
                double maxY = std::max({y0, y1, y2, y3});
                args << "-te" << QString::number(minX, 'g', 15)
                     << QString::number(minY, 'g', 15)
                     << QString::number(maxX, 'g', 15)
                     << QString::number(maxY, 'g', 15);
            }
            args << "-ts" << QString::number(tw) << QString::number(th);
            // The template defines the output grid AND its CRS: without
            // -a_srs, gdal_rasterize leaves the output in the vector layer's
            // CRS while the template's -te/-ts describe a different grid.
            const char *templateWkt = GDALGetProjectionRef(hTmpl);
            if (templateWkt && templateWkt[0])
                args << "-a_srs" << QString::fromUtf8(templateWkt);
            GDALClose(hTmpl);
        } else {
            throw QgsProcessingException(
                QObject::tr("Cannot open raster template: %1").arg(tmplSource));
        }
    } else {
        // Use extent and size. A QgsProcessingParameterExtent value can carry
        // a CRS suffix; the raw string split silently dropped such extents.
        if (parameters.contains("EXTENT") && !parameters.value("EXTENT").toString().isEmpty()) {
            const QVariant extentValue = parameters.value("EXTENT");
            QgsVectorLayer *inputLayer = QgsProcessingParameters::parameterAsVectorLayer(
              parameterDefinition("INPUT"), parameters.value("INPUT"), context);
            const QgsCoordinateReferenceSystem destCrs =
              inputLayer ? inputLayer->crs() : QgsCoordinateReferenceSystem();
            QgsRectangle rect;
            if (destCrs.isValid()) {
                rect = QgsProcessingParameters::parameterAsExtent(
                  parameterDefinition("EXTENT"), extentValue, context, destCrs);
            }
            if (rect.isNull() || !rect.isFinite()) {
                // No usable destination CRS: only a bare numeric extent is
                // acceptable; a CRS-carrying value cannot be transformed and
                // must refuse rather than silently clip in the wrong CRS.
                const QStringList parts = extentValue.toString().split(",");
                bool numeric = parts.size() == 4;
                if (numeric) {
                    for (const QString &part : parts) {
                        bool ok = false;
                        part.trimmed().toDouble(&ok);
                        if (!ok) { numeric = false; break; }
                    }
                }
                if (!numeric)
                    throw QgsProcessingException(
                      QStringLiteral("EXTENT could not be transformed to the output CRS "
                                     "(got '%1')").arg(extentValue.toString()));
                args << "-te" << parts[0].trimmed() << parts[2].trimmed()
                     << parts[1].trimmed() << parts[3].trimmed();
            } else {
                args << "-te" << QString::number(rect.xMinimum(), 'g', 15)
                     << QString::number(rect.yMinimum(), 'g', 15)
                     << QString::number(rect.xMaximum(), 'g', 15)
                     << QString::number(rect.yMaximum(), 'g', 15);
            }
        }

        int width = parameters.value("WIDTH", 0).toInt();
        int height = parameters.value("HEIGHT", 0).toInt();
        if (width > 0 && height > 0) {
            args << "-ts" << QString::number(width) << QString::number(height);
        }
    }

    args << vectorLayerSource(parameters.value("INPUT"));

    args << parameters.value("OUTPUT").toString();

    if (parameters.contains("EXTRA") && !parameters.value("EXTRA").toString().isEmpty()) {
        args << QProcess::splitCommand(parameters.value("EXTRA").toString());
    }

    return args;
}
