// src/processing/providers/otb_tools/algorithms/otb_pixel_info.cpp
#include "otb_pixel_info.h"
#include "operators/framework/tool_path_manager.h"

#include <processing/qgsprocessingparameters.h>
#include <processing/qgsprocessingoutputs.h>
#include <qgsexception.h>
#include <qgsrasterlayer.h>
#include <QDir>
#include <QElapsedTimer>
#include <QProcess>
#include <QRegularExpression>

void OtbPixelInfoAlgorithm::initAlgorithm(const QVariantMap &configuration)
{
    Q_UNUSED(configuration);

    addParameter(new QgsProcessingParameterRasterLayer("INPUT", "Input raster"));
    addParameter(new QgsProcessingParameterNumber("X", "X coordinate (pixel column)",
                                                  Qgis::ProcessingNumberParameterType::Integer, 0, false, 0));
    addParameter(new QgsProcessingParameterNumber("Y", "Y coordinate (pixel row)",
                                                  Qgis::ProcessingNumberParameterType::Integer, 0, false, 0));
    addOutput(new QgsProcessingOutputString("OUTPUT", "Pixel spectral value(s)"));
}

QStringList OtbPixelInfoAlgorithm::buildArgs(const QVariantMap &parameters,
                                              QgsProcessingContext &context,
                                              QgsProcessingFeedback *feedback)
{
    Q_UNUSED(context);
    Q_UNUSED(feedback);

    QStringList args;
    args << "-in" << rasterLayerSource(parameters.value("INPUT"));
    args << "-coordx" << QString::number(parameters.value("X").toInt());
    args << "-coordy" << QString::number(parameters.value("Y").toInt());

    return args;
}

QVariantMap OtbPixelInfoAlgorithm::processAlgorithm(const QVariantMap &parameters,
                                                     QgsProcessingContext &context,
                                                     QgsProcessingFeedback *feedback)
{
    // Fail closed (#1043 contract): every failure below throws — an empty
    // result map reads as success with no output, so "OTB not installed" or
    // a tool crash used to complete the task as a successful no-op.
    QString program = ToolPathManager::instance().otbToolPath(applicationName());
    if (program.isEmpty())
        throw QgsProcessingException(
            QObject::tr("OTB application '%1' not found. Ensure OTB is installed.").arg(applicationName()));

    QStringList args = buildArgs(parameters, context, feedback);
    if (args.isEmpty())
        throw QgsProcessingException(
            QObject::tr("OTB application '%1' produced no command line.").arg(applicationName()));

    if (feedback)
        feedback->pushInfo(QObject::tr("Running: %1 %2").arg(program, args.join(" ")));

    QProcess proc;
    proc.setProcessChannelMode(QProcess::MergedChannels);

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    if ( const QString bundleDir = ToolPathManager::instance().otbBundleDir(); !bundleDir.isEmpty() )
    {
        const QString appPath = QDir( bundleDir ).filePath( QStringLiteral( "lib/otb/applications" ) );
        const QString binPath = QDir( bundleDir ).filePath( QStringLiteral( "bin" ) );
        env.insert( QStringLiteral( "OTB_APPLICATION_PATH" ), appPath );
        const QString path = env.value( QStringLiteral( "PATH" ) );
        const QString listSep = QString( QDir::listSeparator() );
        env.insert( QStringLiteral( "PATH" ), binPath + ( path.isEmpty() ? QString() : listSep + path ) );
        env.insert( QStringLiteral( "LC_NUMERIC" ), QStringLiteral( "C" ) );
    }
    proc.setProcessEnvironment( env );

    proc.start(program, args);

    if (!proc.waitForStarted(5000))
        throw QgsProcessingException(
            QObject::tr("Failed to start OTB application: %1").arg(proc.errorString()));

    // Watchdog + graceful cancel ladder (#618): terminate first so multi-GB
    // OTB writes can flush, escalate to kill after a grace period, and
    // classify a signal death as a crash (a killed tool reports exitCode 0).
    QElapsedTimer watchdog;
    watchdog.start();
    const qint64 timeoutMs = 60 * 60 * 1000; // OTB composites can be long
    constexpr qint64 kMaxCapturedStdoutBytes = 1024 * 1024; // X-EN-03-F06
    QByteArray allOutput;
    while (proc.state() == QProcess::Running) {
        if (feedback && feedback->isCanceled()) {
            proc.terminate();
            if (!proc.waitForFinished(5000))
                proc.kill();
            throw QgsProcessingException(QObject::tr("OTB application canceled by user."));
        }
        if (watchdog.elapsed() > timeoutMs) {
            proc.terminate();
            if (!proc.waitForFinished(5000))
                proc.kill();
            throw QgsProcessingException(
                QObject::tr("OTB application timed out after %1 s and was terminated.")
                    .arg(timeoutMs / 1000));
        }
        proc.waitForReadyRead(100);
        QByteArray output = proc.readAllStandardOutput();
        if (!output.isEmpty()) {
            allOutput.append(output);
            if (allOutput.size() > kMaxCapturedStdoutBytes) {
                // X-EN-03-F06: a tool flooding stdout would otherwise grow
                // this buffer without bound for the whole run. The payload
                // is the result contract, so truncation is not an option —
                // kill the tool and fail the run.
                proc.terminate();
                if (!proc.waitForFinished(3000))
                    proc.kill();
                throw QgsProcessingException(
                    QObject::tr("Tool produced more than 1 MiB of output — run aborted (output flood protection)."));
            }
            if (feedback)
                feedback->pushInfo(QString::fromUtf8(output));
        }
    }
    QByteArray finalOutput = proc.readAllStandardOutput();
    if (!finalOutput.isEmpty()) {
        allOutput.append(finalOutput);
        if (feedback)
            feedback->pushInfo(QString::fromUtf8(finalOutput));
    }

    if (proc.exitStatus() == QProcess::CrashExit)
        throw QgsProcessingException(QObject::tr("OTB application crashed (killed by signal)."));

    if (proc.exitCode() != 0)
        throw QgsProcessingException(
            QObject::tr("OTB application failed with exit code %1: %2")
                .arg(proc.exitCode())
                .arg(QString::fromUtf8(allOutput).trimmed()));

    const QString outputText = QString::fromUtf8(allOutput);
    static const QRegularExpression valueLine(
        QStringLiteral("(?:^|\\n)\\s*value\\s*:\\s*([^\\r\\n]+)"),
        QRegularExpression::CaseInsensitiveOption);
    QString pixelValues = valueLine.match(outputText).captured(1).trimmed();
    if (pixelValues.isEmpty()) {
        // Some OTB builds print only the computed output parameter. Accept a
        // final whitespace-separated numeric line as that bare form, but never
        // fabricate success text when neither representation is present.
        const QStringList lines = outputText.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        if (!lines.isEmpty()) {
            const QString candidate = lines.constLast().trimmed();
            static const QRegularExpression bareNumericList(
                QStringLiteral("^[+-]?(?:\\d+(?:\\.\\d*)?|\\.\\d+)(?:[eE][+-]?\\d+)?"
                               "(?:\\s+[+-]?(?:\\d+(?:\\.\\d*)?|\\.\\d+)(?:[eE][+-]?\\d+)?)*$"));
            if (bareNumericList.match(candidate).hasMatch())
                pixelValues = candidate;
        }
    }
    if (pixelValues.isEmpty()) {
        throw QgsProcessingException(
            QObject::tr("OTB PixelValue completed but no pixel value was present in its output"));
    }

    QVariantMap results;
    results["OUTPUT"] = pixelValues;
    return results;
}
