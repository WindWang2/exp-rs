#include "runtime/components/service_registry.h"

#include <algorithm>

namespace sicnu::components {

bool ServiceRegistry::registerErased(
    std::string id,
    std::shared_ptr<void> instance,
    std::type_index type) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (entries_.find(id) != entries_.end()) {
    return false;
  }
  entries_.emplace(std::move(id), Entry{std::move(instance), type});
  return true;
}

std::shared_ptr<void> ServiceRegistry::tryGetErased(
    std::string_view id,
    std::type_index expectedType) const {
  std::lock_guard<std::mutex> lock(mutex_);
  auto it = entries_.find(std::string(id));
  if (it == entries_.end() || it->second.type != expectedType) {
    return nullptr;
  }
  return it->second.instance;
}

bool ServiceRegistry::hasTyped(std::string_view id, std::type_index expectedType) const {
  std::lock_guard<std::mutex> lock(mutex_);
  auto it = entries_.find(std::string(id));
  return it != entries_.end() && it->second.type == expectedType;
}

bool ServiceRegistry::hasId(std::string_view id) const {
  std::lock_guard<std::mutex> lock(mutex_);
  return entries_.find(std::string(id)) != entries_.end();
}

bool ServiceRegistry::unregister(std::string_view id) {
  std::lock_guard<std::mutex> lock(mutex_);
  return entries_.erase(std::string(id)) > 0;
}

std::vector<std::string> ServiceRegistry::listServiceIds() const {
  std::lock_guard<std::mutex> lock(mutex_);
  std::vector<std::string> ids;
  ids.reserve(entries_.size());
  for (const auto& kv : entries_) {
    ids.push_back(kv.first);
  }
  std::sort(ids.begin(), ids.end());
  return ids;
}

std::size_t ServiceRegistry::size() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return entries_.size();
}

void ServiceRegistry::clear() {
  std::lock_guard<std::mutex> lock(mutex_);
  entries_.clear();
}

} // namespace sicnu::components
