#pragma once

#include <array>
#include <optional>
#include <string_view>

namespace sicnu::components {

/// Eight primary functional domains of exp-rs (2D architecture: horizontal layers x vertical domains).
enum class FunctionalDomain {
  Foundation,
  Display,
  RasterBase,
  VectorBase,
  Preprocess,
  Classification,
  SpatialAnalysis,
  Extension,
};

/// Architectural role of a component within its functional domain.
enum class ComponentKind {
  /// Pure Qt-free / headless engine, registry, or algorithm module.
  HeadlessEngine,
  /// Qt / QGIS GUI surface (docks, dialogs, map tools, workbench panels).
  UiPlugin,
  /// Adapter bridging external runtimes (e.g. PluginV1 host, Python, MCP).
  Bridge,
};

/// All eight functional domains in canonical order.
constexpr std::array<FunctionalDomain, 8> allFunctionalDomains() noexcept {
  return {
      FunctionalDomain::Foundation,
      FunctionalDomain::Display,
      FunctionalDomain::RasterBase,
      FunctionalDomain::VectorBase,
      FunctionalDomain::Preprocess,
      FunctionalDomain::Classification,
      FunctionalDomain::SpatialAnalysis,
      FunctionalDomain::Extension,
  };
}

/// Stable machine-readable snake_case identifier for a functional domain.
std::string_view toString(FunctionalDomain domain) noexcept;

/// Human-readable display label for a functional domain.
std::string_view displayName(FunctionalDomain domain) noexcept;

/// Parse a snake_case or CamelCase functional domain identifier (case-insensitive).
std::optional<FunctionalDomain> parseFunctionalDomain(std::string_view text) noexcept;

/// Stable machine-readable identifier for a component kind.
std::string_view toString(ComponentKind kind) noexcept;

/// Parse a component kind identifier (case-insensitive).
std::optional<ComponentKind> parseComponentKind(std::string_view text) noexcept;

} // namespace sicnu::components
