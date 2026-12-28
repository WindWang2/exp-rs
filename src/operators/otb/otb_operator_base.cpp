/***************************************************************************
 * otb_operator_base.cpp  —  Common OTB CLI execution logic
 ***************************************************************************/
#include <QFile>
#include "otb_operator_base.h"

#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/framework/rs_schema.h"
#include "geospatial/util/atomic_fs.h"
#include "geospatial/util/resource_uri.h"
#include "geospatial/util/atomic_fs.h"
#include "processing/tools/tool_path_manager.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QString>

#include <algorithm>
#include <cctype>
#include <cmath>

#if defined(Q_OS_UNIX)
#include <signal.h>
#include <unistd.h>
#endif

namespace sicnu::operators::otb {

namespace {

/// Command lines are diagnostic text, not an execution identity: render every
/// argument through the credential-redacted resource display form before it
/// reaches the operation log.
QString redactedCommandLine(const QString& program, const QStringList& args) {
    const auto redact = [](const QString& value) {
        return QString::fromStdString(
            sicnu::geo::ResourceUri::parse(value.toStdString()).display());
    };

    QStringList displayArgs;
    displayArgs.reserve(args.size() + 1);
    displayArgs << redact(program);
    for (const QString& arg : args)
        displayArgs << redact(arg);
    return displayArgs.join(QLatin1Char(' '));
}

/// True when @p arg is an OTB output parameter NAME (`-out` or a dotted
/// `*.out` flag), never merely a value that happens to end in `.out`.
/// `-name=value` carries its value inline; the separated `-name value` form
/// is resolved by the caller from the next argument.
bool parseOtbOutputParameter(const QString& arg, QString* inlineValue) {
    if (!arg.startsWith(QLatin1Char('-')))
        return false;
    QString name = arg.mid(1);
    const int equals = name.indexOf(QLatin1Char('='));
    if (equals >= 0) {
        if (inlineValue)
            *inlineValue = name.mid(equals + 1);
        name = name.left(equals);
    } else if (inlineValue) {
        inlineValue->clear();
    }
    return name == QLatin1String("out") || name.endsWith(QLatin1String(".out"));
}

} // anonymous namespace

Json::Value OtbOperatorBase::run(const Json::Value& params, RSOperatorContext& context) {
    validateCommonParams(params);

    const QString appName = otbApplicationName();

    // Build and validate arguments before locating the OTB binary so that
    // parameter errors (missing files, invalid enums, type mismatches) are
    // reported with the correct ErrorCode instead of a generic OtbError.
    const QStringList args = buildOtbArgs(params, context);
    if (args.isEmpty()) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "No arguments generated for OTB application: " + appName.toStdString());
    }

    // #2768: the child must never write the final targets directly. Every
    // output parameter is rewritten to a reserved staged path next to its
    // target; a clean exit publishes each staged file atomically, and any
    // uncommitted outcome only ever touches the staged copy — a failed or
    // cancelled run can no longer rename/destroy the previous product at the
    // target. Output parameter NAMES only: an input value such as
    // `/tmp/scene.out` is data, not a flag, and must not be rewritten
    // (swarm-review OPS-RT-3 / #1944 — "-out", "-mode.vector.out",
    // "-mode.raster.out", "-io.out" all match the name scan).
    QStringList stagedArgs = args;
    QVector<std::pair<QString, QString>> stagedOutputs;
    for (int i = 0; i < stagedArgs.size(); ++i) {
        QString inlineValue;
        if (!parseOtbOutputParameter(stagedArgs.at(i), &inlineValue))
            continue;
        QString target;
        int targetIndex = -1;
        if (stagedArgs.at(i).contains(QLatin1Char('='))) {
            target = inlineValue;
            targetIndex = i;
        } else if (i + 1 < stagedArgs.size()) {
            target = stagedArgs.at(i + 1);
            targetIndex = i + 1;
        }
        // GDAL extended filenames put driver options after '?': stage and
        // publish only the pure file path, pass the query through to OTB
        // (QFile/publish APIs cannot resolve a literal '?' in a staged name).
        const int qPos = target.indexOf(QLatin1Char('?'));
        const QString fileTarget = qPos >= 0 ? target.left(qPos) : target;
        const QString querySuffix = qPos >= 0 ? target.mid(qPos) : QString();
        if (fileTarget.isEmpty())
            continue;
        const QString stagedFile = QString::fromStdString(
            sicnu::geo::atomic_fs::reservedStagedPathFor(fileTarget.toStdString()));
        stagedArgs[targetIndex] = stagedFile + querySuffix;
        stagedOutputs.append({stagedFile, fileTarget});
    }

    const QString program = ToolPathManager::instance().otbToolPath(appName);

    if (program.isEmpty()) {
        const std::string appNameStd = appName.toStdString();
        throw RSOperatorError(ErrorCode::OtbError,
                              QStringLiteral("OTB application '%1' not found. "
                                             "Set SICNU_OTB_PATH or configure OTB path.")
                                  .arg(appName)
                                  .toStdString(),
                              [appNameStd] {
                                  Json::Value details(Json::objectValue);
                                  details["applicationName"] = "otbcli_" + appNameStd;
                                  details["hint"] = "OTB CLI is not installed or not on PATH";
                                  return details;
                              }());
    }

    context.logInfo("Executing OTB application: otbcli_" + appName.toStdString());
    context.logInfo("Command: " + redactedCommandLine(program, stagedArgs).toStdString());

    if (!runOtbProcess(program, stagedArgs, stagedOutputs, context, params)) {
        throw RSOperatorError(ErrorCode::OtbError,
                              "OTB application '" + appName.toStdString() + "' failed. "
                              "Check the execution log for details.",
                              [appName] {
                                  Json::Value details(Json::objectValue);
                                  details["applicationName"] = "otbcli_" + appName.toStdString();
                                  return details;
                              }());
    }

    return buildResult(params, context);
}

