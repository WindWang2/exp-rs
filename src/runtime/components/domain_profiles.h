#pragma once

#include "runtime/components/component_manager.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace sicnu::components {

/// Named component selection preset for debugging or deploying a functional domain.
struct ComponentProfile {
  std::string name;
  std::string description;
  ComponentSelection selection;
};

ComponentProfile headlessFoundation();
ComponentProfile rasterBaseDebug();
ComponentProfile vectorBaseDebug();
ComponentProfile preprocessDebug();
ComponentProfile classificationDebug();
ComponentProfile spatialAnalysisDebug();
ComponentProfile minimalDisplayShell();
ComponentProfile fullWorkstation();

std::vector<ComponentProfile> allBuiltinProfiles();
std::optional<ComponentProfile> findBuiltinProfile(std::string_view name);

} // namespace sicnu::components
