#pragma once

#include "runtime/components/component.h"
#include "runtime/components/component_manager.h"

#include <memory>
#include <string>
#include <vector>

namespace sicnu::components {

/// Capability descriptor published into ServiceRegistry by each functional-domain
/// component adapter. Maps the in-process component back to its CMake modules
/// (cmake/modules.json) and exp-rs extension points.
struct DomainCapabilityService {
  std::string componentId;
  FunctionalDomain domain = FunctionalDomain::Foundation;
  ComponentKind kind = ComponentKind::HeadlessEngine;
  std::vector<std::string> cmakeModules;
  std::vector<std::string> capabilities;
  std::vector<std::string> extensionPoints;
};

/// Generic adapter component for a first-party exp-rs functional domain.
class DomainCapabilityComponent : public ComponentBase {
public:
  DomainCapabilityComponent(
      ComponentManifest manifest,
      std::string serviceId,
      DomainCapabilityService capability);

  ComponentStatus registerServices(ServiceRegistry& registry) override;
  ComponentStatus initialize(ServiceRegistry& registry) override;
  void shutdown() override;

  bool isActive() const noexcept { return active_; }

private:
  std::string serviceId_;
  DomainCapabilityService capability_;
  bool active_ = false;
};

/// Create the canonical catalog of first-party functional-domain components
/// covering all eight exp-rs domains (headless engines, UI plugins, and bridges).
std::vector<std::unique_ptr<IComponent>> createBuiltinDomainComponents();

/// Register all canonical first-party functional-domain components into manager.
ComponentStatus registerBuiltinDomainComponents(ComponentManager& manager);

} // namespace sicnu::components
