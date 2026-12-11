// src/processing/providers/gdal_tools/gdal_tool_wrapper.cpp
#include "gdal_tool_wrapper.h"
#include "tools/tool_path_manager.h"

#include "core/sicnu_logging.h"
#include <qgsapplication.h>
#include <qgsexception.h>
#include <qgsmessagelog.h>
#include <qgsprocessingcontext.h>
#include <qgsprocessingfeedback.h>
#include <qgsrasterlayer.h>
#include <qgsvectorlayer.h>
#include <processing/qgsprocessingparameters.h>

#include <QElapsedTimer>
#include <QFileInfo>
#include <QRegularExpression>

namespace
{
QString shellQuote( const QString &arg )
{
    if ( arg.isEmpty() )
        return QStringLiteral( "''" );
    static const QRegularExpression needQuote( QStringLiteral( R"([^\w@%+=:,./-])" ) );
    if ( !arg.contains( needQuote ) )
        return arg;
    QString out = arg;
    out.replace( QLatin1Char( '\'' ), QStringLiteral( "'\\''" ) );
    return QLatin1Char( '\'' ) + out + QLatin1Char( '\'' );
}

QString joinCommandLine( const QString &program, const QStringList &args )
{
    QStringList parts;
    parts << shellQuote( program );
    for ( const QString &a : args )
        parts << shellQuote( a );
    return parts.join( QLatin1Char( ' ' ) );
}

QVariantMap resolveDestinationParameters( const QgsProcessingAlgorithm *algorithm,
                                          const QVariantMap &parameters,
                                          QgsProcessingContext &context )
{
    if ( !algorithm )
        return parameters;

    QVariantMap resolved = parameters;
    for ( const QgsProcessingParameterDefinition *param : algorithm->parameterDefinitions() )
    {
        if ( !param || !resolved.contains( param->name() ) )
            continue;

        const QString type = param->type();
        if ( type != QgsProcessingParameterRasterDestination::typeName()
             && type != QgsProcessingParameterVectorDestination::typeName()
             && type != QgsProcessingParameterFeatureSink::typeName()
             && type != QgsProcessingParameterFileDestination::typeName()
             && type != QgsProcessingParameterFolderDestination::typeName() )
            continue;

        resolved.insert(
            param->name(),
            QgsProcessingParameters::parameterAsOutputLayer( param, resolved.value( param->name() ), context, true ) );
    }
    return resolved;
}

// Runs the external tool and, on failure, writes the detailed diagnostic
// (start failure, timeout seconds, signal crash, exit code + tool output) to
// \a errorMessage so the caller can carry it on the thrown exception instead
// of discarding it (#1569). Same contract as GenericCliAlgorithm, where these
// diagnostics travel on the QgsProcessingException.
bool runGdalToolWithError( const QString &program, const QStringList &args,
                           QgsProcessingFeedback *feedback,
                           QByteArray *capturedStdout,
                           QString *errorMessage )
{
    QString cmdLine = joinCommandLine( program, args );
    if (feedback) feedback->pushInfo(QObject::tr("Running: %1").arg(cmdLine));
    SICNU_LOG_INFO( SicnuLogTags::GDAL, cmdLine );

    QProcess proc;
    proc.setProcessChannelMode(QProcess::MergedChannels);
    QByteArray localOutput;
    QByteArray &allOutput = capturedStdout ? *capturedStdout : localOutput;
    const qsizetype outputStart = allOutput.size();
    proc.start(program, args);

    if (!proc.waitForStarted(5000)) {
        QString err = QObject::tr("Failed to start tool: %1").arg(proc.errorString());
        if (feedback) feedback->reportError(err);
        SICNU_LOG_ERROR( SicnuLogTags::GDAL, err );
        if (errorMessage) *errorMessage = err;
        return false;
    }

    // Watchdog + graceful cancel ladder (#618): terminate first, escalate to
    // kill after a grace period; classify signal deaths as crashes.
    QElapsedTimer watchdog;
    watchdog.start();
    const qint64 timeoutMs = 30 * 60 * 1000;
    while (proc.state() == QProcess::Running) {
        if (feedback && feedback->isCanceled()) {
            proc.terminate();
            if (!proc.waitForFinished(5000))
                proc.kill();
            const QString err = QObject::tr("Tool execution canceled by user.");
            feedback->reportError(err);
            if (errorMessage) *errorMessage = err;
            return false;
        }
        if (watchdog.elapsed() > timeoutMs) {
            proc.terminate();
            if (!proc.waitForFinished(5000))
                proc.kill();
            const QString err = QObject::tr("Tool timed out after %1 s and was terminated.")
                                    .arg(timeoutMs / 1000);
            if (feedback) feedback->reportError(err);
            SICNU_LOG_ERROR( SicnuLogTags::GDAL, err );
            if (errorMessage) *errorMessage = err;
            return false;
        }
        proc.waitForReadyRead(100);
        QByteArray output = proc.readAllStandardOutput();
        if (!output.isEmpty()) {
            allOutput.append(output);
            QString msg = QString::fromUtf8(output);
            if (feedback) feedback->pushInfo(msg);
            SICNU_LOG_INFO( SicnuLogTags::GDAL, msg );
        }
    }

    QByteArray remaining = proc.readAllStandardOutput();
    allOutput.append(remaining);

    if (proc.exitStatus() == QProcess::CrashExit) {
        const QString err = QObject::tr("Tool crashed (killed by signal).");
        if (feedback) feedback->reportError(err);
        SICNU_LOG_ERROR( SicnuLogTags::GDAL, err );
        if (errorMessage) *errorMessage = err;
        return false;
    }

    if (proc.exitCode() != 0) {
        QString err = QObject::tr("Tool failed with exit code %1: %2")
            .arg(proc.exitCode())
            // Earlier chunks were already drained for progress feedback;
            // use this invocation's whole output, not just its final chunk.
            .arg(QString::fromUtf8(allOutput.constData() + outputStart, allOutput.size() - outputStart));
        if (feedback) feedback->reportError(err);
        SICNU_LOG_WARN( SicnuLogTags::GDAL, err );
        if (errorMessage) *errorMessage = err;
        return false;
    }

    return true;
}
} // namespace

