#pragma once

#include "runtime/components/functional_domain.h"
#include "runtime/components/service_registry.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sicnu::components {

/// Lifecycle state of an in-process component managed by ComponentManager.
enum class ComponentState {
  Unloaded,
  ServicesRegistered,
  Initialized,
  Failed,
  Shutdown,
};

inline std::string_view toString(ComponentState state) noexcept {
  switch (state) {
    case ComponentState::Unloaded:
      return "unloaded";
    case ComponentState::ServicesRegistered:
      return "services_registered";
    case ComponentState::Initialized:
      return "initialized";
    case ComponentState::Failed:
      return "failed";
    case ComponentState::Shutdown:
      return "shutdown";
  }
  return "unknown";
}

/// Result status returned by component lifecycle hooks and manager operations.
struct ComponentStatus {
  bool ok = true;
  std::string message;

  static ComponentStatus success() { return ComponentStatus{true, {}}; }
  static ComponentStatus failure(std::string msg) { return ComponentStatus{false, std::move(msg)}; }
};

/// Declarative metadata describing a component's identity, domain, and dependencies.
struct ComponentManifest {
  std::string id;
  std::string displayName;
  std::string version = "1.0.0";
  FunctionalDomain domain = FunctionalDomain::Foundation;
  ComponentKind kind = ComponentKind::HeadlessEngine;
  std::vector<std::string> dependencies;
  std::vector<std::string> providedServices;
  std::vector<std::string> requiredServices;
  bool optional = false;
  bool enabledByDefault = true;
};

/// Pure interface implemented by all first-party domain components and plugin bridges.
///
/// Lifecycle contract enforced by ComponentManager:
///   1. registerServices(registry) is invoked in topological dependency order.
///   2. initialize(registry) is invoked in topological dependency order after
///      all selected components have registered their services.
///   3. shutdown() is invoked in reverse topological order.
class IComponent {
public:
  virtual ~IComponent() = default;

  virtual const ComponentManifest& manifest() const = 0;
  virtual ComponentStatus registerServices(ServiceRegistry& registry) = 0;
  virtual ComponentStatus initialize(ServiceRegistry& registry) = 0;
  virtual void shutdown() = 0;
  virtual ComponentState state() const = 0;
  virtual void setState(ComponentState nextState) = 0;
};

/// Convenience base class holding manifest and lifecycle state.
class ComponentBase : public IComponent {
public:
  explicit ComponentBase(ComponentManifest manifest)
      : manifest_(std::move(manifest)) {}

  const ComponentManifest& manifest() const override { return manifest_; }
  ComponentState state() const override { return state_; }
  void setState(ComponentState nextState) override { state_ = nextState; }

  ComponentStatus registerServices(ServiceRegistry& /*registry*/) override {
    return ComponentStatus::success();
  }

  ComponentStatus initialize(ServiceRegistry& /*registry*/) override {
    return ComponentStatus::success();
  }

  void shutdown() override {}

private:
  ComponentManifest manifest_;
  ComponentState state_ = ComponentState::Unloaded;
};

} // namespace sicnu::components
