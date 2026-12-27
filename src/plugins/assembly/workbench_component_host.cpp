#include "plugins/assembly/workbench_component_host.h"

#include <QSet>
#include <algorithm>

namespace sicnu::assembly {

QString toString(UiExtensionSlot slot) {
  switch (slot) {
  case UiExtensionSlot::MenuAction:
    return QStringLiteral("menu_action");
  case UiExtensionSlot::ToolbarAction:
    return QStringLiteral("toolbar_action");
  case UiExtensionSlot::DockPanel:
    return QStringLiteral("dock_panel");
  case UiExtensionSlot::WorkbenchPage:
    return QStringLiteral("workbench_page");
  case UiExtensionSlot::LayerContextAction:
    return QStringLiteral("layer_context_action");
  case UiExtensionSlot::ProcessingProvider:
    return QStringLiteral("processing_provider");
  case UiExtensionSlot::StatusWidget:
    return QStringLiteral("status_widget");
  }
  return QStringLiteral("workbench_page");
}

QString toString(AssemblySkipReason reason) {
  switch (reason) {
  case AssemblySkipReason::None:
    return QStringLiteral("none");
  case AssemblySkipReason::FeatureCompiledOut:
    return QStringLiteral("feature_compiled_out");
  case AssemblySkipReason::FeatureDisabledAtRuntime:
    return QStringLiteral("feature_disabled_at_runtime");
  case AssemblySkipReason::HeadlessModeIncompatible:
    return QStringLiteral("headless_mode_incompatible");
  case AssemblySkipReason::MissingDependency:
    return QStringLiteral("missing_dependency");
  case AssemblySkipReason::DependencySkipped:
    return QStringLiteral("dependency_skipped");
  }
  return QStringLiteral("none");
}

int AssemblyReport::skippedCount() const noexcept {
  int count = 0;
  for (const auto &r : records) {
    if (!r.assembled && r.skipReason != AssemblySkipReason::None) {
      ++count;
    }
  }
  return count;
}

UiComponentHost::UiComponentHost(DomainFeatureRegistry features)
    : m_features(std::move(features)) {}

bool UiComponentHost::registerComponent(UiComponentDescriptor descriptor, QString *errorOut) {
  if (descriptor.id.trimmed().isEmpty()) {
    if (errorOut)
      *errorOut = QStringLiteral("UiComponentDescriptor id must be non-empty");
    return false;
  }
  if (m_descriptors.contains(descriptor.id)) {
    if (errorOut) {
      *errorOut = QStringLiteral("Duplicate UI component id '%1'").arg(descriptor.id);
    }
    return false;
  }
  if (descriptor.dependencies.contains(descriptor.id)) {
    if (errorOut) {
      *errorOut = QStringLiteral("UI component '%1' cannot depend on itself").arg(descriptor.id);
    }
    return false;
  }
  m_descriptors.insert(descriptor.id, std::move(descriptor));
  return true;
}

bool UiComponentHost::hasComponent(const QString &id) const {
  return m_descriptors.contains(id);
}

QVector<UiComponentDescriptor> UiComponentHost::allComponents() const {
  QVector<UiComponentDescriptor> out;
  out.reserve(m_descriptors.size());
  for (auto it = m_descriptors.cbegin(); it != m_descriptors.cend(); ++it) {
    out.push_back(it.value());
  }
  return out;
}

QVector<UiComponentDescriptor> UiComponentHost::componentsForDomain(FunctionalDomain domain) const {
  QVector<UiComponentDescriptor> out;
  for (auto it = m_descriptors.cbegin(); it != m_descriptors.cend(); ++it) {
    if (it.value().domain == domain) {
      out.push_back(it.value());
    }
  }
  return out;
}

AssemblyReport UiComponentHost::assemble(IUiAssemblySink &sink, bool headlessMode) {
  AssemblyReport report;

  if (!m_assembledIds.isEmpty()) {
    report.ok = false;
    report.errors << QStringLiteral("UiComponentHost is already assembled; call teardown() first");
    return report;
  }

  QStringList featureErrors;
  if (!m_features.validateDependencies(&featureErrors)) {
    report.ok = false;
    report.errors = featureErrors;
    return report;
  }

  // Pass 1: Evaluate feature-flag & headless eligibility per component.
  QMap<QString, AssemblyRecord> skipMap;
  QSet<QString> eligible;

  for (auto it = m_descriptors.cbegin(); it != m_descriptors.cend(); ++it) {
    const auto &desc = it.value();
    QVector<FunctionalDomain> domainsToCheck;
    domainsToCheck.push_back(desc.domain);
    for (auto req : desc.requiredDomains) {
      if (!domainsToCheck.contains(req)) {
        domainsToCheck.push_back(req);
      }
    }

    AssemblySkipReason reason = AssemblySkipReason::None;
    QString detail;
    for (auto d : domainsToCheck) {
      if (!m_features.isCompiledIn(d)) {
        reason = AssemblySkipReason::FeatureCompiledOut;
        detail = QStringLiteral("%1 compiled OFF").arg(cmakeFlagName(d));
        break;
      }
      if (!m_features.isRuntimeEnabled(d)) {
        reason = AssemblySkipReason::FeatureDisabledAtRuntime;
        detail = QStringLiteral("domain '%1' disabled by profile '%2'")
                     .arg(toString(d), m_features.activeProfile());
        break;
      }
    }

    if (reason == AssemblySkipReason::None && headlessMode && !desc.headlessCompatible) {
      reason = AssemblySkipReason::HeadlessModeIncompatible;
      detail = QStringLiteral("slot '%1' requires GUI").arg(toString(desc.slot));
    }

    if (reason != AssemblySkipReason::None) {
      skipMap.insert(desc.id, AssemblyRecord{desc.id, desc.domain, false, reason, detail});
    } else {
      eligible.insert(desc.id);
    }
  }

  // Pass 2: Propagate missing/skipped dependencies to a fixed point.
  bool changed = true;
  while (changed) {
    changed = false;
    QStringList toRemove;
    for (const QString &id : eligible) {
      const auto &desc = m_descriptors[id];
      for (const QString &dep : desc.dependencies) {
        if (!m_descriptors.contains(dep)) {
          skipMap.insert(id, AssemblyRecord{
                                 id, desc.domain, false, AssemblySkipReason::MissingDependency,
                                 QStringLiteral("unknown dependency '%1'").arg(dep)});
          toRemove << id;
          changed = true;
          break;
        }
        if (skipMap.contains(dep)) {
          skipMap.insert(id, AssemblyRecord{
                                 id, desc.domain, false, AssemblySkipReason::DependencySkipped,
                                 QStringLiteral("dependency '%1' skipped").arg(dep)});
          toRemove << id;
          changed = true;
          break;
        }
      }
    }
    for (const QString &id : toRemove) {
      eligible.remove(id);
    }
  }

  // Pass 3: Deterministic Kahn topological sort ordered by (priority, id).
  QMap<QString, int> inDegree;
  QMap<QString, QStringList> dependents;
  for (const QString &id : eligible) {
    inDegree.insert(id, 0);
  }
  for (const QString &id : eligible) {
    for (const QString &dep : m_descriptors[id].dependencies) {
      dependents[dep].append(id);
      inDegree[id] += 1;
    }
  }

  QStringList ready;
  for (auto it = inDegree.cbegin(); it != inDegree.cend(); ++it) {
    if (it.value() == 0) {
      ready.append(it.key());
    }
  }

  auto sortReady = [&](QStringList &list) {
    std::sort(list.begin(), list.end(), [&](const QString &a, const QString &b) {
      const int pa = m_descriptors[a].priority;
      const int pb = m_descriptors[b].priority;
      if (pa != pb)
        return pa < pb;
      return a < b;
    });
  };
  sortReady(ready);

  QStringList order;
  while (!ready.isEmpty()) {
    const QString cur = ready.takeFirst();
    order.append(cur);
    for (const QString &next : dependents.value(cur)) {
      inDegree[next] -= 1;
      if (inDegree[next] == 0) {
        ready.append(next);
      }
    }
    sortReady(ready);
  }

  if (order.size() != eligible.size()) {
    QStringList cycleNodes;
    for (auto it = inDegree.cbegin(); it != inDegree.cend(); ++it) {
      if (it.value() > 0) {
        cycleNodes.append(it.key());
      }
    }
    report.ok = false;
    report.errors << QStringLiteral("Dependency cycle detected among UI components: %1")
                         .arg(cycleNodes.join(QStringLiteral(", ")));
    return report;
  }

  // Pass 4: Mount in topological order with rollback on failure.
  QStringList mounted;
  for (const QString &id : order) {
    const auto &desc = m_descriptors[id];
    QString mountErr;
    if (!sink.mountComponent(desc, &mountErr)) {
      for (int i = mounted.size() - 1; i >= 0; --i) {
        sink.unmountComponent(mounted[i]);
      }
      report.ok = false;
      report.errors << QStringLiteral("Failed to mount '%1': %2")
                           .arg(id, mountErr.isEmpty() ? QStringLiteral("unknown error") : mountErr);
      return report;
    }
    mounted.append(id);
  }

  m_assembledIds = mounted;
  report.assembledOrder = mounted;

  for (const QString &id : mounted) {
    const auto &desc = m_descriptors[id];
    report.records.push_back(
        AssemblyRecord{id, desc.domain, true, AssemblySkipReason::None, QStringLiteral("mounted")});
  }
  for (auto it = skipMap.cbegin(); it != skipMap.cend(); ++it) {
    report.records.push_back(it.value());
  }
  return report;
}

QStringList UiComponentHost::teardown(IUiAssemblySink &sink) {
  QStringList unmounted;
  for (int i = m_assembledIds.size() - 1; i >= 0; --i) {
    const QString id = m_assembledIds[i];
    sink.unmountComponent(id);
    unmounted.append(id);
  }
  m_assembledIds.clear();
  return unmounted;
}

void registerBuiltinWorkbenchDescriptors(UiComponentHost &host) {
  const QVector<UiComponentDescriptor> builtins = {
      {QStringLiteral("workbench.foundation.shell_core"),
       QStringLiteral("Foundation Shell & Settings"),
       FunctionalDomain::Foundation,
       UiExtensionSlot::StatusWidget,
       {},
       {},
       10,
       true,
       QStringLiteral("sicnu_platform")},
      {QStringLiteral("workbench.display.map_canvas"),
       QStringLiteral("Map Canvas & Rendering Surface"),
       FunctionalDomain::Display,
       UiExtensionSlot::WorkbenchPage,
       {QStringLiteral("workbench.foundation.shell_core")},
       {},
       20,
       false,
       QStringLiteral("qgis_gui")},
      {QStringLiteral("workbench.display.layer_tree"),
       QStringLiteral("Layer Tree Dock"),
       FunctionalDomain::Display,
       UiExtensionSlot::DockPanel,
       {QStringLiteral("workbench.display.map_canvas")},
       {},
       25,
       false,
       QStringLiteral("layer_tree_plugin")},
      {QStringLiteral("workbench.raster.band_manager"),
       QStringLiteral("Raster Band & Histogram Manager"),
       FunctionalDomain::RasterBase,
       UiExtensionSlot::DockPanel,
       {QStringLiteral("workbench.foundation.shell_core")},
       {},
       30,
       false,
       QStringLiteral("rs_data_raster_providers")},
      {QStringLiteral("workbench.vector.attribute_table"),
       QStringLiteral("Vector Attribute & Remote Map Tools"),
       FunctionalDomain::VectorBase,
       UiExtensionSlot::DockPanel,
       {QStringLiteral("workbench.foundation.shell_core")},
       {},
       35,
       false,
       QStringLiteral("rs_data_vector_remote_providers")},
      {QStringLiteral("workbench.preprocess.georeferencer"),
       QStringLiteral("Georeferencer & Radiometric Calibration"),
       FunctionalDomain::Preprocess,
       UiExtensionSlot::WorkbenchPage,
       {QStringLiteral("workbench.raster.band_manager")},
       {FunctionalDomain::RasterBase},
       40,
       false,
       QStringLiteral("rs_analysis_georef")},
      {QStringLiteral("workbench.classification.supervised"),
       QStringLiteral("Supervised & Unsupervised Classification"),
       FunctionalDomain::Classification,
       UiExtensionSlot::WorkbenchPage,
       {QStringLiteral("workbench.raster.band_manager")},
       {FunctionalDomain::RasterBase},
       50,
       false,
       QStringLiteral("rs_analysis_classification")},
      {QStringLiteral("workbench.classification.obia"),
       QStringLiteral("OBIA Segmentation Workbench"),
       FunctionalDomain::Classification,
       UiExtensionSlot::WorkbenchPage,
       {QStringLiteral("workbench.classification.supervised")},
       {FunctionalDomain::RasterBase},
       55,
       false,
       QStringLiteral("rs_analysis_segmentation")},
      {QStringLiteral("workbench.spatial.processing_provider"),
       QStringLiteral("Spatial Analysis & Processing Provider"),
       FunctionalDomain::SpatialAnalysis,
       UiExtensionSlot::ProcessingProvider,
       {QStringLiteral("workbench.foundation.shell_core")},
       {},
       60,
       true,
       QStringLiteral("processing_plugin")},
      {QStringLiteral("workbench.spatial.suitability_workflow"),
       QStringLiteral("Suitability Assessor & Workflow IR2"),
       FunctionalDomain::SpatialAnalysis,
       UiExtensionSlot::ProcessingProvider,
       {QStringLiteral("workbench.spatial.processing_provider")},
       {},
       65,
       true,
       QStringLiteral("sicnu_suitability")},
      {QStringLiteral("workbench.extension.plugin_host"),
       QStringLiteral("Plugin Runtime & Schema UI Host"),
       FunctionalDomain::Extension,
       UiExtensionSlot::ProcessingProvider,
       {QStringLiteral("workbench.foundation.shell_core")},
       {},
       70,
       true,
       QStringLiteral("sicnu_plugins_framework_core")},
      {QStringLiteral("workbench.extension.agent_studio"),
       QStringLiteral("AI Agent & Experiment Studio Dock"),
       FunctionalDomain::Extension,
       UiExtensionSlot::DockPanel,
       {QStringLiteral("workbench.extension.plugin_host")},
       {},
       80,
       false,
       QStringLiteral("sicnu_experiment_studio")},
  };

  for (const auto &desc : builtins) {
    host.registerComponent(desc);
  }
}

} // namespace sicnu::assembly
