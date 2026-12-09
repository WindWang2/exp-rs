// src/processing/providers/gdal_tools/algorithms/gdal_grid.cpp
#include "gdal_grid.h"

#include <processing/qgsprocessingparameters.h>
#include <qgsvectorlayer.h>
#include <qgscoordinatereferencesystem.h>
#include <qgsrectangle.h>

#include <cmath>
void GdalGridAlgorithm::initAlgorithm(const QVariantMap &configuration)
{
    addInputVectorLayerParameter("INPUT", "Input point vector layer");

    QStringList algorithms;
    algorithms << "nearest" << "average" << "invdist" << "minimum" << "maximum" << "range" << "count";
    addParameter(new QgsProcessingParameterEnum("ALGORITHM", "Gridding algorithm",
                                                algorithms, false, 2));

    addParameter(new QgsProcessingParameterNumber("POWER", "Power (for invdist)",
                                                   Qgis::ProcessingNumberParameterType::Double,
                                                   2.0, false, 0.0));

    addParameter(new QgsProcessingParameterNumber("SMOOTH", "Smoothing",
                                                   Qgis::ProcessingNumberParameterType::Double,
                                                   0.0, false, 0.0));

    addParameter(new QgsProcessingParameterNumber("NODATA", "Nodata value for output raster",
                                                   Qgis::ProcessingNumberParameterType::Double,
                                                   -9999.0, true));

    addParameter(new QgsProcessingParameterExtent("EXTENT", "Output extent"));

    addParameter(new QgsProcessingParameterNumber("PIXEL_SIZE", "Output pixel size",
                                                   Qgis::ProcessingNumberParameterType::Double,
                                                   0.0, false, 0.0));

    addParameter(new QgsProcessingParameterString("EXTRA", "Additional GDAL arguments",
                                                   QVariant(), false, true));

    addOutputRasterLayerParameter("OUTPUT", "Output raster grid");
}

QStringList GdalGridAlgorithm::buildArgs(const QVariantMap &parameters,
                                           QgsProcessingContext &context,
                                           QgsProcessingFeedback *feedback)
{
    Q_UNUSED(feedback);

    QStringList args;

    QStringList algorithms;
    algorithms << "nearest" << "average" << "invdist" << "minimum" << "maximum" << "range" << "count";
    int algoIndex = parameters.value("ALGORITHM", 2).toInt();
    QString algorithm = algorithms.value(algoIndex, "invdist");

    double power = parameters.value("POWER", 2.0).toDouble();
    double smooth = parameters.value("SMOOTH", 0.0).toDouble();

    QString algoArg;
    if (algorithm == "invdist") {
        algoArg = QString("invdist:power=%1:smoothing=%2")
                      .arg(QString::number(power, 'g', 15))
                      .arg(QString::number(smooth, 'g', 15));
    } else if (algorithm == "average") {
        algoArg = QStringLiteral("average");
    } else {
        algoArg = algorithm;
    }
    if (parameters.contains("NODATA") && !parameters.value("NODATA").toString().isEmpty()) {
        double nodata = parameters.value("NODATA").toDouble();
        algoArg += QString(":nodata=%1").arg(QString::number(nodata, 'g', 15));
    }
    args << "-a" << algoArg;

    bool extentProvided = false;
    if (parameters.contains("EXTENT") && !parameters.value("EXTENT").toString().isEmpty()) {
        // A QgsProcessingParameterExtent value can carry a CRS suffix; resolve
        // it through the processing machinery into the input layer's CRS like
        // gdal_rasterize does. The raw comma split used to forward unchecked
        // segments to the tool: a malformed extent was silently DROPPED (the
        // whole dataset was gridded as if no extent was given), and CRS-carrying
        // values only parsed by accident of atof's prefix tolerance.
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
        if (!rect.isNull() && rect.isFinite()) {
            args << "-txe" << QString::number(rect.xMinimum(), 'g', 15)
                 << QString::number(rect.xMaximum(), 'g', 15);
            args << "-tye" << QString::number(rect.yMinimum(), 'g', 15)
                 << QString::number(rect.yMaximum(), 'g', 15);
            extentProvided = true;
        } else {
            // No usable target CRS: only a bare numeric extent is acceptable —
            // refuse a malformed one instead of silently gridding everything.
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
                    QStringLiteral("EXTENT must be four numbers 'xmin,xmax,ymin,ymax' (got '%1')")
                        .arg(extentValue.toString()));
            args << "-txe" << parts[0].trimmed() << parts[1].trimmed();
            args << "-tye" << parts[2].trimmed() << parts[3].trimmed();
            extentProvided = true;
        }
    }

    if (parameters.contains("PIXEL_SIZE") && !parameters.value("PIXEL_SIZE").toString().isEmpty()) {
        double pixelSize = parameters.value("PIXEL_SIZE").toDouble();
        if (!std::isfinite(pixelSize) || pixelSize <= 0.0) {
            // gdal_grid's implicit raster size is an implementation default,
            // not a user-declared analysis grid. Refuse it instead of writing
            // a silently arbitrary-resolution product.
            throw QgsProcessingException(
                QObject::tr("PIXEL_SIZE must be a finite value greater than zero"));
        }
        if (!extentProvided) {
            throw QgsProcessingException(
                QObject::tr("PIXEL_SIZE requires EXTENT to be specified (-tr needs -txe/-tye)"));
        }
        args << "-tr" << QString::number(pixelSize, 'g', 15) << QString::number(pixelSize, 'g', 15);
    }

    args << vectorLayerSource(parameters.value("INPUT"));

    args << parameters.value("OUTPUT").toString();

    if (parameters.contains("EXTRA") && !parameters.value("EXTRA").toString().isEmpty()) {
        args << QProcess::splitCommand(parameters.value("EXTRA").toString());
    }

    return args;
}
