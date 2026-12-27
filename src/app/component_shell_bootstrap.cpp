#include "app/component_shell_bootstrap.h"

#include "runtime/components/builtin_domain_components.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace sicnu::app {

int ShellBootstrapReport::skippedUiCount() const noexcept {
  int count = 0;
  for (const auto &rec : uiRecords) {
    if (!rec.assembled) {
      ++count;
    }
  }
  return count;
}

QString ShellBootstrapReport::toJsonSummary() const {
  QJsonObject root;
  root.insert(QStringLiteral("ok"), ok);
  root.insert(QStringLiteral("profile"), activeProfile);
  root.insert(QStringLiteral("headlessOnly"), headlessOnly);

  QJsonArray domainsArr;
  for (const auto &d : activeDomains) {
    domainsArr.append(d);
  }
  root.insert(QStringLiteral("activeDomains"), domainsArr);

  QJsonArray rtArr;
  for (const auto &id : runtimeLoadOrder) {
    rtArr.append(id);
  }
  root.insert(QStringLiteral("runtimeLoadOrder"), rtArr);

  QJsonArray uiArr;
  for (const auto &id : assembledUiOrder) {
    uiArr.append(id);
  }
  root.insert(QStringLiteral("assembledUiOrder"), uiArr);
  root.insert(QStringLiteral("skippedUiCount"), skippedUiCount());

  QJsonArray errArr;
  for (const auto &e : errors) {
    errArr.append(e);
  }
  root.insert(QStringLiteral("errors"), errArr);

  return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

bool ShellComponentBootstrap::HeadlessRecordingSink::mountComponent(
    const sicnu::assembly::UiComponentDescriptor &descriptor,
    QString * /*errorOut*/) {
  m_mounted.append(descriptor.id);
  return true;
}

void ShellComponentBootstrap::HeadlessRecordingSink::unmountComponent(
    const QString &componentId) {
  m_mounted.removeAll(componentId);
}

ShellComponentBootstrap::ShellComponentBootstrap()
    : m_uiHost(sicnu::assembly::DomainFeatureRegistry::fromCompileFlags()) {}

ShellComponentBootstrap::~ShellComponentBootstrap() {
  if (m_bootstrapped) {
    shutdown();
  }
}

sicnu::components::FunctionalDomain ShellComponentBootstrap::toRuntimeDomain(
    sicnu::assembly::FunctionalDomain domain) noexcept {
  using A = sicnu::assembly::FunctionalDomain;
  using R = sicnu::components::FunctionalDomain;
  switch (domain) {
  case A::Foundation:
    return R::Foundation;
  case A::Display:
    return R::Display;
  case A::RasterBase:
    return R::RasterBase;
  case A::VectorBase:
    return R::VectorBase;
  case A::Preprocess:
    return R::Preprocess;
  case A::Classification:
    return R::Classification;
  case A::SpatialAnalysis:
    return R::SpatialAnalysis;
  case A::Extension:
    return R::Extension;
  }
  return R::Foundation;
}

sicnu::assembly::FunctionalDomain ShellComponentBootstrap::toAssemblyDomain(
    sicnu::components::FunctionalDomain domain) noexcept {
  using A = sicnu::assembly::FunctionalDomain;
  using R = sicnu::components::FunctionalDomain;
  switch (domain) {
  case R::Foundation:
    return A::Foundation;
  case R::Display:
    return A::Display;
  case R::RasterBase:
    return A::RasterBase;
  case R::VectorBase:
    return A::VectorBase;
  case R::Preprocess:
    return A::Preprocess;
  case R::Classification:
    return A::Classification;
  case R::SpatialAnalysis:
    return A::SpatialAnalysis;
  case R::Extension:
    return A::Extension;
  }
  return A::Foundation;
}

ShellBootstrapReport ShellComponentBootstrap::bootstrap(
    const ShellBootstrapOptions &options,
    sicnu::assembly::IUiAssemblySink *uiSink) {
  if (m_bootstrapped) {
    shutdown();
  }

  ShellBootstrapReport report;
  report.headlessOnly = options.headlessOnly;

  // 1. Resolve DomainFeatureRegistry from compile flags or requested profile.
  sicnu::assembly::DomainFeatureRegistry features =
      sicnu::assembly::DomainFeatureRegistry::fromCompileFlags();
  if (!options.profileName.isEmpty()) {
    auto profileReg = sicnu::assembly::DomainFeatureRegistry::fromProfile(options.profileName);
    if (!profileReg.has_value()) {
      report.errors.append(
          QStringLiteral("Unknown domain profile: %1").arg(options.profileName));
      return report;
    }
    features = *profileReg;
  }

  for (auto disabledDomain : options.disabledDomains) {
    QString err;
    if (!features.setRuntimeEnabled(disabledDomain, false, &err)) {
      report.errors.append(err);
      return report;
    }
  }

  QStringList depErrors;
  if (!features.validateDependencies(&depErrors)) {
    report.errors.append(depErrors);
    return report;
  }

  report.activeProfile = features.activeProfile();
  m_uiHost.featureRegistry() = features;

  // 2. Register canonical builtin components once per ShellComponentBootstrap instance.
  if (!m_runtimeRegistered) {
    const auto regStatus =
        sicnu::components::registerBuiltinDomainComponents(m_componentManager);
    if (!regStatus.ok) {
      report.errors.append(QString::fromStdString(regStatus.message));
      return report;
    }
    m_runtimeRegistered = true;
  }
  if (!m_uiRegistered) {
    sicnu::assembly::registerBuiltinWorkbenchDescriptors(m_uiHost);
    m_uiRegistered = true;
  }

  // 3. Build ComponentSelection from active domains + headless/optional flags.
  sicnu::components::ComponentSelection selection;
  selection.headlessOnly = options.headlessOnly;
  selection.includeOptional = options.includeOptional;
  selection.explicitEnable = options.explicitEnable;
  selection.explicitDisable = options.explicitDisable;

  for (auto domain : sicnu::assembly::allFunctionalDomains()) {
    if (features.isEnabled(domain)) {
      selection.domains.insert(toRuntimeDomain(domain));
      report.activeDomains.append(sicnu::assembly::toString(domain));
    }
  }

  // 4. Phase A: Initialize in-process runtime components via ComponentManager.
  const auto initStatus = m_componentManager.initializeAll(selection);
  if (!initStatus.ok) {
    report.errors.append(QString::fromStdString(initStatus.message));
    return report;
  }

  for (const auto &id : m_componentManager.activeLoadOrder()) {
    report.runtimeLoadOrder.append(QString::fromStdString(id));
  }

  // 5. Phase B: Assemble UI / workbench components via UiComponentHost.
  m_defaultSink.clear();
  m_activeSink = uiSink ? uiSink : &m_defaultSink;

  const auto uiReport = m_uiHost.assemble(*m_activeSink, options.headlessOnly);
  report.uiRecords = uiReport.records;
  report.assembledUiOrder = uiReport.assembledOrder;

  if (!uiReport.ok) {
    // Roll back runtime components so partial startup never leaks state.
    m_componentManager.shutdownAll();
    m_activeSink = nullptr;
    report.runtimeLoadOrder.clear();
    report.errors.append(uiReport.errors);
    return report;
  }

  m_bootstrapped = true;
  report.ok = true;
  return report;
}

QStringList ShellComponentBootstrap::shutdown() {
  QStringList unmounted;
  if (m_activeSink != nullptr) {
    unmounted = m_uiHost.teardown(*m_activeSink);
    m_activeSink = nullptr;
  }
  m_defaultSink.clear();
  m_componentManager.shutdownAll();
  m_bootstrapped = false;
  return unmounted;
}

QVector<ActiveDomainInventoryEntry>
ShellComponentBootstrap::activeDomainInventory() const {
  QVector<ActiveDomainInventoryEntry> result;
  const auto &features = m_uiHost.featureRegistry();
  const auto diagnostics = m_componentManager.diagnostics();
  const auto &assembledUi = m_uiHost.assembledIds();

  for (auto domain : sicnu::assembly::allFunctionalDomains()) {
    ActiveDomainInventoryEntry entry;
    entry.domain = domain;
    entry.domainId = sicnu::assembly::toString(domain);
    entry.flagName = sicnu::assembly::cmakeFlagName(domain);
    entry.compiledIn = features.isCompiledIn(domain);
    entry.runtimeEnabled = features.isRuntimeEnabled(domain);

    const auto rtDomain = toRuntimeDomain(domain);
    for (const auto &diag : diagnostics) {
      if (diag.domain == rtDomain &&
          diag.state == sicnu::components::ComponentState::Initialized) {
        entry.activeRuntimeComponents.append(QString::fromStdString(diag.id));
      }
    }

    for (const auto &desc : m_uiHost.componentsForDomain(domain)) {
      if (assembledUi.contains(desc.id)) {
        entry.assembledUiComponents.append(desc.id);
      }
    }

    result.append(std::move(entry));
  }
  return result;
}

} // namespace sicnu::app