Json::Value OtbOperatorBase::buildResult(const Json::Value& params,
                                         RSOperatorContext& /*context*/) const {
    Json::Value result(Json::objectValue);
    if (params.isMember("output") && params["output"].isString()) {
        result["output"] = params["output"].asString();
    }
    return result;
}

void OtbOperatorBase::validateCommonParams(const Json::Value& params) const {
    if (!params.isObject()) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "Operator parameters must be a JSON object");
    }
    requireString(params, "output");
}

Json::Value OtbOperatorBase::buildSchema(const std::string& title,
                                         const std::string& description,
                                         const Json::Value& params,
                                         const Json::Value& outputs,
                                         const std::vector<std::string>& required) const {
    using namespace schema;

    Json::Value schemaParams = params;
    const auto addTimeoutParam = [&schemaParams](const char* name, const char* timeoutDescription) {
        if (schemaParams.isMember(name))
            return;
        Json::Value param(Json::objectValue);
        param["name"] = name;
        param["type"] = "number";
        param["description"] = timeoutDescription;
        param["required"] = false;
        schemaParams[name] = param;
    };
    addTimeoutParam("max_runtime_s",
                    "Optional maximum OTB runtime in seconds; takes precedence over timeout_s and timeout. Finite values are clamped to [1, 604800].");
    addTimeoutParam("timeout_s",
                    "Optional OTB runtime timeout in seconds, used when max_runtime_s is absent. Finite values are clamped to [1, 604800].");
    addTimeoutParam("timeout",
                    "Optional legacy alias for the OTB runtime timeout in seconds. Finite values are clamped to [1, 604800].");

    Json::Value root = makeRootSchema(title, description, schemaParams, outputs);

    std::vector<std::string> req = required;
    if (std::find(req.begin(), req.end(), "output") == req.end()) {
        req.push_back("output");
    }
    root["required"] = makeRequired(req);
    return root;
}

