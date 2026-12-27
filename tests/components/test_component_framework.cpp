#include <catch2/catch_test_macros.hpp>

#include "runtime/components/builtin_domain_components.h"
#include "runtime/components/component.h"
#include "runtime/components/component_manager.h"
#include "runtime/components/domain_profiles.h"
#include "runtime/components/functional_domain.h"
#include "runtime/components/service_registry.h"

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

using namespace sicnu::components;

namespace {

struct DummyService {
  int value = 0;
};

struct OtherService {
  std::string label;
};

class RecordingComponent : public ComponentBase {
public:
  RecordingComponent(
      ComponentManifest manifest,
      std::vector<std::string>* log,
      bool failRegister = false,
      bool failInit = false,
      std::string registerServiceId = {})
      : ComponentBase(std::move(manifest)),
        log_(log),
        failRegister_(failRegister),
        failInit_(failInit),
        registerServiceId_(std::move(registerServiceId)) {}

  ComponentStatus registerServices(ServiceRegistry& registry) override {
    if (log_) log_->push_back("register:" + manifest().id);
    if (failRegister_) {
      return ComponentStatus::failure("injected register failure in " + manifest().id);
    }
    if (!registerServiceId_.empty()) {
      auto svc = std::make_shared<DummyService>(DummyService{42});
      if (!registry.registerService<DummyService>(registerServiceId_, std::move(svc))) {
        return ComponentStatus::failure("duplicate service " + registerServiceId_);
      }
    }
    return ComponentStatus::success();
  }

  ComponentStatus initialize(ServiceRegistry& /*registry*/) override {
    if (log_) log_->push_back("init:" + manifest().id);
    if (failInit_) {
      return ComponentStatus::failure("injected init failure in " + manifest().id);
    }
    return ComponentStatus::success();
  }

  void shutdown() override {
    if (log_) log_->push_back("shutdown:" + manifest().id);
  }

private:
  std::vector<std::string>* log_;
  bool failRegister_;
  bool failInit_;
  std::string registerServiceId_;
};

std::size_t indexOf(const std::vector<std::string>& v, const std::string& item) {
  auto it = std::find(v.begin(), v.end(), item);
  return it == v.end() ? v.size() : static_cast<std::size_t>(std::distance(v.begin(), it));
}

} // namespace

TEST_CASE("FunctionalDomain and ComponentKind string round-trips", "[components]") {
  for (const FunctionalDomain d : allFunctionalDomains()) {
    const auto str = toString(d);
    REQUIRE_FALSE(str.empty());
    REQUIRE_FALSE(displayName(d).empty());
    const auto parsed = parseFunctionalDomain(str);
    REQUIRE(parsed.has_value());
    REQUIRE(*parsed == d);
  }

  REQUIRE(parseFunctionalDomain("RasterBase") == FunctionalDomain::RasterBase);
  REQUIRE(parseFunctionalDomain("spatial-analysis") == FunctionalDomain::SpatialAnalysis);
  REQUIRE_FALSE(parseFunctionalDomain("nonexistent_domain").has_value());

  REQUIRE(parseComponentKind("headless_engine") == ComponentKind::HeadlessEngine);
  REQUIRE(parseComponentKind("ui_plugin") == ComponentKind::UiPlugin);
  REQUIRE(parseComponentKind("bridge") == ComponentKind::Bridge);
  REQUIRE_FALSE(parseComponentKind("unknown_kind").has_value());
}

TEST_CASE("ServiceRegistry type-safe registration, lookup, duplicate rejection, and unregister", "[components]") {
  ServiceRegistry reg;
  REQUIRE(reg.size() == 0);

  auto s1 = std::make_shared<DummyService>(DummyService{7});
  REQUIRE(reg.registerService<DummyService>("svc.dummy", s1));
  REQUIRE_FALSE(reg.registerService<DummyService>("svc.dummy", s1)); // duplicate rejected
  REQUIRE_FALSE(reg.registerService<DummyService>("", s1));          // empty id rejected
  REQUIRE_FALSE(reg.registerService<DummyService>("svc.null", std::shared_ptr<DummyService>{}));

  REQUIRE(reg.hasId("svc.dummy"));
  REQUIRE(reg.has<DummyService>("svc.dummy"));
  REQUIRE_FALSE(reg.has<OtherService>("svc.dummy"));

  auto fetched = reg.tryGet<DummyService>("svc.dummy");
  REQUIRE(fetched != nullptr);
  REQUIRE(fetched->value == 7);

  // Wrong type returns nullptr and throws on require()
  REQUIRE(reg.tryGet<OtherService>("svc.dummy") == nullptr);
  REQUIRE_THROWS_AS(reg.require<OtherService>("svc.dummy"), std::runtime_error);
  REQUIRE_THROWS_AS(reg.require<DummyService>("svc.missing"), std::runtime_error);

  // Type-keyed convenience overloads
  auto other = std::make_shared<OtherService>(OtherService{"hello"});
  REQUIRE(reg.registerService<OtherService>(other));
  REQUIRE(reg.has<OtherService>());
  REQUIRE(reg.require<OtherService>()->label == "hello");

  const auto ids = reg.listServiceIds();
  REQUIRE(ids.size() == 2);

  REQUIRE(reg.unregister("svc.dummy"));
  REQUIRE_FALSE(reg.unregister("svc.dummy"));
  REQUIRE_FALSE(reg.hasId("svc.dummy"));
  REQUIRE(reg.unregister<OtherService>());
  REQUIRE(reg.size() == 0);
}

