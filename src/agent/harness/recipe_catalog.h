// src/agent/harness/recipe_catalog.h
#pragma once

//
// Harness 4.0 scientific recipes (mission Phase 16).
//
// Recipes are metadata under data/agent/recipes/*.json that *orchestrate
// existing operators* into AgentPlan v2 documents. They never carry kernels:
// the operator registry stays the single algorithm authority. The mini-language
// is three tokens and two step gates:
//   "$<slot>.path"        — bound slot's resolved path/reference
//   "$outputs.<name>"     — derived output path for a declared output
//   "$params.<key>"       — a caller binding under bindings.params, substituted
//                           with its JSON type preserved (number/bool/array/object)
//   "when_slot": "name"   — step included only when that slot is bound
//   "when_slots": [names] — step included only when ALL named slots are
//                           bound (fusion branches)
//   "when_param": "key"   — step included only when bindings.params[key] is
//                           truthy; downstream steps then read their
//                           "params_when_skipped" template instead of
//                           "params"; degradation propagates along declared
//                           step "inputs" wiring only (per branch, #784)
//
// Harness 7.0 (mission Area G) adds two de-duplication mechanisms so the
// catalog does not grow one near-clone file per sensor/filter/classifier:
//   "aliases": ["<old recipe_id>", ...] — deleted near-clone ids resolve to
//                                         this canonical document.
//   "presets": { "<name>": { "step_params": { "<step_id>": {..overrides..} },
//                             "keep_outputs": ["<output name>", ...],
//                             "<flat param key>": value, ... } }
//     chosen via bindings.preset. When instantiateRecipe is called with an
//     alias id (e.g. harness.optical_evi_landsat) and bindings.preset is
//     empty, a matching "_<presetName>" suffix selects that preset
//     automatically. Explicit bindings.preset always wins. Flat keys override
//     ANY step param with the same name (the flood-mapping shape);
//     "step_params" overrides params of one named step; "keep_outputs"
//     filters declared outputs. Application is deterministic and validated at
//     load (preset step/output names must exist).
//

#include <json/json.h>
#include <string>
#include <vector>

#include "harness_error.h"

namespace sicnu::agent::harness {

class RecipeCatalog {
  public:
    static RecipeCatalog &instance();

    /// Directory override (tests); empty restores the default search path
    /// ($SICNU_RECIPES_DIR, <cwd>/data/agent/recipes, <app>/../data/agent/recipes,
    /// SICNU_SOURCE_DIR/data/agent/recipes — same policy as ModelCatalog).
    void setDirectory( const std::string &directory );
    std::string directory() const;

    /// (Re)scans the directory. Returns the number of valid recipes loaded.
    int reload();

    /// Bounded summaries: [{recipe_id, title, intent, slots, step_count}]
    /// plus, when declared, capabilities and applicability modalities
    /// (Platform 6.0 decisionable-knowledge metadata).
    Json::Value listRecipes() const;

    /// Full recipe document; typed failure (empty Json) when unknown.
    /// Alias ids (Harness 7.0) resolve to their canonical document.
    Json::Value recipe( const std::string &recipeId ) const;

    /// Instantiates a recipe into an AgentPlan v2 document. `bindings`:
    /// {slots: {name: "<dataset ref>"}, params: {...}, output_dir: "...",
    ///  outputs: {name: "path"}, preset: "<name>"}. Deterministic: same
    /// inputs, same plan. Fails (empty Json + typed error) on unknown slots
    /// or unresolvable refs (slot refs are resolved through resolveDatasetRef
    /// — no guessing). Gate semantics (Platform 6.0, #784): when_slot/
    /// when_slots/when_param gate a step; degradation runs along the declared
    /// step "inputs" wiring only — an unrelated closed gate never flips a
    /// parallel branch.
    Json::Value instantiateRecipe( const std::string &recipeId, const Json::Value &bindings,
                                   HarnessError &error ) const;

    /// Structural validation of the Platform 6.0 decisionable-knowledge
    /// metadata (capabilities, applicability, presets, limitations,
    /// expected_artifacts, quality_gates) plus the Harness 7.0 alias/preset
    /// internals. All fields optional; present fields are shape- and
    /// budget-checked. Empty returned vector = valid.
    static std::vector<std::string> validateRecipeMetadata( const Json::Value &recipe );

    /// Problems recorded while loading (invalid metadata skipped a document).
    std::vector<std::string> loadProblems() const;

    // ── MCP prompts projection (track 02 WP B) — read-only views ──────────
    //
    // The prompt surface never instantiates plans and never resolves dataset
    // references: it projects the loaded catalog into MCP prompt descriptors
    // and bounded, path-safe render text. Resolution stays at execution time
    // (instantiateRecipe), so the projection has no initialization order of
    // its own and cannot duplicate the harness's resolver semantics.

    /// MCP prompt descriptors, sorted by name: [{name: "recipe/<recipe_id>",
    /// title, description, descriptionLocale: {en, zh}, arguments:
    /// [{name, description, required, schema}]}] (arguments = the recipe's
    /// declared slots). `descriptionLocale.en` is the catalog description,
    /// `zh` the recipe-declared zh description when present (fallback en).
    /// Each argument's `schema` is the single JSON-Schema document this build
    /// can honestly state for a slot binding (see slotArgumentSchema).
    /// Empty array when the catalog is not loaded.
    Json::Value promptSummaries() const;

    /// The per-argument schema projection (phase-2 WP E): slot bindings are
    /// dataset reference strings, so the schema is {"type": "string"} plus
    /// the slot's kind under the "x-sicnu-slot-kind" extension key and the
    /// slot description. @p slot must be a recipe slot object {name, kind?,
    /// description?, required?}.
    static Json::Value slotArgumentSchema( const Json::Value &slot );

    /// Phase-2 WP E: the arguments array for the prompts/get surface —
    /// [{name, description, required, schema}] projected from the recipe's
    /// declared slots (the same projection promptSummaries carries). Returns
    /// an empty array with a typed @p error for an unknown prompt name.
    Json::Value promptArguments( const std::string &promptName, HarnessError &error ) const;

    /// Renders the prompts/get message text for "recipe/<recipe_id>" with
    /// caller-supplied argument values echoed verbatim. @p arguments keys
    /// must match declared slot names (required slots must be present —
    /// typed error otherwise). The text contains no resolved absolute paths
    /// (resolution is an execution-time concern) and no credentials beyond
    /// what the caller echoed.
    /// Returns "" with a typed @p error on unknown prompt or bad arguments.
    std::string promptDocument( const std::string &promptName, const Json::Value &arguments,
                                HarnessError &error ) const;

    bool loaded() const { return mLoaded; }

  private:
    RecipeCatalog() = default;
    std::string defaultDirectory() const;

    std::string mDirectory;
    bool mLoaded = false;
    Json::Value mRecipes{Json::Value( Json::objectValue )}; // recipe_id -> document
    Json::Value mAliases{Json::Value( Json::objectValue )}; // alias -> canonical id
    std::vector<std::string> mLoadProblems;
};

} // namespace sicnu::agent::harness

