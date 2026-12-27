// Phase 8 — cropped-profile assembly smoke test.
//
// Verifies the headless assembly host contract that the Phase 8 split of
// sicnu_processing / sicnu_geo_rs_shell must preserve: the build-system
// domain profile (generated sicnu_feature_flags.h) and the runtime assembly
// host (sicnu_domain_assembly + sicnu_app_component_bootstrap) must agree on
// which functional domains are active, headless-only assembly must skip UI
// cleanly, and teardown must stay deterministic. Zero qgis_core/qgis_gui/
// Qt6::Widgets dependencies — this binary builds in cropped profiles too.

#include <catch2/catch_test_macros.hpp>

#include "app/component_shell_bootstrap.h"
#include "sicnu_feature_flags.h"

#include <QHash>
#include <QString>
#include <QStringList>

using namespace sicnu::app;

namespace {

/// compiled-in domain switches, straight from the build-system generated
/// header (SICNU_FEATURE_FLAGS_GENERATED_DIR) — the cropped-profile truth.
QHash<QString, int> compiledInDomainFlags() {
  return {
      {QStringLiteral("foundation"), EXP_RS_FEATURE_FOUNDATION},
      {QStringLiteral("display"), EXP_RS_FEATURE_DISPLAY},
      {QStringLiteral("raster_base"), EXP_RS_FEATURE_RASTER_BASE},
      {QStringLiteral("vector_base"), EXP_RS_FEATURE_VECTOR_BASE},
      {QStringLiteral("preprocess"), EXP_RS_FEATURE_PREPROCESS},
      {QStringLiteral("classification"), EXP_RS_FEATURE_CLASSIFICATION},
      {QStringLiteral("spatial_analysis"), EXP_RS_FEATURE_SPATIAL_ANALYSIS},
      {QStringLiteral("extension"), EXP_RS_FEATURE_EXTENSIONS},
  };
}

} // namespace

TEST_CASE("Phase8Assembly: bootstrap agrees with the compiled-in domain profile",
          "[components][shell][phase8]") {
  ShellComponentBootstrap bootstrap;

  // Empty profileName = honor EXP_RS_ENABLE_* compile flags (the generated
  // header's EXP_RS_FEATURE_* mirror exactly those options).
  ShellBootstrapOptions opts;
  opts.headlessOnly = false;

  const auto report = bootstrap.bootstrap(opts);
  REQUIRE(report.ok);
  REQUIRE(report.errors.isEmpty());
  REQUIRE(bootstrap.isBootstrapped());

  // Foundation is a required domain in every legal profile.
  REQUIRE(report.activeDomains.contains(QStringLiteral("foundation")));

  const auto flags = compiledInDomainFlags();
  const auto inventory = bootstrap.activeDomainInventory();
  REQUIRE(inventory.size() == flags.size());
  for (const auto &entry : inventory) {
    INFO("domain=" << entry.domainId.toStdString());
    REQUIRE(flags.contains(entry.domainId));
    const bool compiled = flags.value(entry.domainId) == 1;
    REQUIRE(entry.compiledIn == compiled);
    // The assembled-domain list and the compiled-in flags must not diverge.
    REQUIRE(report.activeDomains.contains(entry.domainId) == compiled);
  }

  // JSON summary stays valid in cropped profiles (assembly diagnostics path).
  REQUIRE_FALSE(report.toJsonSummary().isEmpty());

  bootstrap.shutdown();
  REQUIRE_FALSE(bootstrap.isBootstrapped());
  REQUIRE(bootstrap.componentManager().activeLoadOrder().empty());
}

TEST_CASE("Phase8Assembly: headless-only assembly skips UI and tears down in reverse",
          "[components][shell][phase8]") {
  ShellComponentBootstrap bootstrap;

  ShellBootstrapOptions opts;
  opts.headlessOnly = true;
  opts.includeOptional = true;

  const auto report = bootstrap.bootstrap(opts);
  REQUIRE(report.ok);
  REQUIRE(report.headlessOnly);
  REQUIRE(report.runtimeComponentCount() >= 1);
  REQUIRE(report.skippedUiCount() >= 1);

  // Every loaded runtime component stays non-UI in headless mode.
  for (const auto &diag : bootstrap.componentManager().diagnostics()) {
    if (diag.state == sicnu::components::ComponentState::Initialized) {
      REQUIRE(diag.kind != sicnu::components::ComponentKind::UiPlugin);
    }
  }

  const QStringList tornDown = bootstrap.shutdown();
  REQUIRE_FALSE(bootstrap.isBootstrapped());
  REQUIRE(tornDown.size() == report.assembledUiOrder.size());
  for (int i = 0; i < tornDown.size(); ++i) {
    REQUIRE(tornDown[i] == report.assembledUiOrder[report.assembledUiOrder.size() - 1 - i]);
  }
  REQUIRE(bootstrap.componentManager().activeLoadOrder().empty());
}

TEST_CASE("Phase8Assembly: unknown profile fails cleanly without activating components",
          "[components][shell][phase8]") {
  ShellComponentBootstrap bootstrap;

  ShellBootstrapOptions opts;
  opts.profileName = QStringLiteral("nonexistent_profile_xyz");

  const auto report = bootstrap.bootstrap(opts);
  REQUIRE_FALSE(report.ok);
  REQUIRE_FALSE(report.errors.isEmpty());
  REQUIRE_FALSE(bootstrap.isBootstrapped());
  REQUIRE(bootstrap.componentManager().activeLoadOrder().empty());
}
