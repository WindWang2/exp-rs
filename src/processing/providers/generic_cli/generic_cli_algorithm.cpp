// generic_cli_algorithm.cpp — Generic CLI tool wrapper for user-defined tools
#include "processing/framework/worker_process_guard.h"
#include "core/sicnu_url_redaction.h"
#include "generic_cli_algorithm.h"
#include "exprs/external_process.h"
#include "processing/algorithm_help_catalog.h"
#include "data/tool_path_manager.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QElapsedTimer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QFileInfo>
#include <QDir>
#include <QRegularExpression>
#include <QStandardPaths>

#include <qgsapplication.h>
#include <qgsexception.h>
#include <qgsmessagelog.h>
#include <qgsrasterlayer.h>
#include <qgsvectorlayer.h>
#include <processing/qgsprocessingparameters.h>
#include <processing/qgsprocessingcontext.h>
#include <processing/qgsprocessingfeedback.h>

namespace
{
QString paramTypeForName( const QJsonArray &params, const QString &name )
{
    for ( const auto &paramVal : params )
    {
        const QJsonObject param = paramVal.toObject();
        if ( param.value( QStringLiteral( "name" ) ).toString() == name )
            return param.value( QStringLiteral( "type" ) ).toString();
    }
    return QString();
}
} // namespace

GenericCliAlgorithm::GenericCliAlgorithm(const QJsonObject &config, const QString &providerId)
    : m_config(config)
    , m_providerId(providerId)
{
}

QString GenericCliAlgorithm::name() const
{
    return m_config.value("id").toString();
}

QString GenericCliAlgorithm::displayName() const
{
    return m_config.value("name").toString();
}

QString GenericCliAlgorithm::group() const
{
    return m_config.value("group").toString("Custom Tools");
}

QString GenericCliAlgorithm::groupId() const
{
    return m_config.value("group_id").toString("custom");
}

QStringList GenericCliAlgorithm::tags() const
{
    QStringList tags;
    QJsonArray tagArray = m_config.value("tags").toArray();
    for (const auto &tag : tagArray)
        tags.append(tag.toString());
    return tags;
}

QString GenericCliAlgorithm::shortDescription() const
{
    const QString fromJson = m_config.value( QStringLiteral( "short_description" ) ).toString();
    if ( !fromJson.isEmpty() )
        return fromJson;
    const QString desc = m_config.value( QStringLiteral( "description" ) ).toString();
    if ( !desc.isEmpty() )
        return desc;
    return SicnuAlgorithmHelp::shortDescription( name(), displayName() );
}

QString GenericCliAlgorithm::shortHelpString() const
{
    const QString help = m_config.value( QStringLiteral( "help" ) ).toString();
    if ( !help.isEmpty() )
        return help;
    const QString desc = m_config.value( QStringLiteral( "description" ) ).toString();
    QString body = desc;
    if ( body.isEmpty() )
        return SicnuAlgorithmHelp::shortHelpString( name(), displayName(),
                                                    m_config.value( QStringLiteral( "command" ) ).toString(),
                                                    tags() );
    // Append parameter descriptions from JSON
    // EN-08-F15: the JSON text is untrusted tool-author input rendered into
    // the help HTML — every interpolated fragment is escaped, or a tool
    // whose description contains `<script>`/`<img …>` injects markup into
    // the toolbox help page.
    QStringList paramLines;
    const QJsonArray params = m_config.value( QStringLiteral( "parameters" ) ).toArray();
    for ( const auto &v : params )
    {
        const QJsonObject p = v.toObject();
        const QString n = p.value( QStringLiteral( "name" ) ).toString();
        const QString d = p.value( QStringLiteral( "description" ) ).toString();
        if ( !n.isEmpty() )
            paramLines << QStringLiteral( "• <b>%1</b>: %2" )
                              .arg( n.toHtmlEscaped(),
                                    d.isEmpty() ? QObject::tr( "(no description)" )
                                                : d.toHtmlEscaped() );
    }
    QString html = QObject::tr( "<p><b>%1</b></p><p>%2</p>" ).arg( displayName().toHtmlEscaped(), body.toHtmlEscaped() );
    if ( !paramLines.isEmpty() )
        html += QObject::tr( "<p><b>Parameters</b></p><p>%1</p>" ).arg( paramLines.join( QStringLiteral( "<br/>" ) ) );
    const QString cmd = m_config.value( QStringLiteral( "command" ) ).toString();
    if ( !cmd.isEmpty() )
        html += QObject::tr( "<p>CLI: <code>%1</code></p>" ).arg( cmd.toHtmlEscaped() );
    return html;
}

