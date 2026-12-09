/***************************************************************************
 * exprs/plugin_package.h — local plugin package management (Phase V)
 *
 * A plugin package is a directory containing plugin.json plus its payload
 * (native library, python package, resources, licenses). v1 packages are
 * plain directories (zip/tar bundles are a future format bump: the manifest
 * declares the format, so existing installs stay valid).
 *
 * install(): validates the manifest, then copies the package into the user
 * plugin root under <root>/<plugin-id>. Security:
 *   - every copied path is verified to stay inside source and target
 *     directories (zip-slip / symlink-escape protection; symlinks are
 *     rejected, not followed)
 *   - the target directory is refused if a DIFFERENT plugin id already
 *     occupies it (id takeover)
 ***************************************************************************/
#pragma once

#include <string>
#include <vector>

#include "exprs/plugin_diagnostics.h"
#include "exprs/plugin_manifest.h"

namespace exprs {

class PluginPackage
{
public:
    /// Validates @p sourceDir as a plugin package and installs it into the
    /// user plugin root. Returns the installed directory on success.
    static bool install( const std::string &sourceDir, std::string &installedDir,
                         PluginDiagnosticLog &log );

    /// Removes <userRoot>/<pluginId>. Returns false when the plugin is not
    /// installed in the user root (builtin/system plugins are refused).
    static bool uninstall( const std::string &pluginId, PluginDiagnosticLog &log );

    /// Lists plugin ids currently installed in the user root.
    static std::vector<std::string> installedIds();

    /// Reconciles <userRoot>/.staging after a crashed install (plugin
    /// lifecycle 13.0): restores a <id>.old.<pid> parked install whose
    /// target vanished mid-swap, drops residue whose swap committed, and
    /// ages out abandoned staging trees (24 h). A same-pid or live-owner
    /// park is a transaction in flight — never touched. install() runs
    /// this before staging; the registry runs it at configure() so a crash
    /// heals at startup without waiting for the next install.
    static void reconcileStaging( const std::string &userRoot );

    /// Resolves the manifest's dependency constraints against the CURRENTLY
    /// INSTALLED plugins (plugin-platform 9.0). Ranges: "^X.Y.Z" (same
    /// major), "~X.Y.Z" (same minor), ">=X.Y.Z", "=X.Y.Z", "X.Y.Z" (exact)
    /// and a bare plugin id (any version). Satisfied constraints record an
    /// info diagnostic; unsatisfied ones record a typed DependencyUnresolved
    /// WARNING — install still proceeds. This probe is advisory only: no
    /// load-time dependency gate exists in the current registry contract.
    /// Returns the number of unsatisfied constraints.
    static int reportDependencyStatus( const PluginManifest &manifest,
                                       PluginDiagnosticLog &log );

    /// True when @p version satisfies @p range ("", "^X.Y.Z", "~X.Y.Z",
    /// ">=X.Y.Z", "=X.Y.Z", "X.Y.Z"). Exposed for known-answer tests.
    static bool versionSatisfiesRange( const std::string &version, const std::string &range );
};

} // namespace exprs