bool OtbOperatorBase::runOtbProcess(const QString& program, const QStringList& args,
                                    const QVector<std::pair<QString, QString>>& stagedOutputs,
                                    RSOperatorContext& context, const Json::Value& params) {
    QProcess proc;
    proc.setProcessChannelMode(QProcess::MergedChannels);
    proc.setProcessEnvironment(buildProcessEnvironment(program));
#if defined(Q_OS_UNIX)
    proc.setChildProcessModifier([] { ::setpgid(0, 0); });
#endif

    // 1 h default — OTB composites/mosaics can be long.
    // F09: Configurable timeout via operator parameters (timeout_s / max_runtime_s / timeout)
    // or SICNU_OTB_MAX_RUNTIME_S env var, bounded by a safe global ceiling and floor.
    qint64 maxRuntimeMs = 60 * 60 * 1000;
    const qint64 overrideSeconds = qEnvironmentVariableIntValue("SICNU_OTB_MAX_RUNTIME_S");
    if (overrideSeconds > 0)
        maxRuntimeMs = overrideSeconds * 1000;

    constexpr qint64 kMinSafeRuntimeMs = 1000;                // 1s minimum
    constexpr qint64 kMaxSafeRuntimeMs = 86400 * 7 * 1000LL;  // 7 days safety cap

    if (params.isObject()) {
        const char* timeoutKey = nullptr;
        if (params.isMember("max_runtime_s") && params["max_runtime_s"].isNumeric()) {
            timeoutKey = "max_runtime_s";
        } else if (params.isMember("timeout_s") && params["timeout_s"].isNumeric()) {
            timeoutKey = "timeout_s";
        } else if (params.isMember("timeout") && params["timeout"].isNumeric()) {
            timeoutKey = "timeout";
        }

        if (timeoutKey != nullptr) {
            const double timeoutSeconds = params[timeoutKey].asDouble();
            if (!std::isfinite(timeoutSeconds)) {
                throw RSOperatorError(ErrorCode::InvalidParameter,
                                      std::string("OTB timeout parameter '") + timeoutKey + "' must be finite");
            }

            // Clamp in seconds before converting to milliseconds. Converting a
            // huge or non-finite double directly to qint64 is undefined behavior.
            constexpr double kMinTimeoutSeconds = static_cast<double>(kMinSafeRuntimeMs) / 1000.0;
            constexpr double kMaxTimeoutSeconds = static_cast<double>(kMaxSafeRuntimeMs) / 1000.0;
            const double boundedSeconds = std::clamp(timeoutSeconds, kMinTimeoutSeconds, kMaxTimeoutSeconds);
            maxRuntimeMs = static_cast<qint64>(boundedSeconds * 1000.0);
        }
    }

    maxRuntimeMs = std::clamp(maxRuntimeMs, kMinSafeRuntimeMs, kMaxSafeRuntimeMs);

    proc.start(program, args);

    if (!proc.waitForStarted(10000)) {
        throw RSOperatorError(ErrorCode::OtbError,
                              "Failed to start OTB application: " + proc.errorString().toStdString());
    }

    // EN-09-F03: a chatty OTB process (progress/diagnostic spam, possibly for
    // hours on a long run) used to accumulate its WHOLE stdout in memory and
    // then duplicate it into the failure message and details. Keep only a
    // bounded tail for diagnostics; the full stream already went to the log
    // through context.logInfo.
    constexpr int kMaxAccumulatedOutputChars = 64 * 1024;
    QString accumulatedOutput;
    bool outputTruncated = false;
    const auto accumulateOutput = [&]( const QString &text ) {
        accumulatedOutput += text;
        if ( accumulatedOutput.size() > kMaxAccumulatedOutputChars )
        {
            accumulatedOutput.remove( 0, accumulatedOutput.size()
                                             - kMaxAccumulatedOutputChars );
            outputTruncated = true;
        }
    };

    // Best-effort output cleanup (#647): on cancellation or a non-zero exit a
    // truncated file must not be left looking like a result.
    // F09: Partial outputs are preserved under a .partial extension for
    // diagnostics and forensics rather than discarded, but never exposed as
    // a valid product.
    // #2768: the child wrote STAGED paths only (run() rewrote every output
    // parameter), so cleanup moves this run's staged copies to the
    // conventional "<target>.partial" forensics name and NEVER touches the
    // previous product at the target itself.
    struct OutputCleanup {
        const QVector<std::pair<QString, QString>> &pairs;
        bool committed = false;
        ~OutputCleanup() {
            if (committed)
                return;
            for (const auto &pair : pairs) {
                const QString &staged = pair.first;
                if (QFile::exists(staged)) {
                    const QString partialPath = pair.second + QStringLiteral(".partial");
                    if (QFile::exists(partialPath))
                        QFile::remove(partialPath);
                    if (!QFile::rename(staged, partialPath)) {
                        sicnu::geo::atomic_fs::discardStaged(staged.toStdString());
                    }
                }
                // R2-09: clean staged sidecars too so failed runs leave no
                // ".tmp" sidecar files in the user's output directory.
                for (const std::string &sc :
                     sicnu::geo::atomic_fs::sidecarsFor(staged.toStdString()))
                    sicnu::geo::atomic_fs::removeFileQuiet(sc);
            }
        }
    };
    OutputCleanup cleanup{ stagedOutputs };

    // Watchdog + graceful cancel ladder (#693, ports the #618 provider-wrapper
    // pattern from otb_tool_wrapper.cpp): cancellation must not just throw and
    // let the QProcess destructor orphan the otbcli child, which would keep
    // running (and holding the deleted output's fd) forever. terminate() first
    // so multi-GB OTB writes can flush, then kill() after a grace period.
    // F09: Terminate the entire process group on POSIX to sweep child workers.
    const qint64 pid = proc.processId();
    const auto terminateGracefully = [&proc, pid]() {
#if defined(Q_OS_UNIX)
        if (pid > 0) {
            ::kill(static_cast<pid_t>(-pid), SIGTERM);
        }
#endif
        proc.terminate();
        if (!proc.waitForFinished(5000)) {
#if defined(Q_OS_UNIX)
            if (pid > 0) {
                ::kill(static_cast<pid_t>(-pid), SIGKILL);
            }
#endif
            proc.kill();
        }
        proc.waitForFinished(2000);
    };
    QElapsedTimer watchdog;
    watchdog.start();

    try {
    while (proc.state() == QProcess::Running) {
        try {
            context.throwIfCancelled();
        } catch (...) {
            terminateGracefully();
            throw;
        }

        if (watchdog.elapsed() > maxRuntimeMs) {
            terminateGracefully();
            const std::string appNameStd = otbApplicationName().toStdString();
            throw RSOperatorError(ErrorCode::ExternalProcessTimeout,
                                  "OTB application exceeded the maximum runtime ("
                                      + std::to_string(maxRuntimeMs / 1000)
                                      + " s) and was terminated.",
                                  [appNameStd, maxRuntimeMs, elapsed = watchdog.elapsed()] {
                                      Json::Value d(Json::objectValue);
                                      d["applicationName"] = "otbcli_" + appNameStd;
                                      d["timeoutMs"] = static_cast<Json::Int64>(maxRuntimeMs);
                                      d["maxRuntimeSeconds"] = static_cast<Json::Int64>(maxRuntimeMs / 1000);
                                      d["elapsedMs"] = static_cast<Json::Int64>(elapsed);
                                      return d;
                                  }());
        }

        proc.waitForReadyRead(100);
        const QByteArray output = proc.readAllStandardOutput();
        if (!output.isEmpty()) {
            const QString text = QString::fromUtf8(output);
            accumulateOutput(text);
            context.logInfo(text.toStdString());

            // OTB may emit progress on the same stream; try to parse it.
            const QStringList lines = text.split('\n', Qt::SkipEmptyParts);
            for (const QString& line : lines) {
                double progress = -1.0;
                if (parseProgress(line, progress)) {
                    context.reportProgress(progress, line.toStdString());
                }
            }
        }
    }

    context.throwIfCancelled();

    // Drain any remaining output.
    const QByteArray remaining = proc.readAllStandardOutput();
    if (!remaining.isEmpty()) {
        const QString text = QString::fromUtf8(remaining);
        accumulateOutput(text);
        context.logInfo(text.toStdString());
    }
    if (outputTruncated) {
        accumulatedOutput.prepend(QStringLiteral(
            "[...earlier output truncated; the full stream is in the operation log...]\n"));
    }

    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        // Under MergedChannels readAllStandardError() is always empty - the
        // diagnostic text already landed in accumulatedOutput.
        Json::Value details(Json::objectValue);
        details["exitCode"] = proc.exitCode();
        if (!accumulatedOutput.isEmpty()) {
            details["output"] = accumulatedOutput.toStdString();
        }

        std::string message = "OTB application failed with exit code " +
                              std::to_string(proc.exitCode());
        if (!accumulatedOutput.isEmpty()) {
            message += ": " + accumulatedOutput.toStdString();
        }

        throw RSOperatorError(ErrorCode::OtbError, message, details);
    }
    } catch (...) {
        // Any escape route must leave no orphan: terminate() on an
        // already-finished process is a harmless no-op.
        terminateGracefully();
        throw; // the OutputCleanup destructor removes the partial product
    }

    // #2768: clean exit — publish every staged output onto its target
    // atomically (sidecar group included). A failed publish restores the
    // targets, discards the staged copy, and reports a typed error; the
    // previous products at the targets are never left destroyed.
    for (const auto &pair : stagedOutputs) {
        try {
            sicnu::geo::atomic_fs::publishStagedGroup(pair.first.toStdString(),
                                                      pair.second.toStdString());
        } catch (const sicnu::geo::GeoError &e) {
            sicnu::geo::atomic_fs::discardStaged(pair.first.toStdString());
            throw RSOperatorError(ErrorCode::FileNotWritable,
                                  "Failed to publish OTB output '" + pair.second.toStdString()
                                      + "': " + e.what());
        }
    }
    cleanup.committed = true;
    return true;
}