TEST_CASE("ComponentManager topological order, two-phase init, and reverse shutdown", "[components]") {
  ComponentManager mgr;
  std::vector<std::string> log;

  ComponentManifest mA{.id = "comp.a", .displayName = "A", .domain = FunctionalDomain::Foundation};
  ComponentManifest mB{
      .id = "comp.b",
      .displayName = "B",
      .domain = FunctionalDomain::RasterBase,
      .dependencies = {"comp.a"},
      .requiredServices = {"svc.a"},
  };
  ComponentManifest mC{
      .id = "comp.c",
      .displayName = "C",
      .domain = FunctionalDomain::Preprocess,
      .dependencies = {"comp.b"},
  };

  REQUIRE(mgr.registerComponent(std::make_unique<RecordingComponent>(mC, &log)).ok);
  REQUIRE(mgr.registerComponent(std::make_unique<RecordingComponent>(mA, &log, false, false, "svc.a")).ok);
  REQUIRE(mgr.registerComponent(std::make_unique<RecordingComponent>(mB, &log)).ok);

  // Duplicate ID rejected
  REQUIRE_FALSE(mgr.registerComponent(std::make_unique<RecordingComponent>(mA, &log)).ok);

  // Requesting only Preprocess auto-pulls transitive deps comp.b -> comp.a
  ComponentSelection sel;
  sel.domains = {FunctionalDomain::Preprocess};
  const LoadPlan plan = mgr.resolveLoadOrder(sel);
  REQUIRE(plan.ok);
  REQUIRE(plan.loadOrder == std::vector<std::string>{"comp.a", "comp.b", "comp.c"});

  // Pre-existing external service must survive shutdownAll
  REQUIRE(mgr.services().registerService<OtherService>("svc.external", std::make_shared<OtherService>(OtherService{"ext"})));

  const ComponentStatus initSt = mgr.initializeAll(sel);
  REQUIRE(initSt.ok);
  REQUIRE(mgr.services().has<DummyService>("svc.a"));

  // All registerServices happen before any initialize
  REQUIRE(log == std::vector<std::string>{
      "register:comp.a",
      "register:comp.b",
      "register:comp.c",
      "init:comp.a",
      "init:comp.b",
      "init:comp.c",
  });

  // Re-initializing while active is rejected
  REQUIRE_FALSE(mgr.initializeAll(sel).ok);

  mgr.shutdownAll();
  REQUIRE(log == std::vector<std::string>{
      "register:comp.a",
      "register:comp.b",
      "register:comp.c",
      "init:comp.a",
      "init:comp.b",
      "init:comp.c",
      "shutdown:comp.c",
      "shutdown:comp.b",
      "shutdown:comp.a",
  });
  REQUIRE_FALSE(mgr.services().hasId("svc.a"));
  REQUIRE(mgr.services().hasId("svc.external"));
}

TEST_CASE("ComponentManager detects dependency cycles and missing dependencies", "[components]") {
  SECTION("Missing dependency") {
    ComponentManager mgr;
    ComponentManifest m{.id = "comp.orphan", .displayName = "Orphan", .dependencies = {"comp.does_not_exist"}};
    REQUIRE(mgr.registerComponent(std::make_unique<RecordingComponent>(m, nullptr)).ok);

    const LoadPlan plan = mgr.resolveLoadOrder();
    REQUIRE_FALSE(plan.ok);
    REQUIRE_FALSE(plan.errors.empty());
    REQUIRE(plan.errors.front().find("missing component") != std::string::npos);
  }

  SECTION("Cycle detection") {
    ComponentManager mgr;
    ComponentManifest m1{.id = "cyc.1", .displayName = "1", .dependencies = {"cyc.3"}};
    ComponentManifest m2{.id = "cyc.2", .displayName = "2", .dependencies = {"cyc.1"}};
    ComponentManifest m3{.id = "cyc.3", .displayName = "3", .dependencies = {"cyc.2"}};
    REQUIRE(mgr.registerComponent(std::make_unique<RecordingComponent>(m1, nullptr)).ok);
    REQUIRE(mgr.registerComponent(std::make_unique<RecordingComponent>(m2, nullptr)).ok);
    REQUIRE(mgr.registerComponent(std::make_unique<RecordingComponent>(m3, nullptr)).ok);

    const LoadPlan plan = mgr.resolveLoadOrder();
    REQUIRE_FALSE(plan.ok);
    REQUIRE_FALSE(plan.errors.empty());
    REQUIRE(plan.errors.front().find("Dependency cycle detected") != std::string::npos);
  }
}

