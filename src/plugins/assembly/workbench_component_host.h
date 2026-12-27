#pragma once

#include "plugins/assembly/domain_feature_flags.h"

#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>

namespace sicnu::assembly {

/// Extension point slot in the application shell / workbench.
enum class UiExtensionSlot {
  MenuAction,
  ToolbarAction,
  DockPanel,
  WorkbenchPage,
  LayerContextAction,
  ProcessingProvider,
  StatusWidget,
};

QString toString(UiExtensionSlot slot);

/// Reason a registered component was skipped during assembly.
enum class AssemblySkipReason {
  None,
  FeatureCompiledOut,
  FeatureDisabledAtRuntime,
  HeadlessModeIncompatible,
  MissingDependency,
  DependencySkipped,
};

QString toString(AssemblySkipReason reason);

/// Declarative descriptor for one UI / workbench / domain component.
struct UiComponentDescriptor {
  QString id;
  QString title;
  FunctionalDomain domain = FunctionalDomain::Foundation;
  UiExtensionSlot slot = UiExtensionSlot::WorkbenchPage;
  QStringList dependencies;
  QVector<FunctionalDomain> requiredDomains;
  int priority = 100;
  bool headlessCompatible = false;
  QString ownerTarget;
};

/// Shell-side mounting contract (Qt6::Core-only mirror of UiShellSink so the
/// assembly planner stays 100% headless-testable without Qt6::Widgets).
class IUiAssemblySink {
public:
  virtual ~IUiAssemblySink() = default;

  virtual bool mountComponent(const UiComponentDescriptor &descriptor, QString *errorOut) = 0;
  virtual void unmountComponent(const QString &componentId) = 0;
};

struct AssemblyRecord {
  QString componentId;
  FunctionalDomain domain = FunctionalDomain::Foundation;
  bool assembled = false;
  AssemblySkipReason skipReason = AssemblySkipReason::None;
  QString detail;
};

struct AssemblyReport {
  bool ok = true;
  QStringList assembledOrder;
  QVector<AssemblyRecord> records;
  QStringList errors;

  int assembledCount() const noexcept { return assembledOrder.size(); }
  int skippedCount() const noexcept;
};

/// Feature-flag-aware, deterministic component assembler for the exp-rs shell.
///
/// Guarantees:
///   * Disabled / compiled-out functional domains are skipped with explicit
///     AssemblySkipReason diagnostics (never silently dropped).
///   * Eligible components are mounted in deterministic topological + priority
///     order (lower priority value mounts first; tie-broken by id).
///   * Dependency cycles are rejected before mounting any component.
///   * Any mount failure rolls back already-mounted components in reverse order.
///   * teardown() unmounts in strict reverse assembly order.
class UiComponentHost {
public:
  explicit UiComponentHost(DomainFeatureRegistry features = DomainFeatureRegistry::fromCompileFlags());

  bool registerComponent(UiComponentDescriptor descriptor, QString *errorOut = nullptr);
  bool hasComponent(const QString &id) const;
  QVector<UiComponentDescriptor> allComponents() const;
  QVector<UiComponentDescriptor> componentsForDomain(FunctionalDomain domain) const;

  AssemblyReport assemble(IUiAssemblySink &sink, bool headlessMode = false);
  QStringList teardown(IUiAssemblySink &sink);

  const QStringList &assembledIds() const noexcept { return m_assembledIds; }
  const DomainFeatureRegistry &featureRegistry() const noexcept { return m_features; }
  DomainFeatureRegistry &featureRegistry() noexcept { return m_features; }

private:
  DomainFeatureRegistry m_features;
  QMap<QString, UiComponentDescriptor> m_descriptors;
  QStringList m_assembledIds;
};

/// Register the canonical 8-domain built-in workbench descriptor catalog.
void registerBuiltinWorkbenchDescriptors(UiComponentHost &host);

} // namespace sicnu::assembly