QVariantMap GdalToolWrapper::processAlgorithm(const QVariantMap &parameters,
                                              QgsProcessingContext &context,
                                              QgsProcessingFeedback *feedback)
{
    const QVariantMap resolvedParameters = resolveDestinationParameters( this, parameters, context );

    QString program = ToolPathManager::instance().gdalToolPath(toolName());
    if (program.isEmpty()) {
        const QString err = QObject::tr("GDAL tool '%1' not found. Ensure GDAL tools are installed.").arg(toolName());
        SICNU_LOG_ERROR( SicnuLogTags::GDAL, err );
        if (feedback)
            feedback->reportError(err);
        throw QgsProcessingException(err);
    }

    QStringList args = buildArgs(resolvedParameters, context, feedback);
    if (args.isEmpty()) {
        const QString err = QObject::tr("Failed to build arguments for GDAL tool '%1'.").arg(toolName());
        SICNU_LOG_ERROR( SicnuLogTags::GDAL, err );
        if (feedback)
            feedback->reportError(err);
        throw QgsProcessingException(err);
    }

    SICNU_LOG_INFO( SicnuLogTags::GDAL, QString( "Executing GDAL tool: %1" ).arg( toolName() ) );
    QByteArray capturedStdout;
    QString toolError;
    if (!runGdalToolWithError(program, args, feedback, &capturedStdout, &toolError)) {
        // Carry the runner's diagnostic on the exception so GUI/CLI/Agent can
        // recover the failure reason (exit code + tool output, crash, timeout)
        // without digging through the log; matches GenericCliAlgorithm (#1569).
        const QString err = toolError.isEmpty()
            ? QObject::tr("GDAL tool '%1' failed").arg(toolName())
            : QObject::tr("GDAL tool '%1' failed: %2").arg(toolName()).arg(toolError);
        SICNU_LOG_ERROR( SicnuLogTags::GDAL, err );
        throw QgsProcessingException(err);
    }

    SICNU_LOG_SUCCESS( SicnuLogTags::GDAL, QString( "GDAL tool '%1' completed successfully" ).arg( toolName() ) );
    QVariantMap results;
    for ( const QgsProcessingParameterDefinition *param : parameterDefinitions() )
    {
        if ( !param || !resolvedParameters.contains( param->name() ) )
            continue;

        const QString type = param->type();
        if ( type == QgsProcessingParameterRasterDestination::typeName()
             || type == QgsProcessingParameterVectorDestination::typeName()
             || type == QgsProcessingParameterFeatureSink::typeName()
             || type == QgsProcessingParameterFileDestination::typeName()
             || type == QgsProcessingParameterFolderDestination::typeName() )
        {
            const QString outPath = resolvedParameters.value( param->name() ).toString();
            if ( !outPath.isEmpty() && type == QgsProcessingParameterFileDestination::typeName() )
            {
                if ( !capturedStdout.isEmpty() )
                {
                    // ALWAYS (re)write: the old exists-guard skipped the write
                    // when the target already existed, so gdalinfo/ogrinfo
                    // "succeeded" while the caller read the PREVIOUS result.
                    // A short write or failed close drops the partial file and
                    // fails the missing-output check below (#1043 contract).
                    QFile file( outPath );
                    bool written = false;
                    if ( file.open( QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate ) )
                    {
                        QTextStream stream( &file );
                        stream << QString::fromUtf8( capturedStdout );
                        stream.flush();
                        written = ( stream.status() == QTextStream::Ok )
                                  && ( file.error() == QFileDevice::NoError );
                        file.close();
                    }
                    if ( !written && QFileInfo::exists( outPath ) )
                        QFile::remove( outPath );
                }
                else if ( QFileInfo::exists( outPath ) )
                {
                    // No stdout this run: an existing file is a stale result,
                    // not this run's output.
                    QFile::remove( outPath );
                }
            }

            if ( !outPath.isEmpty() && !QFileInfo::exists( outPath ) )
            {
                const QString err = QObject::tr(
                                      "Tool reported success but output file is missing: %1" )
                                      .arg( outPath );
                if ( feedback )
                    feedback->reportError( err );
                SICNU_LOG_ERROR( SicnuLogTags::GDAL, err );
                throw QgsProcessingException(err);
            }
            results.insert( param->name(), outPath );
        }
    }
    return results;
}

