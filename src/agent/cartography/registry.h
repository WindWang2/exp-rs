// src/agent/cartography/registry.h
#pragma once

//
// Cartographic Component Library (Phase I) + Template Library (Phase J).
//
// Components: declarative descriptors for the recurring cartographic
// furniture (north arrows, scale bars, legends, titles, …). QGIS-native
// objects stay the single rendering truth; a component only parameterizes
// how MapSpecCompiler creates one.
//
// Templates: compositions of semantic slots + recommended components +
// layout/style policy. `instantiateTemplate` produces a concrete MapSpec
// draft the agent then patches.
//
// Registries load `data/cartography/{components,templates}/*.json` from
// a resolvable directory and fall back to a small embedded safety set so
// headless runs never face an empty catalog.
//

#include <json/json.h>

#include <QMap>
#include <QMutex>
#include <QString>
#include <QStringList>

#include <string>
#include <vector>

namespace sicnu::agent::cartography {

/// Platform 6.0 (Milestone C): maximum number of role-qualified children a
/// composite component may declare. Bounded on purpose — components model
/// cartographic furniture blocks (legend title + classes + ramp + NoData +
/// footer), not unrestricted UI trees. Children do not nest.
inline constexpr int kMaxComponentChildren = 16;

/// Descriptor-level validation shared by the loader and registerComponent.
/// Checks schema v2: id, category, version, variants, defaults,
/// data_bindings, validation, compatibility, layout_constraints shapes;
/// Platform 6.0: bounded `children[]` composite grammar (depth 1, unique
/// roles, ≤ kMaxComponentChildren). Empty returned vector = valid.
std::vector<std::string> validateComponentDescriptor( const Json::Value &descriptor );

/// Resolves component `id` with an optional `variant` applied: the returned
/// copy carries parameters/default = base deep-merged with
/// variants[variant].parameters/default. Null when id (or variant) is
/// unknown.
Json::Value resolveComponent( const QString &id, const QString &variant = QString() );

/// Resolves a MapSpec item's `source_component` reference (string id or
/// {id, variant}) and deep-merges the component's `defaults` and variant
/// parameters *under* the item's explicit fields (ADR 0130 precedence:
/// item > variant > component defaults). Platform 6.0: composite component
/// `children[]` are materialized under the item (explicit per-role item
/// children win; missing roles are inherited). Unknown references leave the
/// item untouched and set *error.
bool applyComponentDefaults( Json::Value &item, QString *error = nullptr );

/// The MapSpec collection a component category instantiates into.
/// Empty string for unknown categories.
std::string collectionForCategory( const std::string &category );

//
// Platform 6.0 (Milestone D): semantic template taxonomy. Templates declare
// orthogonal facets instead of proliferating near-duplicate files:
//   facets: { tasks: [...], medium: "...", purpose: "..." }
// Closed vocabularies — search and matching fail loudly on typos rather
// than silently missing.
//

/// True when `task` is a known task facet (classification, change, sar,
/// vegetation, agriculture, water, disaster, terrain, time-series,
/// accuracy, publication, uncertainty).
bool isTemplateTask( const std::string &task );
/// True when `medium` is a known medium facet (screen, a4, a3, a0, report,
/// atlas).
bool isTemplateMedium( const std::string &medium );
/// True when `purpose` is a known purpose facet (exploration, analysis,
/// operational, scientific, presentation).
bool isTemplatePurpose( const std::string &purpose );

/// Validates a template descriptor's `facets` and `variants` surfaces
/// (Platform 6.0). Appends problems; empty means valid.
std::vector<std::string> validateTemplateFacets( const Json::Value &descriptor );

/// Faceted template query (Platform 6.0). Empty strings are ignored;
/// `page`/`pageSize` clamp to bounded values. Deterministic: hits are
/// id-ordered; every hit carries `match: {score, reasons[]}` so callers can
/// explain why a template matched (and why others did not).
struct TemplateQuery
{
    std::string task;      ///< exact match over facets.tasks or suitable_tasks
    std::string medium;    ///< exact facets.medium
    std::string purpose;   ///< exact facets.purpose
    std::string keyword;   ///< substring over id + description
    int page = 0;
    int pageSize = 20;     ///< clamped to [1, 50]
};

/// Faceted search over `templates` (an array of resolved descriptors).
/// Returns {items: [{...compact summary..., match}], total, page, page_size,
/// next_page|null}. Items without declared facets still match keyword
/// queries (legacy documents), ranked last.
Json::Value searchTemplates( const Json::Value &templates, const TemplateQuery &query );

/// Compact, bounded template summary for search results (token budget):
/// {id, description(truncated), page, medium, purpose, tasks, slot_roles}.
Json::Value compactTemplateSummary( const Json::Value &descriptor );

/// Platform 9.0: bounded semantic diff of two RESOLVED template
/// descriptors. Slots are compared by role (added/removed/changed);
/// top-level members by JSON member (added/removed/changed, with the
/// stringified before/after values truncated for the token budget). The
/// output carries a `truncated` flag when the delta list hit its cap —
/// the diff is evidence for the agent, never a full-document dump.
Json::Value diffTemplates( const Json::Value &before, const Json::Value &after );

//
// Template governance (Cartography Production 11.0).
//
// Descriptors now carry a governance surface alongside the composition
// surface: a `descriptor_version` with a real migration path (the analog
// of upgradeMapSpec the catalog never had), a lifecycle (`deprecated`,
// `replaced_by`) and a `required_furniture` contract that instantiates
// into the draft and is enforced by preflight.
//

/// Current descriptor governance schema. v2 = v1 + governance members
/// (descriptor_version, required_furniture, deprecated/replaced_by);
/// every member is optional, so v2 is a strict superset of v1.
inline constexpr int kTemplateDescriptorVersion = 2;

/// The closed required_furniture role vocabulary, mapped onto the
/// semantic_role prefixes templates/components stamp ("title" →
/// "title.", "scale_bar" → "scalebar.", …).
bool isRequiredFurnitureRole( const std::string &role );

/// required_furniture role → the semantic_role prefix it enforces
/// ("title" → "title.", "scale_bar" → "scalebar.", "data_source" →
/// "source."). Empty for unknown roles.
std::string requiredFurnitureRolePrefix( const std::string &role );

/// Governance-surface validation: descriptor_version (absent = 1),
/// lifecycle shape, required_furniture entries ({role, label?}, ≤16).
/// Empty returned vector = valid.
std::vector<std::string> validateTemplateGovernance( const Json::Value &descriptor );

/// Migrates a descriptor to kTemplateDescriptorVersion. v1 → v2 stamps the
/// version and derives `required_furniture` from the declared slot roles
/// (title.main → title, legend.primary → legend, scalebar.primary →
/// scale_bar, north_arrow.primary → north_arrow, source.primary →
/// data_source, map.primary → map) when the descriptor declares none.
/// Idempotent: v2 descriptors pass through unchanged; unknown/future
/// versions come back verbatim with a problem. Malformed input is returned
/// unchanged.
Json::Value upgradeTemplateDescriptor( const Json::Value &descriptor,
                                       std::vector<std::string> *problems = nullptr );

/// Lifecycle projection of a descriptor: {deprecated: bool,
/// replaced_by: string|null}. Replaced-by chains are NOT followed here —
/// the catalog loader reports broken chains as load problems.
Json::Value templateLifecycle( const Json::Value &descriptor );

class ComponentRegistry
{
  public:
    static ComponentRegistry &instance();