TEST_CASE("ComponentManager rolls back initialized components and services on failure", "[components]") {
  ComponentManager mgr;
  std::vector<std::string> log;

  ComponentManifest m1{.id = "rb.1", .displayName = "1"};
  ComponentManifest m2{.id = "rb.2", .displayName = "2", .dependencies = {"rb.1"}};
  ComponentManifest m3{.id = "rb.3", .displayName = "3", .dependencies = {"rb.2"}};

  REQUIRE(mgr.registerComponent(std::make_unique<RecordingComponent>(m1, &log, false, false, "svc.rb1")).ok);
  REQUIRE(mgr.registerComponent(std::make_unique<RecordingComponent>(m2, &log, false, false, "svc.rb2")).ok);
  REQUIRE(mgr.registerComponent(std::make_unique<RecordingComponent>(m3, &log, false, true, "svc.rb3")).ok);

  const ComponentStatus st = mgr.initializeAll();
  REQUIRE_FALSE(st.ok);
  REQUIRE(st.message.find("rb.3") != std::string::npos);

  // rb.2 and rb.1 were initialized before rb.3 failed -> shut down in reverse order
  REQUIRE(log == std::vector<std::string>{
      "register:rb.1",
      "register:rb.2",
      "register:rb.3",
      "init:rb.1",
      "init:rb.2",
      "init:rb.3",
      "shutdown:rb.2",
      "shutdown:rb.1",
  });
  REQUIRE(mgr.activeLoadOrder().empty());
  REQUIRE(mgr.services().size() == 0);
  REQUIRE(mgr.findComponent("rb.3")->state() == ComponentState::Failed);
}

TEST_CASE("ComponentManager headlessOnly excludes UI plugins and rejects headless->UI dependency", "[components]") {
  ComponentManager mgr;
  ComponentManifest ui{.id = "ui.panel", .displayName = "UI", .kind = ComponentKind::UiPlugin};
  ComponentManifest badHeadless{
      .id = "eng.bad",
      .displayName = "BadEngine",
      .kind = ComponentKind::HeadlessEngine,
      .dependencies = {"ui.panel"},
  };
  REQUIRE(mgr.registerComponent(std::make_unique<RecordingComponent>(ui, nullptr)).ok);
  REQUIRE(mgr.registerComponent(std::make_unique<RecordingComponent>(badHeadless, nullptr)).ok);

  ComponentSelection sel;
  sel.headlessOnly = true;
  const LoadPlan plan = mgr.resolveLoadOrder(sel);
  REQUIRE_FALSE(plan.ok);
  REQUIRE(plan.errors.front().find("headlessOnly") != std::string::npos);
}

TEST_CASE("All 8 functional-domain profiles initialize cleanly against built-in components", "[components][domains]") {
  const auto profiles = allBuiltinProfiles();
  REQUIRE(profiles.size() == 8);

  for (const auto& profile : profiles) {
    DYNAMIC_SECTION("Profile: " << profile.name) {
      REQUIRE(findBuiltinProfile(profile.name).has_value());

      ComponentManager mgr;
      REQUIRE(registerBuiltinDomainComponents(mgr).ok);

      const LoadPlan plan = mgr.resolveLoadOrder(profile.selection);
      REQUIRE(plan.ok);
      REQUIRE_FALSE(plan.loadOrder.empty());

      // Headless profiles must never load any UiPlugin
      if (profile.selection.headlessOnly) {
        for (const auto& id : plan.loadOrder) {
          REQUIRE(mgr.findComponent(id)->manifest().kind != ComponentKind::UiPlugin);
        }
      }

      const ComponentStatus st = mgr.initializeAll(profile.selection);
      REQUIRE(st.ok);
      REQUIRE(mgr.services().has<DomainCapabilityService>("service.domain.foundation"));

      if (profile.name == "debug-classification") {
        // Transitive dependencies: foundation -> raster/vector -> preprocess -> classification
        const auto& order = mgr.activeLoadOrder();
        REQUIRE(indexOf(order, "foundation.core") < indexOf(order, "raster.engine"));
        REQUIRE(indexOf(order, "raster.engine") < indexOf(order, "preprocess.engine"));
        REQUIRE(indexOf(order, "preprocess.engine") < indexOf(order, "classification.engine"));
        REQUIRE(mgr.services().has<DomainCapabilityService>("service.domain.classification"));
        REQUIRE_FALSE(mgr.services().hasId("service.domain.display"));
      }

      if (profile.name == "debug-display-shell") {
        REQUIRE(mgr.services().has<DomainCapabilityService>("service.domain.display"));
        REQUIRE_FALSE(mgr.services().hasId("service.domain.extension.agent"));
      }

      if (profile.name == "full-workstation") {
        REQUIRE(mgr.activeLoadOrder().size() == mgr.listComponentIds().size());
        REQUIRE(mgr.services().has<DomainCapabilityService>("service.bridge.plugins"));
        REQUIRE(mgr.services().has<DomainCapabilityService>("service.domain.extension.agent"));
      }

      const std::string summary = mgr.summary();
      REQUIRE(summary.find("ComponentManager:") != std::string::npos);

      mgr.shutdownAll();
      REQUIRE(mgr.activeLoadOrder().empty());
      REQUIRE(mgr.services().size() == 0);
    }
  }
}
