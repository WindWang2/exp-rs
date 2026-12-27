#pragma once

#include "plugins/assembly/domain_feature_flags.h"
#include "plugins/assembly/workbench_component_host.h"
#include "runtime/components/component_manager.h"

#include <QString>
#include <QStringList>
#include <QVector>

#include <set>
#include <string>
#include <vector>

namespace sicnu::app {

/// Configuration controlling how the main shell bootstraps its in-process
/// functional-domain components and UI workbench extensions.
struct ShellBootstrapOptions {
  /// Optional named domain profile (e.g., "full", "headless_science",
  /// "spatial_focus", "minimal_foundation"). Empty uses EXP_RS_ENABLE_* flags.
  QString profileName;
  /// When true, skips UI-only components in both ComponentManager and UiComponentHost.
  bool headlessOnly = false;
  /// When true, includes optional runtime components in ComponentManager.
  bool includeOptional = true;
  /// Optional runtime domain disables applied on top of compile flags / profile.
  QVector<sicnu::assembly::FunctionalDomain> disabledDomains;
  /// Explicit runtime component IDs to force-enable or force-disable.
  std::set<std::string> explicitEnable;
  std::set<std::string> explicitDisable;
};

/// Inventory entry for one functional domain after bootstrap.
struct ActiveDomainInventoryEntry {
  sicnu::assembly::FunctionalDomain domain = sicnu::assembly::FunctionalDomain::Foundation;
  QString domainId;
  QString flagName;
  bool compiledIn = false;
  bool runtimeEnabled = false;
  QStringList activeRuntimeComponents;
  QStringList assembledUiComponents;
};

/// Diagnostic report produced by ShellComponentBootstrap::bootstrap().
struct ShellBootstrapReport {
  bool ok = false;
  QString activeProfile;
  bool headlessOnly = false;
  QStringList activeDomains;
  QStringList runtimeLoadOrder;
  QStringList assembledUiOrder;
  QVector<sicnu::assembly::AssemblyRecord> uiRecords;
  QStringList errors;

  int runtimeComponentCount() const noexcept { return runtimeLoadOrder.size(); }
  int assembledUiCount() const noexcept { return assembledUiOrder.size(); }
  int skippedUiCount() const noexcept;
  QString toJsonSummary() const;
};

/// Modular shell componentization bridge uniting:
///   1. sicnu::assembly::DomainFeatureRegistry (EXP_RS_ENABLE_* + runtime profiles)
///   2. sicnu::components::ComponentManager    (in-process 8-domain runtime components)
///   3. sicnu::assembly::UiComponentHost       (deterministic UI extension assembly)
///
/// Deliberately depends ONLY on sicnu_runtime + sicnu_domain_assembly + Qt6::Core
/// (zero qgis_core / qgis_gui / Qt6::Widgets dependency) so it compiles and tests
/// in seconds while remaining directly linkable into sicnu_geo_rs_shell.
class ShellComponentBootstrap {
public:
  ShellComponentBootstrap();
  ~ShellComponentBootstrap();

  ShellComponentBootstrap(const ShellComponentBootstrap &) = delete;
  ShellComponentBootstrap &operator=(const ShellComponentBootstrap &) = delete;

  /// Run two-phase runtime component startup + feature-flagged UI assembly.
  /// If uiSink is null, an internal recording sink is used (headless-safe).
  /// Any failure rolls back both UI mounts and runtime components cleanly.
  ShellBootstrapReport bootstrap(
      const ShellBootstrapOptions &options = {},
      sicnu::assembly::IUiAssemblySink *uiSink = nullptr);

  /// Deterministic reverse-order shutdown:
  ///   1. Unmount UI workbench components in reverse assembly order.
  ///   2. Shut down runtime components in reverse topological load order.
  /// Returns the unmounted UI component IDs in teardown order.
  QStringList shutdown();

  bool isBootstrapped() const noexcept { return m_bootstrapped; }

  /// Query the per-domain inventory of active runtime + UI components.
  QVector<ActiveDomainInventoryEntry> activeDomainInventory() const;

  const sicnu::components::ComponentManager &componentManager() const noexcept {
    return m_componentManager;
  }
  sicnu::components::ComponentManager &componentManager() noexcept {
    return m_componentManager;
  }

  const sicnu::assembly::UiComponentHost &uiHost() const noexcept { return m_uiHost; }
  const sicnu::assembly::DomainFeatureRegistry &featureRegistry() const noexcept {
    return m_uiHost.featureRegistry();
  }

  static sicnu::components::FunctionalDomain toRuntimeDomain(
      sicnu::assembly::FunctionalDomain domain) noexcept;
  static sicnu::assembly::FunctionalDomain toAssemblyDomain(
      sicnu::components::FunctionalDomain domain) noexcept;

private:
  class HeadlessRecordingSink final : public sicnu::assembly::IUiAssemblySink {
  public:
    bool mountComponent(
        const sicnu::assembly::UiComponentDescriptor &descriptor,
        QString * /*errorOut*/) override;
    void unmountComponent(const QString &componentId) override;
    const QStringList &mountedIds() const noexcept { return m_mounted; }
    void clear() { m_mounted.clear(); }

  private:
    QStringList m_mounted;
  };

  sicnu::components::ComponentManager m_componentManager;
  sicnu::assembly::UiComponentHost m_uiHost;
  HeadlessRecordingSink m_defaultSink;
  sicnu::assembly::IUiAssemblySink *m_activeSink = nullptr;
  bool m_runtimeRegistered = false;
  bool m_uiRegistered = false;
  bool m_bootstrapped = false;
};

} // namespace sicnu::app