QProcessEnvironment OtbOperatorBase::buildProcessEnvironment(const QString& toolPath) const {
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();

    // OTB requires C locale numeric formatting; without this, arguments such as
    // floating-point thresholds may be parsed incorrectly.
    env.insert(QStringLiteral("LC_NUMERIC"), QStringLiteral("C"));

    // Locate the OTB bundle. ToolPathManager knows the canonical bundle root
    // (e.g. ${CMAKE_BINARY_DIR}/tools/otb) even when the otbcli_* launcher is
    // symlinked or staged in a different directory (e.g. build/bin).
    QString bundleAbs = ToolPathManager::instance().otbBundleDir();
    if (bundleAbs.isEmpty()) {
        const QFileInfo toolInfo(toolPath);
        const QString toolDir = toolInfo.absolutePath();
        bundleAbs = QDir(toolDir).filePath(QStringLiteral(".."));
    }

    const QString appPath = QDir(bundleAbs).filePath(QStringLiteral("lib/otb/applications"));
    if (QFileInfo::exists(appPath)) {
        env.insert(QStringLiteral("OTB_APPLICATION_PATH"), appPath);
    }

    const QString bundleBin = QDir(bundleAbs).filePath(QStringLiteral("bin"));
    if (QFileInfo::exists(bundleBin)) {
        const QString path = env.value(QStringLiteral("PATH"));
        // R1-operators-P2-04 (#1944): the list separator is ';' on Windows,
        // not the hardcoded ':' (which silently broke the bundle's PATH).
        env.insert(QStringLiteral("PATH"),
                   bundleBin
                     + (path.isEmpty() ? QString()
                                       : QString(QDir::listSeparator()) + path));
    }

    return env;
}

bool OtbOperatorBase::parseProgress(const QString& line, double& progress) const {
    // OTB progress lines commonly look like:
    //   0% [                                                        ]
    //   50% [#########################                               ]
    // or simply contain a trailing " 45%".
    const QString trimmed = line.trimmed();
    if (trimmed.isEmpty()) return false;

    // Look for a number immediately followed by '%' at the start of the line.
    int i = 0;
    while (i < trimmed.size() &&
           std::isspace(static_cast<unsigned char>(trimmed[i].toLatin1()))) ++i;

    int start = i;
    while (i < trimmed.size() && (trimmed[i].isDigit() || trimmed[i] == '.')) ++i;

    if (i > start && i < trimmed.size() && trimmed[i] == '%') {
        bool ok = false;
        const double value = trimmed.mid(start, i - start).toDouble(&ok);
        if (ok && value >= 0.0 && value <= 100.0) {
            progress = value / 100.0;
            return true;
        }
    }

    return false;
}

} // namespace sicnu::operators::otb