    /// Directory override (scans *.json); reloads lazily.
    void setDirectory( const QString &dir );
    QString directory() const;

    /// All components as a JSON array of descriptors.
    Json::Value components() const;

    /// Components of one category (empty category = all).
    Json::Value byCategory( const QString &category ) const;

    Json::Value find( const QString &id ) const; ///< Null when unknown.

    /// Registers one component descriptor programmatically (validated).
    bool registerComponent( Json::Value descriptor, QString *error = nullptr );

    /// Problems recorded while loading (invalid descriptors skipped).
    QStringList loadProblems() const;

    /// Reload from disk (directory() or default resolution).
    void reload();

  private:
    ComponentRegistry();
    /// Caller must hold mMutex.
    void ensureLoadedLocked() const;
    void loadEmbeddedDefaults();

    mutable QMutex mMutex;
    mutable bool mLoaded = false;
    QString mDirectory;
    mutable QMap<QString, Json::Value> mComponents; // id -> descriptor
    mutable QStringList mLoadProblems;
};

class TemplateRegistry
{
  public:
    static TemplateRegistry &instance();

    void setDirectory( const QString &dir );
    QString directory() const;

    Json::Value templates() const;
    Json::Value find( const QString &id ) const;

    /// Faceted search over the loaded catalog (Platform 6.0) — see
    /// searchTemplates(). Deterministic and bounded.
    Json::Value search( const TemplateQuery &query ) const;

    bool registerTemplate( Json::Value descriptor, QString *error = nullptr );

    /// Problems recorded while resolving `extends` chains at load time
    /// (cycles, unknown parents). Empty on a healthy catalog.
    QStringList loadProblems() const;

    void reload();

    /// Instantiates a template into a MapSpec draft:
    /// slots → concrete items (semantic_role stamped, rect from the slot or
    /// template layout policy), recommended components appended.
    /// `params` may carry {layout_name, title, source_note, layers: []}.
    /// Returns an empty value with *error on unknown template.
    Json::Value instantiateTemplate( const QString &id, const Json::Value &params,
                                     QString *error = nullptr ) const;

  private:
    TemplateRegistry();
    /// Caller must hold mMutex.
    void ensureLoadedLocked() const;
    void loadEmbeddedDefaults();

    mutable QMutex mMutex;
    mutable bool mLoaded = false;
    QString mDirectory;
    mutable QMap<QString, Json::Value> mTemplates; // id -> resolved descriptor
    mutable QStringList mLoadProblems;
};

/// Builds the deterministic machine catalog index (token sets, components,
/// templates) behind the gallery docs and the docs-drift test. Iteration
/// order is id-sorted, so identical catalogs produce identical output.
Json::Value buildCatalogIndex();

} // namespace sicnu::agent::cartography
