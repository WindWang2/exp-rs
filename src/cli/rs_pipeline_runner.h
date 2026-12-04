/***************************************************************************
 * rs_pipeline_runner.h  —  Headless pipeline executor for RSOperators
 ***************************************************************************/
#pragma once

#include <json/json.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <QString>
#include <QVariantMap>

namespace sicnu::data { class DataManager; }
namespace sicnu::app { class ProjectContext; }
namespace sicnu::workflow { class WorkflowRun; }
namespace sicnu::experiment { class WorkflowExperimentMonitor; }
class PluginHost;
class SicnuAppInterface;

namespace sicnu::cli {

/**
 * \brief Headless multi-step pipeline executor (ADR 0016).
 *
 * Converts CLI pipeline JSON into a TaskCenter DAG and runs it only through
 * `TaskCenter::submitPipeline` — no local step-index execution loop.
 *
 * Pipeline JSON format:
 * \code{.json}
 * {
 *   "name": "NDVI then smooth",
 *   "steps": [
 *     {"id": "s1", "operator": "rs:spectral_index", "params": {"input": "in.tif", "output": "ndvi.tif", "index": "NDVI"}},
 *     {"id": "s2", "operator": "opencv:gaussian_blur", "params": {"input": "$s1.output", "output": "smooth.tif", "kernelSize": 5}}
 *   ]
 * }
 * \endcode
 *
 * Sequential steps are parent-gated automatically. Optional `$stepId.output`
 * placeholders are resolved by TaskCenter before launching dependents.
 *
 * Progress/log callbacks remain for stdout / GUI / log file reporting.
 */
class RsPipelineRunner {
public:
    struct StepResult {
        std::string operatorName;
        Json::Value params;
        Json::Value result;
        bool success = false;
        std::string errorMessage;
        int errorCode = 0;
    };

    struct PipelineResult {
        bool success = false;
        std::vector<StepResult> steps;
        std::string errorMessage;
        /// #1798 (SPP-6): true when the failure is malformed/unreadable
        /// INPUT (bad JSON shape, unopenable file) rather than an execution
        /// failure — the CLI exit-code contract maps this to InvalidInput(6)
        /// instead of GenericError(1), and no jsoncpp exception may ever
        /// escape as std::terminate.
        bool invalidInput = false;
    };

    /**
     * \brief Callback types for progress and log reporting.
     */
    using ProgressCallback = std::function<void(int stepIndex, int totalSteps,
                                                double stepProgress,
                                                const std::string& message)>;
    using LogCallback = std::function<void(const std::string& level,
                                           const std::string& message)>;

    /**
     * \brief Construct a runner with optional callbacks.
     */
    explicit RsPipelineRunner(ProgressCallback progressCallback = {},
                              LogCallback logCallback = {});

    ~RsPipelineRunner();

    /**
     * \brief Register a Python plugin directory to load before running the pipeline.
     * Returns false (setting `errorOut`) for an empty or nonexistent directory.
     * Loading itself stays lazy — it happens on the first run.
     */
    bool addPythonPluginDirectory(const std::string& dirPath, std::string* errorOut = nullptr);

    /**
     * \brief Optional DataManager receiving completed step outputs as
     * TaskTemporary Data Assets (ADR 0023). Null by default: no registration.
     */
    void setAssetRegistry(sicnu::data::DataManager* dataManager);

    /// Legacy pipelines execute sequentially; workflow documents supply their own DAG.
    enum class StepOrdering { Sequential, ExplicitDependencies };

    /**
     * \brief Run a pipeline from a JSON document.
     *
     * @param pipelineJson JSON object with a "steps" array.
     * @return PipelineResult with per-step outcomes.
     */
    PipelineResult runFromJson(const Json::Value& pipelineJson,
                               StepOrdering ordering = StepOrdering::Sequential);
    /// #1798: the try/catch boundary implementation (runFromJson wraps it
    /// so no Json::LogicError escapes the legacy --pipeline path).
    PipelineResult runFromJsonChecked(const Json::Value& pipelineJson,
                                      StepOrdering ordering = StepOrdering::Sequential);
    /**
     * \brief Run a pipeline from a file path.
     *
     * @param filePath Path to a .json pipeline file.
     * @return PipelineResult with per-step outcomes.
     */
    PipelineResult runFromFile(const std::string& filePath);

    /**
     * \brief Resume an interrupted/crashed tracked run from its checkpoint
     * (#668 production surface, paired with the CLI --resume flag and the
     * MCP resume_workflow tool).
     *
     * Startup reconciliation runs first: checkpoints left in a Running state
     * by a crashed process are transitioned to Interrupted (idempotent for
     * already-terminal runs). Steps whose recorded output still exists on
     * disk are NOT re-executed; only the remaining steps are resubmitted.
     * The returned PipelineResult reports every step of the run (pre-completed
     * steps carry their recorded output).
     *
     * @param runId Tracked run id (see --list-runs / checkpoint files).
     * @return PipelineResult; errorMessage explains an unresumable run.
     */
    PipelineResult resumeRun(const std::string& runId);

