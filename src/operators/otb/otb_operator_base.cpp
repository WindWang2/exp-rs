/***************************************************************************
 * otb_operator_base.cpp  —  Common OTB CLI execution logic
 ***************************************************************************/
#include <QFile>
#include "otb_operator_base.h"

#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/framework/rs_schema.h"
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
    context.logInfo("Command: " + redactedCommandLine(program, args).toStdString());

    if (!runOtbProcess(program, args, context, params)) {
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

    // Best-effort output cleanup (#647): OTB applications write their product
    // at their output parameter. On cancellation or a non-zero exit the truncated
    // file must be removed instead of left looking like a result.
    // swarm-review OPS-RT-3: the parameter is not always spelled "-out" —
    // Segmentation writes "-mode.vector.out"/"-mode.raster.out" and
    // TrainImagesClassifier "-io.out", so the literal "-out" scan missed them
    // and left truncated products behind on cancel/failure. Match output
    // parameter NAMES only: an input value such as `/tmp/scene.out` is data,
    // not a flag, and must not redirect cleanup at the following argument
    // (R1-operators-P2-03 / #1944).
    // F09: Partial outputs are preserved under a .partial extension for
    // diagnostics and forensics rather than discarded, but never exposed as
    // a valid product.
    // #2768: the child never sees the final target path. It writes a reserved
    // STAGED path in the target directory and the product group is published
    // only after a clean exit — a failed/cancelled/timed-out run leaves a
    // pre-existing product at the target untouched (previously OutputCleanup
    // renamed or even deleted it because it could not tell the old product
    // apart from this round's partial output).
    QString outputPath;
    int outputValueIndex = -1;
    bool outputInline = false;
    for (int i = 0; i < args.size(); ++i) {
        QString inlineValue;
        if (!parseOtbOutputParameter(args.at(i), &inlineValue))
            continue;
        if (args.at(i).contains(QLatin1Char('='))) {
            outputPath = inlineValue;
            outputValueIndex = i;
            outputInline = true;
            break;
        }
        if (i + 1 < args.size()) {
            outputPath = args.at(i + 1);
            outputValueIndex = i + 1;
            break;
        }
    }
    QString stagedOutputPath;
    QStringList effectiveArgs = args;
    // OTB extended filenames append write directives after '?' (e.g.
    // "out.tif?gdal:co:TILED=YES"); the query is not part of the on-disk
    // name. Staging keys off the base path and the query rides along so the
    // child applies the same creation options to the staged artifact.
    const int queryPos = outputPath.indexOf(QLatin1Char('?'));
    const QString outputBasePath = queryPos >= 0 ? outputPath.left(queryPos) : outputPath;
    const QString outputQuery = queryPos >= 0 ? outputPath.mid(queryPos) : QString();
    if (!outputBasePath.isEmpty() && outputValueIndex >= 0) {
        stagedOutputPath = QString::fromStdString(
            sicnu::geo::atomic_fs::reservedStagedPathFor(outputBasePath.toStdString()));
        if (outputInline) {
            const QString token = effectiveArgs.at(outputValueIndex);
            effectiveArgs[outputValueIndex] =
                token.left(token.indexOf(QLatin1Char('=')) + 1) + stagedOutputPath + outputQuery;
        } else {
            effectiveArgs[outputValueIndex] = stagedOutputPath + outputQuery;
        }
    }

    proc.start(program, effectiveArgs);

    if (!proc.waitForStarted(10000)) {
        throw RSOperatorError(ErrorCode::OtbError,
                              "Failed to start OTB application: " + proc.errorString().toStdString());
    }

    QString accumulatedOutput;
    struct OutputCleanup {
        QString path;
        QString targetPath;
        bool committed = false;
        ~OutputCleanup() {
            if (!path.isEmpty() && !committed && QFile::exists(path)) {
                // The staged artifact is the only thing this round may have
                // written; the target product is never touched (#2768). The
                // F09 forensics contract still lands the partial beside the
                // TARGET name so it stays discoverable — the .partial sibling
                // is diagnostic residue, never a product, and rotating an
                // older .partial matches the pre-staging behavior.
                const QString partialPath =
                    (targetPath.isEmpty() ? path : targetPath) + QStringLiteral(".partial");
                if (QFile::exists(partialPath))
                    QFile::remove(partialPath);
                if (!QFile::rename(path, partialPath)) {
                    QFile::remove(path);
                }
            }
        }
    };
    // Cleanup only ever moves/removes the STAGED artifact — never the target
    // product itself.
    OutputCleanup cleanup{ stagedOutputPath, outputBasePath };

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
            accumulatedOutput += text;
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
        accumulatedOutput += text;
        context.logInfo(text.toStdString());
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

    if (!stagedOutputPath.isEmpty()
        && sicnu::geo::atomic_fs::fileExists(stagedOutputPath.toStdString())) {
        // Zero-exit success with a real product: publish the staged group
        // (main file last, sidecar family included) onto the target. A
        // publish failure escapes through the same cleanup path — the
        // complete-but-unpublished staged artifact is preserved as .partial
        // and the target keeps its previous contents. (A zero exit without a
        // product file keeps the pre-#2768 lenient contract — some apps treat
        // the output as optional.)
        sicnu::geo::atomic_fs::publishStagedGroup(stagedOutputPath.toStdString(),
                                                  outputBasePath.toStdString());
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
