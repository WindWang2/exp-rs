// diagnostics_bundle.h — Qt-free support-bundle assembly + redaction
// (GOAL 02 WP-B). One call stages every collectible member of
// `sicnu-support-bundle-<ts>.zip` into a staging directory and writes the
// `sicnu.support-bundle/1` manifest (files[]{name,bytes,sha256},
// generatedAtMs, build identity, applied redaction rule names, missing[]).
// When options.targetZip is set the core itself packs the staged members
// with a built-in STORE-method zip writer (DECISIONS D-016 — QgsZipUtils is
// Qt-bound and unreachable from the CLI without an out-of-scope CMake
// edit) and publishes it via temp-file + rename — no Qt here.
//
// Redaction runs before any member is written; a rule hit that is merely
// plausible is still redacted (GOAL autonomy default 2). Collection failure
// degrades to missing[] with the bundle still generated (partial), and
// members are individually bounded: log tails ≤ logTailLines lines, staged
// total ≤ maxBundleBytes, whole collection ≤ collectBudgetMs.
#pragma once

#include <json/json.h>

#include <functional>
#include <string>
#include <vector>

namespace sicnu::app::bundle
{

struct BundleOptions
{
    /// Directory the member files are staged into (created on demand).
    std::string stagingDir;
    /// Receipts root; members are read from
    /// <installationPrefix>/share/sicnu-geo-rs/{pi-runtime,pi-product,
    /// python-runtime,node-runtime}.json. Empty → receipts missing[].
    std::string installationPrefix;
    /// Produces the most recent `sicnu.doctor-report/1` document (may
    /// return a null Json::Value). Unset → data-doctor summary missing[].
    std::function<Json::Value()> doctorReportProvider;
    /// Log files whose last @p logTailLines lines are packaged (redacted).
    std::vector<std::string> logFilePaths;
    /// Build identity; empty fields become "unknown" in build.json.
    std::string gitSha;
    std::string version;
    /// Best-effort git sha fallback: when gitSha is empty and this directory
    /// carries a .git tree, HEAD is read from it (deployment builds have no
    /// .git → stays "unknown").
    std::string repoRoot;
    /// Most recent agent.run.metrics records kept from the live trace sink.
    long long metricsLimit = 1000;
    /// Per-file log tail budget (GOAL autonomy default 4).
    long long logTailLines = 2000;
    /// Staged-total byte budget (50 MiB) and wall-clock budget (60 s).
    long long maxBundleBytes = 50LL * 1024 * 1024;
    long long collectBudgetMs = 60000;
    /// When non-empty, the staged members are additionally packed into this
    /// zip (STORE entries — no compression dependency; readable by unzip,
    /// Windows Explorer and Python zipfile) via a temp-file + rename publish.
    std::string targetZip;
};

struct BundleMember
{
    std::string name;
    long long bytes = 0;
    std::string sha256;
};

struct BundleManifest
{
    std::vector<BundleMember> files;
    /// "<member name> (<reason>)" entries — collection failure keeps the
    /// bundle alive as `partial`.
    std::vector<std::string> missing;
    long long generatedAtMs = 0;
    std::string gitSha;
    std::string version;
    std::string platform;
    std::vector<std::string> redaction;

    Json::Value toJson() const;
};

struct BundleOutcome
{
    bool ok = false;
    /// True when at least one member landed in missing[].
    bool partial = false;
    BundleManifest manifest;
    /// Staged members (name → absolute staged path); the zip packs exactly
    /// these names plus manifest.json.
    struct Member
    {
        std::string name;
        std::string path;
    };
    std::vector<Member> members;
    /// Set when options.targetZip was given and the pack succeeded.
    std::string zipPath;
    long long zipBytes = 0;
    std::string error;
    /// True when the staging directory itself was unusable (CLI maps this
    /// to RuntimeUnavailable instead of ExecutionFailure).
    bool stagingFailure = false;
};

/// Applies every redaction rule (bearer-token, basic-auth, secret-assignment,
/// query-secret, endpoint-host, home-path, email) and returns the text.
std::string redactText( const std::string &input );

/// Resolves the default log-tail sources: the NDJSON trace files the file
/// sink writes when SICNU_TRACE is enabled — same directory/baseName
/// semantics as installFileSinkFromEnv (which lives in the GUI bootstrap
/// the CLI cannot reach). Only files that already exist are returned;
/// empty when tracing is off. Adapters pass the result as
/// BundleOptions::logFilePaths so the "日志尾部" member is actually wired.
std::vector<std::string> defaultTraceLogPaths();

/// Names of the rules redactText applies, in application order — what the
/// manifest's `redaction[]` records.
std::vector<std::string> activeRedactionRules();

/// Collects, redacts and stages the bundle. Never throws; failures land in
/// BundleOutcome (ok=false only when even the staging dir is unusable).
BundleOutcome prepareSupportBundle( const BundleOptions &options );

} // namespace sicnu::app::bundle