QgsProcessingAlgorithm *GenericCliAlgorithm::createInstance() const
{
    return new GenericCliAlgorithm(m_config, m_providerId);
}

void GenericCliAlgorithm::initAlgorithm(const QVariantMap &)
{
    QJsonArray params = m_config.value("parameters").toArray();
    for (const auto &paramVal : params) {
        QJsonObject param = paramVal.toObject();
        QString name = param.value("name").toString();
        QString type = param.value("type").toString();
        QString desc = param.value("description").toString();
        QJsonValue defaultVal = param.value("default");

        if (type == "raster") {
            addParameter(new QgsProcessingParameterRasterLayer(name, desc));
        } else if (type == "vector") {
            addParameter(new QgsProcessingParameterVectorLayer(name, desc));
        } else if (type == "number") {
            double def = defaultVal.toDouble(0.0);
            addParameter(new QgsProcessingParameterNumber(name, desc, Qgis::ProcessingNumberParameterType::Double, def));
        } else if (type == "string") {
            addParameter(new QgsProcessingParameterString(name, desc, defaultVal.toString()));
        } else if (type == "boolean") {
            addParameter(new QgsProcessingParameterBoolean(name, desc, defaultVal.toBool()));
        } else if (type == "output_raster") {
            addParameter(new QgsProcessingParameterRasterDestination(name, desc));
        } else if (type == "output_vector") {
            addParameter(new QgsProcessingParameterFeatureSink(name, desc));
        } else {
            const QString err = QObject::tr("Unknown parameter type '%1' for parameter '%2' in tool '%3'")
                                    .arg(type, name, displayName());
            QgsMessageLog::logMessage(err, QStringLiteral("generic_cli"), Qgis::MessageLevel::Critical);
            throw QgsProcessingException(err);
        }
    }
}

QString GenericCliAlgorithm::resolveCommand( const QString &command ) const
{
    if ( command.isEmpty() )
        return QString();

    // A bare command name is resolved through the tool managers/PATH only.
    // QFileInfo::exists(command) would additionally pick up a same-named file
    // or directory in the process CWD and then try to execute it. Explicit
    // paths are honored only when they really are executable files.
    const bool hasPathSeparator = command.contains( QLatin1Char( '/' ) )
                                  || command.contains( QLatin1Char( '\\' ) );
    if ( hasPathSeparator )
    {
        const QFileInfo commandFile( command );
        if ( commandFile.isFile() && commandFile.isExecutable() )
            return command;
    }

    if ( command.startsWith( QStringLiteral( "otbcli_" ) ) )
    {
        const QString appName = command.mid( 7 );
        const QString resolved = ToolPathManager::instance().otbToolPath( appName );
        if ( !resolved.isEmpty() )
            return resolved;
    }

    const QString gdalResolved = ToolPathManager::instance().gdalToolPath( command );
    if ( !gdalResolved.isEmpty() )
        return gdalResolved;

    const QString resolved = QStandardPaths::findExecutable( command );
    return resolved.isEmpty() ? command : resolved;
}

QString GenericCliAlgorithm::resolveParameterValue( const QString &paramName,
                                                    const QVariant &value,
                                                    QgsProcessingContext &context ) const
{
    const QJsonArray params = m_config.value( QStringLiteral( "parameters" ) ).toArray();
    const QString type = paramTypeForName( params, paramName );

    if ( type == QStringLiteral( "raster" ) )
    {
        if ( QgsRasterLayer *layer = parameterAsRasterLayer( { { paramName, value } }, paramName, context ) )
            return layer->source();
        return value.toString();
    }

    if ( type == QStringLiteral( "vector" ) )
    {
        if ( QgsVectorLayer *layer = parameterAsVectorLayer( { { paramName, value } }, paramName, context ) )
            return layer->source();
        return value.toString();
    }

    if ( type == QStringLiteral( "output_raster" ) )
        return parameterAsOutputLayer( { { paramName, value } }, paramName, context );

    if ( type == QStringLiteral( "output_vector" ) )
        return parameterAsOutputLayer( { { paramName, value } }, paramName, context );

    if ( type == QStringLiteral( "boolean" ) )
        return value.toBool() ? QStringLiteral( "true" ) : QStringLiteral( "false" );

    if ( type == QStringLiteral( "number" ) )
        return QString::number( value.toDouble() );

    return value.toString();
}

