#include "runtime/components/component_manager.h"

#include <algorithm>
#include <functional>
#include <queue>
#include <sstream>
#include <unordered_set>

namespace sicnu::components {

namespace {

std::string joinStrings(const std::vector<std::string>& items, std::string_view sep) {
  std::ostringstream oss;
  for (std::size_t i = 0; i < items.size(); ++i) {
    if (i > 0) oss << sep;
    oss << items[i];
  }
  return oss.str();
}

std::string findCyclePath(
    const std::set<std::string>& nodes,
    const std::unordered_map<std::string, std::vector<std::string>>& depsOf) {
  // 0 = unvisited, 1 = visiting, 2 = done
  std::unordered_map<std::string, int> color;
  std::vector<std::string> stack;
  std::string cycleDesc;

  std::function<bool(const std::string&)> dfs = [&](const std::string& u) -> bool {
    color[u] = 1;
    stack.push_back(u);
    auto it = depsOf.find(u);
    if (it != depsOf.end()) {
      for (const auto& v : it->second) {
        if (nodes.find(v) == nodes.end()) continue;
        const int c = color[v];
        if (c == 1) {
          auto startIt = std::find(stack.begin(), stack.end(), v);
          std::vector<std::string> path(startIt, stack.end());
          path.push_back(v);
          cycleDesc = joinStrings(path, " -> ");
          return true;
        }
        if (c == 0 && dfs(v)) {
          return true;
        }
      }
    }
    stack.pop_back();
    color[u] = 2;
    return false;
  };

  for (const auto& node : nodes) {
    if (color[node] == 0 && dfs(node)) {
      return cycleDesc;
    }
  }
  return "unknown cycle";
}

} // namespace

ComponentManager::~ComponentManager() {
  shutdownAll();
}

ComponentStatus ComponentManager::registerComponent(std::unique_ptr<IComponent> component) {
  if (!component) {
    return ComponentStatus::failure("Cannot register null component");
  }
  const std::string& id = component->manifest().id;
  if (id.empty()) {
    return ComponentStatus::failure("Cannot register component with empty id");
  }
  if (components_.find(id) != components_.end()) {
    return ComponentStatus::failure("Duplicate component id: '" + id + "'");
  }
  components_.emplace(id, std::move(component));
  return ComponentStatus::success();
}

bool ComponentManager::hasComponent(std::string_view id) const {
  return components_.find(std::string(id)) != components_.end();
}

const IComponent* ComponentManager::findComponent(std::string_view id) const {
  auto it = components_.find(std::string(id));
  return it != components_.end() ? it->second.get() : nullptr;
}

std::vector<std::string> ComponentManager::listComponentIds() const {
  std::vector<std::string> ids;
  ids.reserve(components_.size());
  for (const auto& kv : components_) {
    ids.push_back(kv.first);
  }
  std::sort(ids.begin(), ids.end());
  return ids;
}

LoadPlan ComponentManager::resolveLoadOrder(const ComponentSelection& selection) const {
  LoadPlan plan;

  for (const auto& explicitId : selection.explicitEnable) {
    if (components_.find(explicitId) == components_.end()) {
      plan.errors.push_back("Unknown component in explicitEnable: '" + explicitId + "'");
    }
  }

  // Step 1: Collect seed components matching selection criteria.
  std::set<std::string> selected;
  std::queue<std::string> worklist;

  for (const auto& id : listComponentIds()) {
    if (selection.explicitDisable.count(id) > 0) {
      continue;
    }
    const auto& manifest = components_.at(id)->manifest();
    const bool forced = selection.explicitEnable.count(id) > 0;
    if (forced) {
      if (selection.headlessOnly && manifest.kind == ComponentKind::UiPlugin) {
        plan.errors.push_back(
            "Explicitly enabled component '" + id + "' is a UiPlugin but headlessOnly is true");
        continue;
      }
      selected.insert(id);
      worklist.push(id);
      continue;
    }

    if (!manifest.enabledByDefault) continue;
    if (manifest.optional && !selection.includeOptional) continue;
    if (selection.headlessOnly && manifest.kind == ComponentKind::UiPlugin) continue;
    if (!selection.domains.empty() && selection.domains.count(manifest.domain) == 0) continue;

    selected.insert(id);
    worklist.push(id);
  }

  // Step 2: Expand transitive dependencies.
  while (!worklist.empty()) {
    const std::string cur = worklist.front();
    worklist.pop();
    const auto& manifest = components_.at(cur)->manifest();
    for (const auto& dep : manifest.dependencies) {
      auto depIt = components_.find(dep);
      if (depIt == components_.end()) {
        plan.errors.push_back(
            "Component '" + cur + "' depends on missing component '" + dep + "'");
        continue;
      }
      if (selection.explicitDisable.count(dep) > 0) {
        plan.errors.push_back(
            "Component '" + cur + "' depends on explicitly disabled component '" + dep + "'");
        continue;
      }
      if (selection.headlessOnly && depIt->second->manifest().kind == ComponentKind::UiPlugin) {
        plan.errors.push_back(
            "Component '" + cur + "' depends on UI plugin '" + dep +
            "' while headlessOnly is enabled");
        continue;
      }
      if (selected.insert(dep).second) {
        worklist.push(dep);
      }
    }
  }

  // Populate skipped list for diagnostics.
  for (const auto& id : listComponentIds()) {
    if (selected.count(id) == 0) {
      plan.skipped.push_back(id);
    }
  }

  if (!plan.errors.empty()) {
    plan.ok = false;
    return plan;
  }

  // Step 3: Deterministic Kahn topological sort.
  std::unordered_map<std::string, std::size_t> inDegree;
  std::unordered_map<std::string, std::vector<std::string>> dependents;
  std::unordered_map<std::string, std::vector<std::string>> depsOf;

  for (const auto& id : selected) {
    inDegree[id] = 0;
  }
  for (const auto& id : selected) {
    const auto& deps = components_.at(id)->manifest().dependencies;
    std::unordered_set<std::string> uniqueDeps;
    for (const auto& dep : deps) {
      if (uniqueDeps.insert(dep).second) {
        dependents[dep].push_back(id);
        depsOf[id].push_back(dep);
        ++inDegree[id];
      }
    }
  }

  std::set<std::string> ready;
  for (const auto& kv : inDegree) {
    if (kv.second == 0) {
      ready.insert(kv.first);
    }
  }

  while (!ready.empty()) {
    const std::string next = *ready.begin();
    ready.erase(ready.begin());
    plan.loadOrder.push_back(next);

    auto depIt = dependents.find(next);
    if (depIt != dependents.end()) {
      for (const auto& child : depIt->second) {
        if (--inDegree[child] == 0) {
          ready.insert(child);
        }
      }
    }
  }

  if (plan.loadOrder.size() < selected.size()) {
    std::set<std::string> remaining;
    for (const auto& kv : inDegree) {
      if (kv.second > 0) remaining.insert(kv.first);
    }
    plan.errors.push_back(
        "Dependency cycle detected: " + findCyclePath(remaining, depsOf));
    plan.loadOrder.clear();
    plan.ok = false;
    return plan;
  }

  plan.ok = true;
  return plan;
}

ComponentStatus ComponentManager::initializeAll(const ComponentSelection& selection) {
  if (!activeLoadOrder_.empty()) {
    return ComponentStatus::failure(
        "ComponentManager is already initialized; call shutdownAll() before re-initializing");
  }

  lastErrors_.clear();
  const LoadPlan plan = resolveLoadOrder(selection);
  if (!plan.ok) {
    return ComponentStatus::failure(
        "Failed to resolve component load order: " + joinStrings(plan.errors, "; "));
  }

  // Snapshot pre-existing external services so rollback/shutdown only removes
  // services registered during this lifecycle.
  const std::vector<std::string> preExisting = registry_.listServiceIds();
  std::unordered_set<std::string> preExistingSet(preExisting.begin(), preExisting.end());

  auto rollbackServices = [&]() {
    for (const auto& svcId : registry_.listServiceIds()) {
      if (preExistingSet.count(svcId) == 0) {
        registry_.unregister(svcId);
      }
    }
  };

  // Phase 1: registerServices in topological order.
  std::vector<std::string> registered;
  for (const auto& id : plan.loadOrder) {
    IComponent* comp = components_.at(id).get();
    const ComponentStatus st = comp->registerServices(registry_);
    if (!st.ok) {
      comp->setState(ComponentState::Failed);
      lastErrors_[id] = st.message;
      for (const auto& prevId : registered) {
        components_.at(prevId)->setState(ComponentState::Unloaded);
      }
      rollbackServices();
      return ComponentStatus::failure(
          "Component '" + id + "' failed registerServices: " + st.message);
    }
    comp->setState(ComponentState::ServicesRegistered);
    registered.push_back(id);
  }

  // Verify requiredServices contracts before Phase 2.
  for (const auto& id : plan.loadOrder) {
    IComponent* comp = components_.at(id).get();
    for (const auto& reqSvc : comp->manifest().requiredServices) {
      if (!registry_.hasId(reqSvc)) {
        const std::string msg =
            "Component '" + id + "' requires missing service '" + reqSvc + "'";
        comp->setState(ComponentState::Failed);
        lastErrors_[id] = msg;
        for (const auto& prevId : registered) {
          if (prevId != id) {
            components_.at(prevId)->setState(ComponentState::Unloaded);
          }
        }
        rollbackServices();
        return ComponentStatus::failure(msg);
      }
    }
  }

  // Phase 2: initialize in topological order.
  std::vector<std::string> initialized;
  for (const auto& id : plan.loadOrder) {
    IComponent* comp = components_.at(id).get();
    const ComponentStatus st = comp->initialize(registry_);
    if (!st.ok) {
      comp->setState(ComponentState::Failed);
      lastErrors_[id] = st.message;
      // Roll back already-initialized components in reverse topological order.
      for (auto it = initialized.rbegin(); it != initialized.rend(); ++it) {
        IComponent* active = components_.at(*it).get();
        active->shutdown();
        active->setState(ComponentState::Shutdown);
      }
      for (const auto& regId : registered) {
        IComponent* c = components_.at(regId).get();
        if (c->state() == ComponentState::ServicesRegistered) {
          c->setState(ComponentState::Unloaded);
        }
      }
      rollbackServices();
      return ComponentStatus::failure(
          "Component '" + id + "' failed initialize: " + st.message);
    }
    comp->setState(ComponentState::Initialized);
    initialized.push_back(id);
  }

  activeLoadOrder_ = plan.loadOrder;
  ownedServiceIds_.clear();
  for (const auto& svcId : registry_.listServiceIds()) {
    if (preExistingSet.count(svcId) == 0) {
      ownedServiceIds_.push_back(svcId);
    }
  }
  return ComponentStatus::success();
}

void ComponentManager::shutdownAll() {
  for (auto it = activeLoadOrder_.rbegin(); it != activeLoadOrder_.rend(); ++it) {
    auto compIt = components_.find(*it);
    if (compIt != components_.end()) {
      compIt->second->shutdown();
      compIt->second->setState(ComponentState::Shutdown);
    }
  }
  for (const auto& svcId : ownedServiceIds_) {
    registry_.unregister(svcId);
  }
  activeLoadOrder_.clear();
  ownedServiceIds_.clear();
}

std::vector<ComponentDiagnostic> ComponentManager::diagnostics() const {
  std::vector<ComponentDiagnostic> out;
  for (const auto& id : listComponentIds()) {
    const IComponent* comp = components_.at(id).get();
    const auto& m = comp->manifest();
    ComponentDiagnostic diag;
    diag.id = m.id;
    diag.displayName = m.displayName;
    diag.domain = m.domain;
    diag.kind = m.kind;
    diag.state = comp->state();
    auto errIt = lastErrors_.find(id);
    if (errIt != lastErrors_.end()) {
      diag.lastError = errIt->second;
    }
    out.push_back(std::move(diag));
  }
  return out;
}

std::string ComponentManager::summary() const {
  std::ostringstream oss;
  oss << "ComponentManager: " << activeLoadOrder_.size() << " active / "
      << components_.size() << " registered, " << registry_.size() << " services\n";
  for (const auto& diag : diagnostics()) {
    oss << "  - " << diag.id
        << " [" << toString(diag.domain) << "/" << toString(diag.kind) << "]"
        << " state=" << toString(diag.state);
    if (!diag.lastError.empty()) {
      oss << " error="" << diag.lastError << """;
    }
    oss << "\n";
  }
  return oss.str();
}

} // namespace sicnu::components
