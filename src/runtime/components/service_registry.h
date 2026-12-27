#pragma once

#include <cstddef>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <typeindex>
#include <unordered_map>
#include <vector>

namespace sicnu::components {

/// Thread-safe, type-checked, ID-keyed in-process service registry.
///
/// Services are held by shared ownership and checked against their registered
/// std::type_index on lookup so callers cannot accidentally cast across
/// incompatible interfaces.
class ServiceRegistry {
public:
  ServiceRegistry() = default;
  ServiceRegistry(const ServiceRegistry&) = delete;
  ServiceRegistry& operator=(const ServiceRegistry&) = delete;

  /// Register a service under an explicit string ID.
  /// Returns false if id is empty, service is null, or id is already registered.
  template <typename T>
  bool registerService(std::string id, std::shared_ptr<T> service) {
    if (id.empty() || !service) {
      return false;
    }
    return registerErased(
        std::move(id),
        std::static_pointer_cast<void>(std::move(service)),
        std::type_index(typeid(T)));
  }

  /// Register a service keyed by its C++ type name.
  template <typename T>
  bool registerService(std::shared_ptr<T> service) {
    return registerService<T>(std::string(typeid(T).name()), std::move(service));
  }

  /// Look up a service by ID and verify its registered type matches T.
  /// Returns nullptr if not found or if the stored type differs from T.
  template <typename T>
  std::shared_ptr<T> tryGet(std::string_view id) const {
    auto erased = tryGetErased(id, std::type_index(typeid(T)));
    return std::static_pointer_cast<T>(std::move(erased));
  }

  /// Look up a service keyed by its C++ type name.
  template <typename T>
  std::shared_ptr<T> tryGet() const {
    return tryGet<T>(typeid(T).name());
  }

  /// Look up a service by ID, throwing std::runtime_error if missing or mismatched.
  template <typename T>
  std::shared_ptr<T> require(std::string_view id) const {
    auto ptr = tryGet<T>(id);
    if (!ptr) {
      throw std::runtime_error(
          "ServiceRegistry: required service '" + std::string(id) +
          "' is missing or has incompatible type");
    }
    return ptr;
  }

  /// Look up a type-keyed service, throwing std::runtime_error if missing.
  template <typename T>
  std::shared_ptr<T> require() const {
    return require<T>(typeid(T).name());
  }

  /// Returns true iff a service with the given ID exists and matches type T.
  template <typename T>
  bool has(std::string_view id) const {
    return hasTyped(id, std::type_index(typeid(T)));
  }

  /// Returns true iff a type-keyed service of type T is registered.
  template <typename T>
  bool has() const {
    return has<T>(typeid(T).name());
  }

  /// Returns true iff any service is registered under the given ID.
  bool hasId(std::string_view id) const;

  /// Remove a service by ID. Returns true if an entry was removed.
  bool unregister(std::string_view id);

  /// Remove a type-keyed service.
  template <typename T>
  bool unregister() {
    return unregister(typeid(T).name());
  }

  /// Return all registered service IDs in deterministic sorted order.
  std::vector<std::string> listServiceIds() const;

  /// Number of currently registered services.
  std::size_t size() const;

  /// Remove all registered services.
  void clear();

private:
  struct Entry {
    std::shared_ptr<void> instance;
    std::type_index type;
  };

  bool registerErased(std::string id, std::shared_ptr<void> instance, std::type_index type);
  std::shared_ptr<void> tryGetErased(std::string_view id, std::type_index expectedType) const;
  bool hasTyped(std::string_view id, std::type_index expectedType) const;

  mutable std::mutex mutex_;
  std::unordered_map<std::string, Entry> entries_;
};

} // namespace sicnu::components