QStringList GenericCliAlgorithm::buildArgs( const QVariantMap &parameters,
                                            QgsProcessingContext &context,
                                            QgsProcessingFeedback *feedback ) const
{
    QStringList args;
    QJsonArray argTemplate = m_config.value("args").toArray();

    for (const auto &argVal : argTemplate) {
        QString arg = argVal.toString();

        for (auto it = parameters.constBegin(); it != parameters.constEnd(); ++it) {
            QString placeholder = "{" + it.key() + "}";
            if (arg.contains(placeholder)) {
                arg.replace(placeholder, resolveParameterValue(it.key(), it.value(), context));
            }
        }

        // F-S-processing-10-02 (#2160): only an UNRESOLVED PLACEHOLDER token
        // ({IDENT}) may drop the argument. The old "contains { and }" test
        // also swallowed literal braces a tool legitimately needs
        // (e.g. --format={a,b} or embedded JSON snippets).
        static const QRegularExpression kUnresolvedPlaceholder(
            QStringLiteral("\\{[A-Za-z_][A-Za-z0-9_.]*\\}"));
        if (arg.contains(kUnresolvedPlaceholder)) {
            if (feedback)
                feedback->pushWarning(QObject::tr("Skipping argument with unresolved placeholder: %1").arg(arg));
            continue;
        }

        // EN-08-F15: an argument that was ENTIRELY one placeholder resolving
        // to an empty string must not survive as an empty argv element — the
        // child receives a bogus positional and some launchers mis-parse an
        // empty argv slot. Same warning contract as the unresolved drop.
        // Only a template element that WAS a single placeholder counts — a
        // literal "" in the template (an intentional empty argument such as
        // --sep "") stays an empty argv element as written.
        static const QRegularExpression kSinglePlaceholder(
            QStringLiteral("^\\{[A-Za-z_][A-Za-z0-9_.]*\\}$"));
        if (arg.isEmpty() && kSinglePlaceholder.match(argVal.toString()).hasMatch()) {
            if (feedback)
                feedback->pushWarning(QObject::tr("Skipping argument that resolved to an empty value"));
            continue;
        }

        args.append(arg);
    }

    if ( m_config.value( QStringLiteral( "append_extra" ) ).toBool() )
    {
        const QString extra = parameters.value( QStringLiteral( "EXTRA" ) ).toString().trimmed();
        if ( !extra.isEmpty() )
            args << QProcess::splitCommand( extra );
    }

    return args;
}

QString GenericCliAlgorithm::commandLinePreview( const QVariantMap &parameters,
                                                 QgsProcessingContext &context ) const
{
    const QString rawCommand = m_config.value( QStringLiteral( "command" ) ).toString();
    QString command = resolveCommand( rawCommand );
    if ( command.isEmpty() )
        command = rawCommand.isEmpty() ? QStringLiteral( "<command>" ) : rawCommand;

    QVariantMap resolvedParameters = parameters;
    const QJsonArray paramDefs = m_config.value( QStringLiteral( "parameters" ) ).toArray();
    for ( const auto &paramVal : paramDefs )
    {
        const QJsonObject param = paramVal.toObject();
        const QString name = param.value( QStringLiteral( "name" ) ).toString();
        const QString type = param.value( QStringLiteral( "type" ) ).toString();
        if ( !type.startsWith( QStringLiteral( "output_" ) ) || !resolvedParameters.contains( name ) )
            continue;
        resolvedParameters.insert(
          name, resolveParameterValue( name, resolvedParameters.value( name ), context ) );
    }

    QgsProcessingFeedback feedback;
    const QStringList args = buildArgs( resolvedParameters, context, &feedback );

    auto shellQuote = []( const QString &arg ) -> QString {
        if ( arg.isEmpty() )
            return QStringLiteral( "''" );
        static const QRegularExpression needQuote( QStringLiteral( R"([^\w@%+=:,./-])" ) );
        if ( !arg.contains( needQuote ) )
            return arg;
        QString out = arg;
        out.replace( QLatin1Char( '\'' ), QStringLiteral( "'\\''" ) );
        return QLatin1Char( '\'' ) + out + QLatin1Char( '\'' );
    };

    QStringList parts;
    parts << shellQuote( command );
    for ( const QString &a : args )
        parts << shellQuote( a );
    return parts.join( QLatin1Char( ' ' ) );
}