QString GdalToolWrapper::commandLinePreview( const QVariantMap &parameters,
                                             QgsProcessingContext &context )
{
    const QVariantMap resolved = resolveDestinationParameters( this, parameters, context );
    QString program = ToolPathManager::instance().gdalToolPath( toolName() );
    if ( program.isEmpty() )
        program = toolName();

    try
    {
        QgsProcessingFeedback feedback;
        const QStringList args = buildArgs( resolved, context, &feedback );
        if ( args.isEmpty() )
            return QObject::tr( "# Could not build a command from the current parameters (check required inputs)" );
        return joinCommandLine( program, args );
    }
    catch ( const QgsProcessingException &e )
    {
        return QObject::tr( "# Command preview failed: %1" ).arg( e.what() );
    }
    catch ( ... )
    {
        return QObject::tr( "# Command preview failed (incomplete or invalid parameters)" );
    }
}

bool GdalToolWrapper::runExternalTool(const QString &program, const QStringList &args,
                                       QgsProcessingFeedback *feedback,
                                       QByteArray *capturedStdout)
{
    return runGdalToolWithError( program, args, feedback, capturedStdout, nullptr );
}

QString GdalToolWrapper::rasterLayerSource(const QVariant &var)
{
    if (var.canConvert<QgsRasterLayer *>()) {
        QgsRasterLayer *layer = var.value<QgsRasterLayer *>();
        return layer ? layer->source() : QString();
    }
    return var.toString();
}

QString GdalToolWrapper::vectorLayerSource(const QVariant &var)
{
    if (var.canConvert<QgsVectorLayer *>()) {
        QgsVectorLayer *layer = var.value<QgsVectorLayer *>();
        return layer ? layer->source() : QString();
    }
    return var.toString();
}

void GdalToolWrapper::addInputRasterLayerParameter(const QString &name, const QString &description)
{
    addParameter(new QgsProcessingParameterRasterLayer(name, description));
}

void GdalToolWrapper::addOutputRasterLayerParameter(const QString &name, const QString &description)
{
    addParameter(new QgsProcessingParameterRasterDestination(name, description));
}

void GdalToolWrapper::addInputVectorLayerParameter(const QString &name, const QString &description)
{
    addParameter(new QgsProcessingParameterVectorLayer(name, description));
}

void GdalToolWrapper::addOutputVectorLayerParameter(const QString &name, const QString &description)
{
    addParameter(new QgsProcessingParameterVectorDestination(name, description));
}

void GdalToolWrapper::addExtentParameter(const QString &name)
{
    addParameter(new QgsProcessingParameterExtent(name, QObject::tr("Extent"), QVariant(), true));
}

void GdalToolWrapper::addCrsParameter(const QString &name, const QString &description)
{
    addParameter(new QgsProcessingParameterCrs(name, description, QVariant(), true));
}
