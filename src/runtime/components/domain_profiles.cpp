#include "runtime/components/domain_profiles.h"

namespace sicnu::components {

ComponentProfile headlessFoundation() {
  ComponentProfile p;
  p.name = "headless-foundation";
  p.description = "Qt-free foundation runtime, platform, data, and core contracts only";
  p.selection.domains = {FunctionalDomain::Foundation};
  p.selection.headlessOnly = true;
  p.selection.includeOptional = false;
  return p;
}

ComponentProfile rasterBaseDebug() {
  ComponentProfile p;
  p.name = "debug-raster-base";
  p.description = "Headless raster I/O, tiling, band math, and core raster operators";
  p.selection.domains = {FunctionalDomain::Foundation, FunctionalDomain::RasterBase};
  p.selection.headlessOnly = true;
  p.selection.includeOptional = false;
  return p;
}

ComponentProfile vectorBaseDebug() {
  ComponentProfile p;
  p.name = "debug-vector-base";
  p.description = "Headless vector geometry, CRS, topology, and spatial indexing";
  p.selection.domains = {FunctionalDomain::Foundation, FunctionalDomain::VectorBase};
  p.selection.headlessOnly = true;
  p.selection.includeOptional = false;
  return p;
}

ComponentProfile preprocessDebug() {
  ComponentProfile p;
  p.name = "debug-preprocess";
  p.description = "Headless RS preprocessing (radiometric, atmospheric, fusion, registration)";
  p.selection.domains = {FunctionalDomain::Preprocess};
  p.selection.headlessOnly = true;
  p.selection.includeOptional = false;
  return p;
}

ComponentProfile classificationDebug() {
  ComponentProfile p;
  p.name = "debug-classification";
  p.description = "Headless classification (supervised/unsupervised, OBIA, ML runtime)";
  p.selection.domains = {FunctionalDomain::Classification};
  p.selection.headlessOnly = true;
  p.selection.includeOptional = false;
  return p;
}

ComponentProfile spatialAnalysisDebug() {
  ComponentProfile p;
  p.name = "debug-spatial-analysis";
  p.description = "Headless spatial analysis (terrain, suitability, temporal, hydrology)";
  p.selection.domains = {FunctionalDomain::SpatialAnalysis};
  p.selection.headlessOnly = true;
  p.selection.includeOptional = false;
  return p;
}

ComponentProfile minimalDisplayShell() {
  ComponentProfile p;
  p.name = "debug-display-shell";
  p.description = "Minimal Qt/QGIS display shell with raster/vector base, no heavy extensions";
  p.selection.domains = {
      FunctionalDomain::Foundation,
      FunctionalDomain::RasterBase,
      FunctionalDomain::VectorBase,
      FunctionalDomain::Display,
  };
  p.selection.headlessOnly = false;
  p.selection.includeOptional = false;
  return p;
}

ComponentProfile fullWorkstation() {
  ComponentProfile p;
  p.name = "full-workstation";
  p.description = "All eight functional domains including UI plugins and optional extensions";
  p.selection.domains.clear();
  p.selection.headlessOnly = false;
  p.selection.includeOptional = true;
  return p;
}

std::vector<ComponentProfile> allBuiltinProfiles() {
  return {
      headlessFoundation(),
      rasterBaseDebug(),
      vectorBaseDebug(),
      preprocessDebug(),
      classificationDebug(),
      spatialAnalysisDebug(),
      minimalDisplayShell(),
      fullWorkstation(),
  };
}

std::optional<ComponentProfile> findBuiltinProfile(std::string_view name) {
  for (const auto& profile : allBuiltinProfiles()) {
    if (profile.name == name) {
      return profile;
    }
  }
  return std::nullopt;
}

} // namespace sicnu::components