QVariantMap GenericCliAlgorithm::processAlgorithm(const QVariantMap &parameters,
                                                   QgsProcessingContext &context,
                                                   QgsProcessingFeedback *feedback)
{
    const QString rawCommand = m_config.value("command").toString();
    if (rawCommand.isEmpty()) {
        const QString err = QObject::tr("No command specified in tool configuration");
        if (feedback)
            feedback->reportError(err);
        throw QgsProcessingException(err);
    }

    const QString command = resolveCommand( rawCommand );
    if ( !QFileInfo::exists( command ) && QStandardPaths::findExecutable( command ).isEmpty() )
    {
        QString err;
        if ( rawCommand.startsWith( QStringLiteral( "otbcli_" ) ) )
        {
            err = QObject::tr(
                "OTB application '%1' not found.\n"
                "Install OTB or set the OTB path in Preferences (Tools tab) or SICNU_OTB_PATH." )
                      .arg( rawCommand );
        }
        else
        {
            err = QObject::tr( "Command '%1' not found. Ensure the tool is installed and on PATH." )
                      .arg( rawCommand );
        }
        if (feedback)
            feedback->reportError( err );
        QgsMessageLog::logMessage( err, QStringLiteral( "generic_cli" ), Qgis::MessageLevel::Critical );
        throw QgsProcessingException(err);
    }

    // Resolve destinations ONCE. parameterAsOutputLayer(TEMPORARY_OUTPUT) generates a
    // new unique path on every call — re-resolving for results must not create a second path.
    QVariantMap resolvedParameters = parameters;
    QJsonArray paramDefs = m_config.value( QStringLiteral( "parameters" ) ).toArray();
    for ( const auto &paramVal : paramDefs )
    {
        const QJsonObject param = paramVal.toObject();
        const QString name = param.value( QStringLiteral( "name" ) ).toString();
        const QString type = param.value( QStringLiteral( "type" ) ).toString();
        if ( !type.startsWith( QStringLiteral( "output_" ) ) || !resolvedParameters.contains( name ) )
            continue;
        resolvedParameters.insert(
          name, resolveParameterValue( name, resolvedParameters.value( name ), context ) );
    }

    QStringList args = buildArgs(resolvedParameters, context, feedback);
    if (args.isEmpty() && !m_config.value(QStringLiteral("args")).toArray().isEmpty()) {
        const QString err = QObject::tr("Failed to build arguments for tool '%1'.").arg(name());
        if (feedback)
            feedback->reportError(err);
        throw QgsProcessingException(err);
    }

    QString cmdLine = command + " " + args.join(" ");
    if (feedback)
        // Same credential redaction as the GDAL wrapper (X-EN-03-F07).
        feedback->pushInfo(QObject::tr("Running: %1").arg(sicnu::urlredaction::redactLocatorForDisplay(cmdLine)));
    QgsMessageLog::logMessage(cmdLine, "generic_cli", Qgis::MessageLevel::Info);

    QProcess proc;
    // EN-08-F15: MergedChannels folded stderr into stdout, so the captured
    // stderr buffer — and with it the stderr half of the failure
    // diagnostics — stayed empty FOREVER, and the loop pushed the tool's
    // error text to the log as if it were stdout. Separate channels let the
    // existing readAllStandardError() wiring (and diagnosticsTail) work.
    proc.setProcessChannelMode(QProcess::SeparateChannels);

    // #2838: user-defined tools are arbitrary binaries whose definitions can
    // ship inside shared projects — full inheritance would hand them every
    // credential in the host environment. Start from the ExternalProcess
    // whitelist baseline, pass through documented NON-CREDENTIAL toolchain
    // configuration (GDAL/PROJ data paths, the loader path the OTB bundle
    // extends below), and treat full inheritance as an explicit opt-in
    // recorded in the tool definition itself.
    const QProcessEnvironment systemEnv = QProcessEnvironment::systemEnvironment();
    QProcessEnvironment env;
    if ( m_config.value( QStringLiteral( "inherit_environment" ) ).toBool() )
    {
        env = systemEnv;
    }
    else
    {
        for ( const auto &entry : exprs::baselineChildEnvironment() )
            env.insert( QString::fromStdString( entry.first ), QString::fromStdString( entry.second ) );
        for ( const QString &name : { QStringLiteral( "GDAL_DATA" ), QStringLiteral( "GDAL_DRIVER_PATH" ),
                                      QStringLiteral( "PROJ_LIB" ), QStringLiteral( "PROJ_DATA" ),
                                      QStringLiteral( "LD_LIBRARY_PATH" ) } )
        {
            if ( systemEnv.contains( name ) )
                env.insert( name, systemEnv.value( name ) );
        }
    }

    if ( rawCommand.startsWith( QStringLiteral( "otbcli" ) ) )
    {
        if ( const QString bundleDir = ToolPathManager::instance().otbBundleDir(); !bundleDir.isEmpty() )
        {
            env.insert( QStringLiteral( "OTB_APPLICATION_PATH" ),
                        QDir( bundleDir ).filePath( QStringLiteral( "lib/otb/applications" ) ) );
            const QString binPath = QDir( bundleDir ).filePath( QStringLiteral( "bin" ) );
            const QString libPath = QDir( bundleDir ).filePath( QStringLiteral( "lib" ) );
            const QString path = env.value( QStringLiteral( "PATH" ) );
            const QString listSep = QString( QDir::listSeparator() );
            env.insert( QStringLiteral( "PATH" ), binPath + ( path.isEmpty() ? QString() : listSep + path ) );
            const QString ldPath = env.value( QStringLiteral( "LD_LIBRARY_PATH" ) );
            env.insert( QStringLiteral( "LD_LIBRARY_PATH" ),
                        libPath + ( ldPath.isEmpty() ? QString() : listSep + ldPath ) );
            env.insert( QStringLiteral( "LC_NUMERIC" ), QStringLiteral( "C" ) );
        }
    }
    proc.setProcessEnvironment( env );

    // X-EN-03-F03: a user-defined generic-cli command can spawn helpers of
    // its own; terminate()/kill() on the direct child alone would leave the
    // tree writing outputs after a cancel or timeout. Contain the tree.
    sicnu::processing::WorkerProcessGuard containment;
    containment.attach( proc );
    proc.start(command, args);

    if (!proc.waitForStarted(5000)) {
        QString err = QObject::tr("Failed to start tool: %1").arg(proc.errorString());
        if (feedback)
            feedback->reportError(err);
        QgsMessageLog::logMessage(err, "generic_cli", Qgis::MessageLevel::Critical);
        throw QgsProcessingException(err);
    }
    containment.armAfterStart( proc );

    // Watchdog (#618): an external tool that hangs must not block its worker
    // thread forever. Default 30 minutes; tools may declare timeout_seconds.
    // 64-bit math (#1043): the historical `toInt() * 1000` wrapped negative
    // past ~24.8 days and turned a long timeout into an instant bogus kill.
    // Clamp to a documented ceiling (7 days) so a typo cannot become UB.
    constexpr qint64 kMaxTimeoutSeconds = 7 * 24 * 60 * 60;
    qint64 timeoutMs = 30 * 60 * 1000;
    if (m_config.contains(QStringLiteral("timeout_seconds")))
    {
        bool timeoutOk = false;
        const qint64 timeoutSeconds =
            m_config.value(QStringLiteral("timeout_seconds")).toVariant().toLongLong(&timeoutOk);
        if (timeoutOk && timeoutSeconds > 0)
            timeoutMs = qMin(timeoutSeconds, kMaxTimeoutSeconds) * 1000;
        else if (!timeoutOk)
            QgsMessageLog::logMessage(
                QObject::tr("Invalid timeout_seconds value; using the default 30-minute watchdog."),
                "generic_cli", Qgis::MessageLevel::Warning);
    }
    QElapsedTimer watchdog;
    watchdog.start();

    // Accumulate this call's output: the loop drains the pipes for progress,
    // so the failure paths below used to read an EMPTY stdout and reported no
    // tool diagnostics at all. Keep a bounded tail (1 MiB) — enough for the
    // actionable error without unbounded growth on chatty tools.
    QByteArray capturedStdout;
    QByteArray capturedStderr;
    const auto appendBounded = [](QByteArray &buffer, const QByteArray &chunk) {
        buffer.append(chunk);
        constexpr int kMaxDiagnosticsBytes = 1024 * 1024;
        if (buffer.size() > kMaxDiagnosticsBytes)
            buffer.remove(0, buffer.size() - kMaxDiagnosticsBytes);
    };
    const auto diagnosticsTail = [&capturedStdout, &capturedStderr]() {
        QString text = QString::fromUtf8(capturedStderr).trimmed();
        if (!text.isEmpty())
            text = QObject::tr("stderr: %1").arg(text.right(512));
        const QString out = QString::fromUtf8(capturedStdout).trimmed();
        if (!out.isEmpty())
            text += (text.isEmpty() ? QString() : QStringLiteral(" | "))
                    + QObject::tr("stdout: %1").arg(out.right(512));
        return text;
    };

    while (proc.state() == QProcess::Running) {
        if (feedback && feedback->isCanceled()) {
            // Tree-wide grace ladder (X-EN-03-F03): terminateTree signals
            // the whole process group/job — SIGTERM first so the tool can
            // flush multi-GB outputs, escalating to the hard kill (#618).
            containment.terminateTree( proc );
            const QString err = QObject::tr("Tool execution canceled by user.");
            feedback->reportError(err);
            throw QgsProcessingException(err);
        }
        if (watchdog.elapsed() > timeoutMs) {
            containment.terminateTree( proc );
            QString err = QObject::tr("Tool timed out after %1 s and was terminated.")
                              .arg(timeoutMs / 1000);
            const QString diagnostics = diagnosticsTail();
            if (!diagnostics.isEmpty())
                err += QStringLiteral(" [%1]").arg(diagnostics);
            if (feedback) feedback->reportError(err);
            QgsMessageLog::logMessage(err, "generic_cli", Qgis::MessageLevel::Critical);
            throw QgsProcessingException(err);
        }
        proc.waitForReadyRead(100);
        QByteArray output = proc.readAllStandardOutput();
        appendBounded(capturedStdout, output);
        // EN-08-F15: the channels are separate, so stderr no longer rides
        // the stdout stream — forward it live as before (GDAL/OTB report
        // progress and warnings there), while the captured copy keeps
        // feeding the failure diagnostics.
        QByteArray errors = proc.readAllStandardError();
        appendBounded(capturedStderr, errors);
        if (!output.isEmpty()) {
            QString msg = QString::fromUtf8(output);
            if (feedback) feedback->pushInfo(msg);
            QgsMessageLog::logMessage(msg, "generic_cli", Qgis::MessageLevel::Info);
        }
        if (!errors.isEmpty()) {
            QString msg = QString::fromUtf8(errors);
            if (feedback) feedback->pushInfo(msg);
            QgsMessageLog::logMessage(msg, "generic_cli", Qgis::MessageLevel::Info);
        }
    }
    // Drain whatever remained when the process exited.
    appendBounded(capturedStdout, proc.readAllStandardOutput());
    appendBounded(capturedStderr, proc.readAllStandardError());

    // A tool killed by a signal reports exitCode()==0 with CrashExit -
    // classify it as the crash it is instead of a misleading later
    // "output file is missing" (#618).
    if (proc.exitStatus() == QProcess::CrashExit) {
        QString err = QObject::tr("Tool crashed (killed by signal).");
        const QString diagnostics = diagnosticsTail();
        if (!diagnostics.isEmpty())
            err += QStringLiteral(" [%1]").arg(diagnostics);
        if (feedback) feedback->reportError(err);
        QgsMessageLog::logMessage(err, "generic_cli", Qgis::MessageLevel::Critical);
        throw QgsProcessingException(err);
    }

    if (proc.exitCode() != 0) {
        QString err = QObject::tr("Tool failed with exit code %1").arg(proc.exitCode());
        const QString diagnostics = diagnosticsTail();
        if (!diagnostics.isEmpty())
            err += QStringLiteral(": %1").arg(diagnostics);
        if (feedback) feedback->reportError(err);
        QgsMessageLog::logMessage(err, "generic_cli", Qgis::MessageLevel::Warning);
        throw QgsProcessingException(err);
    }

    QVariantMap results;
    for ( const auto &paramVal : paramDefs )
    {
        const QJsonObject param = paramVal.toObject();
        const QString name = param.value( QStringLiteral( "name" ) ).toString();
        const QString type = param.value( QStringLiteral( "type" ) ).toString();
        if ( !type.startsWith( QStringLiteral( "output_" ) ) || !resolvedParameters.contains( name ) )
            continue;

        const QString outPath = resolvedParameters.value( name ).toString();
        if ( outPath.isEmpty() )
            continue;

        // Only the declared path counts as the output: a sidecar such as an
        // OGR out.shp.xml (or any other declared-path + extension file) must
        // not be mistaken for the output itself when the main output is
        // missing (#1568).
        if ( !QFileInfo::exists( outPath ) )
        {
            const QString err = QObject::tr(
                                  "Tool reported success but output file is missing: %1" )
                                  .arg( outPath );
            if ( feedback )
                feedback->reportError( err );
            QgsMessageLog::logMessage( err, QStringLiteral( "generic_cli" ), Qgis::MessageLevel::Critical );
            throw QgsProcessingException(err);
        }

        results[name] = outPath;
    }

    return results;
}
