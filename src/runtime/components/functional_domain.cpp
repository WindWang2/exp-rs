#include "runtime/components/functional_domain.h"

#include <algorithm>
#include <cctype>
#include <string>

namespace sicnu::components {

namespace {
std::string normalizeToken(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (unsigned char ch : text) {
    if (ch == '-' || ch == ' ') {
      out.push_back('_');
    } else {
      out.push_back(static_cast<char>(std::tolower(ch)));
    }
  }
  return out;
}
} // namespace

std::string_view toString(FunctionalDomain domain) noexcept {
  switch (domain) {
    case FunctionalDomain::Foundation:
      return "foundation";
    case FunctionalDomain::Display:
      return "display";
    case FunctionalDomain::RasterBase:
      return "raster_base";
    case FunctionalDomain::VectorBase:
      return "vector_base";
    case FunctionalDomain::Preprocess:
      return "preprocess";
    case FunctionalDomain::Classification:
      return "classification";
    case FunctionalDomain::SpatialAnalysis:
      return "spatial_analysis";
    case FunctionalDomain::Extension:
      return "extension";
  }
  return "unknown";
}

std::string_view displayName(FunctionalDomain domain) noexcept {
  switch (domain) {
    case FunctionalDomain::Foundation:
      return "Foundation";
    case FunctionalDomain::Display:
      return "Display & Rendering";
    case FunctionalDomain::RasterBase:
      return "Raster Base";
    case FunctionalDomain::VectorBase:
      return "Vector Base";
    case FunctionalDomain::Preprocess:
      return "RS Preprocessing";
    case FunctionalDomain::Classification:
      return "Classification";
    case FunctionalDomain::SpatialAnalysis:
      return "Spatial Analysis";
    case FunctionalDomain::Extension:
      return "Optional Extensions";
  }
  return "Unknown";
}

std::optional<FunctionalDomain> parseFunctionalDomain(std::string_view text) noexcept {
  const std::string norm = normalizeToken(text);
  if (norm == "foundation" || norm == "base") return FunctionalDomain::Foundation;
  if (norm == "display" || norm == "rendering") return FunctionalDomain::Display;
  if (norm == "raster_base" || norm == "rasterbase" || norm == "raster") return FunctionalDomain::RasterBase;
  if (norm == "vector_base" || norm == "vectorbase" || norm == "vector") return FunctionalDomain::VectorBase;
  if (norm == "preprocess" || norm == "preprocessing") return FunctionalDomain::Preprocess;
  if (norm == "classification" || norm == "classify") return FunctionalDomain::Classification;
  if (norm == "spatial_analysis" || norm == "spatialanalysis" || norm == "spatial") return FunctionalDomain::SpatialAnalysis;
  if (norm == "extension" || norm == "extensions") return FunctionalDomain::Extension;
  return std::nullopt;
}

std::string_view toString(ComponentKind kind) noexcept {
  switch (kind) {
    case ComponentKind::HeadlessEngine:
      return "headless_engine";
    case ComponentKind::UiPlugin:
      return "ui_plugin";
    case ComponentKind::Bridge:
      return "bridge";
  }
  return "unknown";
}

std::optional<ComponentKind> parseComponentKind(std::string_view text) noexcept {
  const std::string norm = normalizeToken(text);
  if (norm == "headless_engine" || norm == "headlessengine" || norm == "headless") {
    return ComponentKind::HeadlessEngine;
  }
  if (norm == "ui_plugin" || norm == "uiplugin" || norm == "ui") {
    return ComponentKind::UiPlugin;
  }
  if (norm == "bridge") {
    return ComponentKind::Bridge;
  }
  return std::nullopt;
}

} // namespace sicnu::components
