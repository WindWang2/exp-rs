#pragma once

#include "runtime/components/component.h"
#include "runtime/components/functional_domain.h"
#include "runtime/components/service_registry.h"

#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace sicnu::components {

/// Filter controlling which registered components are selected for loading.
struct ComponentSelection {
  /// Functional domains to activate. Empty means all domains.
  std::set<FunctionalDomain> domains;
  /// When true, UiPlugin components are excluded (and cannot be depended on).
  bool headlessOnly = false;
  /// When true, components marked optional=true are included by default.
  bool includeOptional = false;
  /// Component IDs force-enabled regardless of domain/optional filters.
  std::set<std::string> explicitEnable;
  /// Component IDs force-disabled.
  std::set<std::string> explicitDisable;
};

/// Result of dependency resolution and topological sorting.
struct LoadPlan {
  bool ok = false;
  std::vector<std::string> loadOrder;
  std::vector<std::string> skipped;
  std::vector<std::string> errors;
};

/// Point-in-time status snapshot for a single registered component.
struct ComponentDiagnostic {
  std::string id;
  std::string displayName;
  FunctionalDomain domain = FunctionalDomain::Foundation;
  ComponentKind kind = ComponentKind::HeadlessEngine;
  ComponentState state = ComponentState::Unloaded;
  std::string lastError;
};

/// Manages registration, dependency resolution, two-phase initialization,
/// rollback on failure, and reverse-order shutdown for in-process components.
class ComponentManager {
public:
  ComponentManager() = default;
  ~ComponentManager();

  ComponentManager(const ComponentManager&) = delete;
  ComponentManager& operator=(const ComponentManager&) = delete;

  /// Register a component instance. Rejects null pointers, empty IDs, and duplicates.
  ComponentStatus registerComponent(std::unique_ptr<IComponent> component);

  bool hasComponent(std::string_view id) const;
  const IComponent* findComponent(std::string_view id) const;
  std::vector<std::string> listComponentIds() const;

  /// Compute a deterministic topological load order for the given selection.
  /// Automatically pulls transitive dependencies, detects missing/disabled
  /// dependencies, headless-mode UI violations, and dependency cycles.
  LoadPlan resolveLoadOrder(const ComponentSelection& selection = {}) const;

  /// Two-phase startup:
  ///   Phase 1: registerServices() in topological order + requiredServices check.
  ///   Phase 2: initialize() in topological order.
  /// Rolls back already-initialized components and services on failure.
  ComponentStatus initializeAll(const ComponentSelection& selection = {});

  /// Shut down active components in reverse topological order and remove
  /// services registered during initializeAll().
  void shutdownAll();

  ServiceRegistry& services() noexcept { return registry_; }
  const ServiceRegistry& services() const noexcept { return registry_; }

  const std::vector<std::string>& activeLoadOrder() const noexcept { return activeLoadOrder_; }

  std::vector<ComponentDiagnostic> diagnostics() const;
  std::string summary() const;

private:
  ServiceRegistry registry_;
  std::unordered_map<std::string, std::unique_ptr<IComponent>> components_;
  std::unordered_map<std::string, std::string> lastErrors_;
  std::vector<std::string> activeLoadOrder_;
  std::vector<std::string> ownedServiceIds_;
};

} // namespace sicnu::components
