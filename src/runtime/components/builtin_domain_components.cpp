#include "runtime/components/builtin_domain_components.h"

#include <utility>

namespace sicnu::components {

DomainCapabilityComponent::DomainCapabilityComponent(
    ComponentManifest manifest,
    std::string serviceId,
    DomainCapabilityService capability)
    : ComponentBase(std::move(manifest)),
      serviceId_(std::move(serviceId)),
      capability_(std::move(capability)) {}

ComponentStatus DomainCapabilityComponent::registerServices(ServiceRegistry& registry) {
  auto svc = std::make_shared<DomainCapabilityService>(capability_);
  if (!registry.registerService<DomainCapabilityService>(serviceId_, std::move(svc))) {
    return ComponentStatus::failure(
        "Failed to register capability service '" + serviceId_ + "' (duplicate or invalid id)");
  }
  return ComponentStatus::success();
}

ComponentStatus DomainCapabilityComponent::initialize(ServiceRegistry& registry) {
  for (const auto& req : manifest().requiredServices) {
    if (!registry.hasId(req)) {
      return ComponentStatus::failure("Required service not found during init: '" + req + "'");
    }
  }
  active_ = true;
  return ComponentStatus::success();
}

void DomainCapabilityComponent::shutdown() {
  active_ = false;
}

namespace {

std::unique_ptr<IComponent> makeDomainComp(
    std::string id,
    std::string displayName,
    FunctionalDomain domain,
    ComponentKind kind,
    std::vector<std::string> deps,
    std::string serviceId,
    std::vector<std::string> requiredServices,
    std::vector<std::string> cmakeModules,
    std::vector<std::string> capabilities,
    std::vector<std::string> extensionPoints,
    bool optional = false) {
  ComponentManifest m;
  m.id = id;
  m.displayName = std::move(displayName);
  m.version = "1.0.0";
  m.domain = domain;
  m.kind = kind;
  m.dependencies = std::move(deps);
  m.providedServices = {serviceId};
  m.requiredServices = std::move(requiredServices);
  m.optional = optional;
  m.enabledByDefault = true;

  DomainCapabilityService cap;
  cap.componentId = std::move(id);
  cap.domain = domain;
  cap.kind = kind;
  cap.cmakeModules = std::move(cmakeModules);
  cap.capabilities = std::move(capabilities);
  cap.extensionPoints = std::move(extensionPoints);

  return std::make_unique<DomainCapabilityComponent>(
      std::move(m), std::move(serviceId), std::move(cap));
}

} // namespace

std::vector<std::unique_ptr<IComponent>> createBuiltinDomainComponents() {
  std::vector<std::unique_ptr<IComponent>> comps;

  // 1. Foundation (L0/L1 Qt-free base)
  comps.push_back(makeDomainComp(
      "foundation.core",
      "Foundation Runtime & Platform",
      FunctionalDomain::Foundation,
      ComponentKind::HeadlessEngine,
      {},
      "service.domain.foundation",
      {},
      {"platform", "runtime", "geospatial", "data", "contracts", "sdk"},
      {"durable_sidecar", "chunk_pipeline", "execution_telemetry", "fault_registry", "service_registry"},
      {"ServiceRegistry", "DataProviderRegistry"}));

  // 2. Raster Base (headless raster I/O, tiling, band math)
  comps.push_back(makeDomainComp(
      "raster.engine",
      "Raster Base Engine",
      FunctionalDomain::RasterBase,
      ComponentKind::HeadlessEngine,
      {"foundation.core"},
      "service.domain.raster_base",
      {"service.domain.foundation"},
      {"data", "dataset", "operators_core", "processing", "operators"},
      {"gdal_raster_io", "tile_pipeline", "band_math", "statistics", "mosaic_clip"},
      {"RSOperatorRegistry", "DataProviderRegistry"}));

  // 3. Vector Base (headless vector geometry, CRS, topology)
  comps.push_back(makeDomainComp(
      "vector.engine",
      "Vector Base Engine",
      FunctionalDomain::VectorBase,
      ComponentKind::HeadlessEngine,
      {"foundation.core"},
      "service.domain.vector_base",
      {"service.domain.foundation"},
      {"qgis_core", "geospatial", "analysis", "processing"},
      {"vector_geometry", "crs_transform", "spatial_index", "attribute_query", "topology"},
      {"DataProviderRegistry"}));

  // 4. RS Preprocessing (headless engine)
  comps.push_back(makeDomainComp(
      "preprocess.engine",
      "RS Preprocessing Engine",
      FunctionalDomain::Preprocess,
      ComponentKind::HeadlessEngine,
      {"raster.engine"},
      "service.domain.preprocess",
      {"service.domain.raster_base"},
      {"processing", "operators"},
      {"radiometric_calibration", "atmospheric_correction", "image_fusion", "orthorectification", "registration"},
      {"RSOperatorRegistry"}));

  // 5. Classification (headless engine: supervised/unsupervised/OBIA/ML)
  comps.push_back(makeDomainComp(
      "classification.engine",
      "Classification & OBIA Engine",
      FunctionalDomain::Classification,
      ComponentKind::HeadlessEngine,
      {"raster.engine", "vector.engine", "preprocess.engine"},
      "service.domain.classification",
      {"service.domain.raster_base", "service.domain.vector_base", "service.domain.preprocess"},
      {"processing", "operators"},
      {"supervised_classification", "unsupervised_clustering", "obia_segmentation", "accuracy_assessment"},
      {"RSOperatorRegistry"}));

  // 6. Spatial Analysis (headless engine: terrain, suitability, temporal)
  comps.push_back(makeDomainComp(
      "spatial_analysis.engine",
      "Spatial Analysis Engine",
      FunctionalDomain::SpatialAnalysis,
      ComponentKind::HeadlessEngine,
      {"raster.engine", "vector.engine"},
      "service.domain.spatial_analysis",
      {"service.domain.raster_base", "service.domain.vector_base"},
      {"analysis", "suitability", "processing", "operators"},
      {"terrain_analysis", "hydrology", "suitability_modeling", "temporal_change_detection", "zonal_stats"},
      {"RSOperatorRegistry"}));

  // 7. Display & Rendering (minimal Qt/QGIS shell)
  comps.push_back(makeDomainComp(
      "display.shell",
      "Display & Map Canvas Shell",
      FunctionalDomain::Display,
      ComponentKind::UiPlugin,
      {"foundation.core", "raster.engine", "vector.engine"},
      "service.domain.display",
      {"service.domain.foundation", "service.domain.raster_base", "service.domain.vector_base"},
      {"qgis_core", "qgis_gui", "display", "session", "ui"},
      {"map_canvas", "layer_tree", "symbology_renderer", "workbench_host", "command_registry"},
      {"IWorkbench", "CommandRegistry", "UiShellSink"}));

  // Domain UI plugins (attached to display shell, excluded in headless mode)
  comps.push_back(makeDomainComp(
      "preprocess.ui",
      "RS Preprocessing UI Plugin",
      FunctionalDomain::Preprocess,
      ComponentKind::UiPlugin,
      {"preprocess.engine", "display.shell"},
      "service.ui.preprocess",
      {"service.domain.preprocess", "service.domain.display"},
      {"app_georef"},
      {"georeferencer_ui", "preprocess_dialogs"},
      {"IWorkbench", "CommandRegistry"}));

  comps.push_back(makeDomainComp(
      "classification.ui",
      "Classification & OBIA UI Plugin",
      FunctionalDomain::Classification,
      ComponentKind::UiPlugin,
      {"classification.engine", "display.shell"},
      "service.ui.classification",
      {"service.domain.classification", "service.domain.display"},
      {"app_classify", "app_obia"},
      {"roi_sampling_panel", "classification_wizard", "obia_inspector"},
      {"IWorkbench", "CommandRegistry"}));

  // 8. Optional Extensions (PluginV1 bridge + Agent workbench)
  comps.push_back(makeDomainComp(
      "extension.plugins_bridge",
      "External PluginV1 Runtime Bridge",
      FunctionalDomain::Extension,
      ComponentKind::Bridge,
      {"foundation.core"},
      "service.bridge.plugins",
      {"service.domain.foundation"},
      {"plugins", "sdk"},
      {"plugin_v1_host", "contribution_sink_adapter"},
      {"PluginRuntimeHost", "ServiceRegistry"},
      /*optional=*/true));

  comps.push_back(makeDomainComp(
      "extension.agent_workbench",
      "AI Agent & Experiment Workbench",
      FunctionalDomain::Extension,
      ComponentKind::UiPlugin,
      {"display.shell", "extension.plugins_bridge"},
      "service.domain.extension.agent",
      {"service.domain.display", "service.bridge.plugins"},
      {"agent", "experiment", "experiment_studio", "study", "teaching", "app_agent_ops"},
      {"agent_dock", "mcp_tools", "experiment_studio", "teaching_labs"},
      {"IWorkbench", "CommandRegistry", "UiShellSink"},
      /*optional=*/true));

  return comps;
}

ComponentStatus registerBuiltinDomainComponents(ComponentManager& manager) {
  for (auto& comp : createBuiltinDomainComponents()) {
    const ComponentStatus st = manager.registerComponent(std::move(comp));
    if (!st.ok) {
      return st;
    }
  }
  return ComponentStatus::success();
}

} // namespace sicnu::components
