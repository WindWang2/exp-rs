#include <catch2/catch_test_macros.hpp>

#include "app/component_shell_bootstrap.h"

#include <QJsonDocument>
#include <QJsonObject>

using namespace sicnu::app;
using namespace sicnu::assembly;

namespace {

class RecordingUiSink final : public IUiAssemblySink {
public:
  QString failOnId;
  QStringList mountedOrder;
  QStringList unmountedOrder;

  bool mountComponent(const UiComponentDescriptor &descriptor, QString *errorOut) override {
    if (!failOnId.isEmpty() && descriptor.id == failOnId) {
      if (errorOut) {
        *errorOut = QStringLiteral("injected mount failure for %1").arg(descriptor.id);
      }
      return false;
    }
    mountedOrder.append(descriptor.id);
    return true;
  }

  void unmountComponent(const QString &componentId) override {
    unmountedOrder.append(componentId);
  }
};

} // namespace

TEST_CASE("ShellComponentBootstrap: full 8-domain startup, inventory, and reverse shutdown",
          "[components][shell][phase6]") {
  ShellComponentBootstrap bootstrap;
  RecordingUiSink sink;

  ShellBootstrapOptions opts;
  opts.headlessOnly = false;
  opts.includeOptional = true;

  const auto report = bootstrap.bootstrap(opts, &sink);
  REQUIRE(report.ok);
  REQUIRE(report.errors.isEmpty());
  REQUIRE(bootstrap.isBootstrapped());
  REQUIRE(report.activeDomains.size() == 8);
  REQUIRE(report.runtimeComponentCount() >= 8);
  REQUIRE(report.assembledUiCount() >= 8);
  REQUIRE(sink.mountedOrder == report.assembledUiOrder);

  // Inventory covers all 8 functional domains with active runtime + UI components.
  const auto inventory = bootstrap.activeDomainInventory();
  REQUIRE(inventory.size() == 8);
  for (const auto &entry : inventory) {
    REQUIRE(entry.compiledIn);
    REQUIRE(entry.runtimeEnabled);
    REQUIRE_FALSE(entry.activeRuntimeComponents.isEmpty());
    REQUIRE_FALSE(entry.assembledUiComponents.isEmpty());
  }

  // JSON summary is valid and reports ok=true.
  const auto doc = QJsonDocument::fromJson(report.toJsonSummary().toUtf8());
  REQUIRE(doc.isObject());
  REQUIRE(doc.object().value(QStringLiteral("ok")).toBool());

  // Deterministic reverse-order shutdown.
  const QStringList tornDown = bootstrap.shutdown();
  REQUIRE_FALSE(bootstrap.isBootstrapped());
  REQUIRE(tornDown.size() == report.assembledUiOrder.size());
  for (int i = 0; i < tornDown.size(); ++i) {
    REQUIRE(tornDown[i] == report.assembledUiOrder[report.assembledUiOrder.size() - 1 - i]);
  }
  REQUIRE(sink.unmountedOrder == tornDown);
  REQUIRE(bootstrap.componentManager().activeLoadOrder().empty());
}

TEST_CASE("ShellComponentBootstrap: headlessOnly skips UI-only components cleanly",
          "[components][shell][phase6]") {
  ShellComponentBootstrap bootstrap;
  RecordingUiSink sink;

  ShellBootstrapOptions opts;
  opts.headlessOnly = true;
  opts.includeOptional = true;

  const auto report = bootstrap.bootstrap(opts, &sink);
  REQUIRE(report.ok);
  REQUIRE(report.headlessOnly);
  REQUIRE(report.runtimeComponentCount() >= 1);
  REQUIRE(report.skippedUiCount() >= 1);

  // Every runtime component loaded in headlessOnly must NOT be UiPlugin.
  for (const auto &diag : bootstrap.componentManager().diagnostics()) {
    if (diag.state == sicnu::components::ComponentState::Initialized) {
      REQUIRE(diag.kind != sicnu::components::ComponentKind::UiPlugin);
    }
  }

  // At least one UI descriptor must record HeadlessModeIncompatible.
  bool sawHeadlessSkip = false;
  for (const auto &rec : report.uiRecords) {
    if (!rec.assembled && rec.skipReason == AssemblySkipReason::HeadlessModeIncompatible) {
      sawHeadlessSkip = true;
    }
  }
  REQUIRE(sawHeadlessSkip);

  bootstrap.shutdown();
  REQUIRE_FALSE(bootstrap.isBootstrapped());
}

TEST_CASE("ShellComponentBootstrap: cropped profile (spatial_focus & minimal_foundation)",
          "[components][shell][phase6]") {
  ShellComponentBootstrap bootstrap;

  SECTION("spatial_focus profile disables classification and extension") {
    ShellBootstrapOptions opts;
    opts.profileName = QStringLiteral("spatial_focus");
    opts.headlessOnly = false;

    const auto report = bootstrap.bootstrap(opts);
    REQUIRE(report.ok);
    REQUIRE(report.activeProfile == QStringLiteral("spatial_focus"));
    REQUIRE(report.activeDomains.contains(QStringLiteral("foundation")));
    REQUIRE(report.activeDomains.contains(QStringLiteral("spatial_analysis")));
    REQUIRE_FALSE(report.activeDomains.contains(QStringLiteral("classification")));

    bool sawRuntimeDisabled = false;
    for (const auto &rec : report.uiRecords) {
      if (!rec.assembled && rec.skipReason == AssemblySkipReason::FeatureDisabledAtRuntime) {
        sawRuntimeDisabled = true;
      }
    }
    REQUIRE(sawRuntimeDisabled);
    bootstrap.shutdown();
  }

  SECTION("minimal_foundation profile activates only foundation") {
    ShellBootstrapOptions opts;
    opts.profileName = QStringLiteral("minimal_foundation");
    opts.headlessOnly = true;

    const auto report = bootstrap.bootstrap(opts);
    REQUIRE(report.ok);
    REQUIRE(report.activeDomains == QStringList{QStringLiteral("foundation")});
    REQUIRE(report.runtimeComponentCount() >= 1);
    bootstrap.shutdown();
  }

  SECTION("unknown profile fails cleanly without activating components") {
    ShellBootstrapOptions opts;
    opts.profileName = QStringLiteral("nonexistent_profile_xyz");

    const auto report = bootstrap.bootstrap(opts);
    REQUIRE_FALSE(report.ok);
    REQUIRE_FALSE(report.errors.isEmpty());
    REQUIRE_FALSE(bootstrap.isBootstrapped());
    REQUIRE(bootstrap.componentManager().activeLoadOrder().empty());
  }
}

TEST_CASE("ShellComponentBootstrap: UI mount failure rolls back runtime ComponentManager",
          "[components][shell][phase6]") {
  ShellComponentBootstrap bootstrap;
  RecordingUiSink sink;
  // Inject failure on a known downstream UI descriptor.
  sink.failOnId = QStringLiteral("workbench.display.map_canvas");

  ShellBootstrapOptions opts;
  opts.headlessOnly = false;

  const auto report = bootstrap.bootstrap(opts, &sink);
  REQUIRE_FALSE(report.ok);
  REQUIRE_FALSE(report.errors.isEmpty());
  REQUIRE_FALSE(bootstrap.isBootstrapped());
  // Both UI mounts and runtime ComponentManager must have been rolled back.
  REQUIRE(bootstrap.componentManager().activeLoadOrder().empty());
  REQUIRE(bootstrap.uiHost().assembledIds().isEmpty());
}
