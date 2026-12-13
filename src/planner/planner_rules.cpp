// src/planner/planner_rules.cpp — the rule table (single definition).
#include "planner/planner_rules.h"

#include <map>

namespace sicnu::planner {

namespace {

// NOTE: the ruleStagesForGoalKind spine skeleton was removed — it had no
// callers: buildCandidatePlan in the planner core materializes the
// import/align/calibrate/analyze/verify/publish sequence directly (with the
// conditional gates inlined at their conditions). A "single definition"
// nothing reads is not a definition; when the spine becomes data-driven the
// table returns here WITH its consumer.

const std::map<std::string, std::vector<std::string>> kAnalysisOutputs = {
    { "measurement", { "index", "probability", "count", "table" } },
    { "classification", { "classes", "none" } },
    { "change", { "none", "classes", "mask", "index" } },
    { "monitoring", { "index", "count", "table", "classes" } },
    { "detection", { "probability", "mask", "classes" } },
    { "temporal_analysis", { "index", "features", "table", "count", "classes" } },
    { "map_product", { "classes", "index", "mask", "features" } },
};

} // namespace

const std::vector<std::string> &allowedAnalysisOutputsForGoalKind( const std::string &goalKind )
{
    static const std::vector<std::string> kNone;
    const auto it = kAnalysisOutputs.find( goalKind );
    return it == kAnalysisOutputs.end() ? kNone : it->second;
}

std::string stageRationale( const std::string &goalKind, const std::string &role,
                            const std::string &family )
{
    if ( role == "import" )
        return "bring the declared assets into the platform before any science runs";
    if ( role == "preprocess" && family == "alignment" )
        return "scenes on different grids cannot be compared lawfully; align before analysis";
    if ( role == "preprocess" && family == "calibration" )
        return "bridge the numeric domain so the analysis consumes the data scale it requires";
    if ( role == "analyze" )
        return "the " + goalKind + " core: produce the measured/derived scientific product";
    if ( role == "verify" )
        return "check the product against the goal's acceptance criteria before publishing";
    if ( role == "publish" )
        return "publish the product so downstream consumers see one stable result";
    if ( role == "record" )
        return "record the scientific steps for reproducibility";
    return "stage " + role + " (" + family + ") for a " + goalKind + " goal";
}

} // namespace sicnu::planner