    /**
     * \brief Opt-in scientific recording for THIS runner's pipelines
     * (MLOps 9.0: the 8.0 documented follow-up — CLI pipelines now flow
     * through WorkflowExperimentMonitor into an ExperimentStore, exactly
     * like MCP-recorded submissions; nothing records without this).
     *
     * The experiment db/experiment are created idempotently on first run.
     * Identity pins are optional; only non-empty values bind (an
     * auto-recorded run never fabricates dataset/split/model identity).
     */
    struct RecordingOptions {
        bool enabled = false;
        std::string experimentDbPath;
        std::string experimentId;
        std::string experimentName;   ///< defaults to experimentId when empty
        std::string objective;
        std::string datasetDbPath;    ///< optional: enables dataset pin verification
        std::string datasetVersionId; ///< optional pins below
        std::string splitManifestId;
        std::string modelId;
        std::string modelDigest;
        unsigned long long seed = 0;
        bool hasSeed = false;
    };

    void setRecordingOptions(const RecordingOptions& options);

    /**
     * \brief Validate a pipeline JSON without executing it.
     *
     * @param pipelineJson JSON object to validate.
     * @param errorMessage Receives validation error text on failure.
     * @return true if the pipeline is well-formed.
     */
    static bool validatePipelineJson(const Json::Value& pipelineJson,
                                     std::string* errorMessage = nullptr);

private:
    /// Lazily creates + enables the experiment monitor (recording opt-in).
    bool ensureRecordingEnabled();
    /// Records one submitted pipeline (start transition + pins) through the
    /// monitor; failures are reported via the log callback, never fatal —
    /// a recording outage must not change execution semantics.
    void recordSubmission(long pipelineId);
    /// Terminal recording on a return path (see the .cpp for the rationale);
    /// a member so failures log through reportLog like every other path.
    void flushRecording(long pipelineId);
    void reportProgress(int stepIndex, int totalSteps, double stepProgress,
                        const std::string& message) const;
    void reportLog(const std::string& level, const std::string& message) const;
    /// Registers one completed step's output file as a TaskTemporary asset and
    /// attaches its derivation record (shared by the fresh-run loop and the
    /// resume pre-resolved loop — adversarial review of #724). The workflow
    /// context (when the caller has one) is stamped into the derivation
    /// record's workflowId/workflowRunId/stepId (#727: lineage must carry the
    /// step relationship, not only a task reference). The execution
    /// fingerprint (#726) rides along for the revision-convergence decision.
    void registerOutputAsset(const QString &path, const QString &algorithmId,
                             const QVariantMap &parameterMap, const QString &taskReference,
                             const QString &workflowId = QString(),
                             const QString &workflowRunId = QString(),
                             const QString &stepId = QString(),
                             const QString &executionFingerprint = QString());
    /// Registration order follows the data dependency (#727): checkpoint-served
    /// (pre-crash) assets and derivations first, fresh outputs after — a fresh
    /// downstream step's lineage can only resolve if its checkpoint-served
    /// input is already a registered asset. Registers every completed plan of
    /// @a run that has no task in the current (resume) pipeline.
    void registerCheckpointServedOutputs(const sicnu::workflow::WorkflowRun *run);
    /// Registers the FRESH pipeline's completed outputs (post-execution loop).
    void registerStepOutputs(long pipelineId);
    bool ensurePythonPluginsLoaded();
    /// Owns the run's DataManager (unless setAssetRegistry injected one) and
    /// wires both process-wide catalog seams on the owning thread. Called by
    /// every run entry point (fresh + resume), independent of the Python
    /// plugin stack (adversarial review of #724).
    bool ensureCatalogSeams();

    ProgressCallback m_progressCallback;
    LogCallback m_logCallback;
    sicnu::data::DataManager* m_dataManager = nullptr;
    std::unique_ptr<sicnu::data::DataManager> m_ownedDataManager;
    RecordingOptions m_recordingOptions;
    /// Created lazily by ensureRecordingEnabled(); shared_ptr so the
    /// out-of-line destructor compiles with the type incomplete here.
    std::shared_ptr<sicnu::experiment::WorkflowExperimentMonitor> m_monitor;
    // Headless plugin stack (ADR 0023, TICKET-14), created lazily on first use.
    // Declaration order is destruction-safety: the PluginHost tears down first,
    // then the interface, then the context that owns the DataManager plugins see.
    // Members are shared_ptr (not unique_ptr) so the out-of-line destructor can
    // compile even when SICNU_EMBED_PYTHON is off and these types are incomplete
    // in this TU (shared_ptr does not require a complete type at destruction).
    std::shared_ptr<sicnu::app::ProjectContext> m_projectContext;
    std::shared_ptr<SicnuAppInterface> m_appInterface;
    std::shared_ptr<PluginHost> m_pluginHost;
    std::vector<std::string> m_pythonPluginDirs;
};

} // namespace sicnu::cli
