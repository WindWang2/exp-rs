#include "plugins/assembly/domain_feature_flags.h"
#include "plugins/assembly/workbench_component_host.h"

#include <QJsonDocument>
#include <QJsonObject>

#include <iostream>
#include <string>

using namespace sicnu::assembly;

namespace {

int g_assertions = 0;
int g_failures = 0;
int g_cases = 0;

void checkImpl(bool cond, const char *expr, const char *file, int line) {
  ++g_assertions;
  if (!cond) {
    ++g_failures;
    std::cerr << "FAIL [" << file << ":" << line << "] " << expr << "\n";
  }
}

#define CHECK(expr) checkImpl(static_cast<bool>(expr), #expr, __FILE__, __LINE__)

class RecordingSink final : public IUiAssemblySink {
public:
  QString failOnId;
  QStringList mounted;
  QStringList unmounted;

  bool mountComponent(const UiComponentDescriptor &descriptor, QString *errorOut) override {
    if (!failOnId.isEmpty() && descriptor.id == failOnId) {
      if (errorOut)
        *errorOut = QStringLiteral("injected mount failure");
      return false;
    }
    mounted.append(descriptor.id);
    return true;
  }

  void unmountComponent(const QString &componentId) override {
    unmounted.append(componentId);
  }
};

void testCompileFlagsAndRoundTrip() {
  ++g_cases;
  auto reg = DomainFeatureRegistry::fromCompileFlags();
  CHECK(reg.isCompiledIn(FunctionalDomain::Foundation));
  CHECK(reg.isEnabled(FunctionalDomain::Foundation));
  QStringList errs;
  CHECK(reg.validateDependencies(&errs));
  CHECK(errs.isEmpty());

  for (auto d : allFunctionalDomains()) {
    const auto parsed = parseFunctionalDomain(toString(d));
    CHECK(parsed.has_value());
    CHECK(*parsed == d);
    CHECK(!displayName(d).isEmpty());
    CHECK(cmakeFlagName(d).startsWith(QStringLiteral("EXP_RS_ENABLE_")));
  }

  const QJsonDocument doc = QJsonDocument::fromJson(reg.toJsonSummary().toUtf8());
  CHECK(doc.isObject());
  CHECK(doc.object().value(QStringLiteral("schema")).toString() ==
        QStringLiteral("sicnu.feature_flags/1"));
  CHECK(doc.object().value(QStringLiteral("domains")).toObject().size() == 8);
}

void testFeatureDependencyValidation() {
  ++g_cases;
  DomainFeatureRegistry reg;
  QString err;
  CHECK(!reg.setRuntimeEnabled(FunctionalDomain::Foundation, false, &err));
  CHECK(!err.isEmpty());

  // Disabling raster_base while preprocess/classification stay enabled must fail validation.
  CHECK(reg.setRuntimeEnabled(FunctionalDomain::RasterBase, false));
  QStringList errs;
  CHECK(!reg.validateDependencies(&errs));
  CHECK(errs.size() == 2);

  // Disabling preprocess & classification makes vector_only spatial_analysis valid again.
  CHECK(reg.setRuntimeEnabled(FunctionalDomain::Preprocess, false));
  CHECK(reg.setRuntimeEnabled(FunctionalDomain::Classification, false));
  CHECK(reg.validateDependencies(&errs));
  CHECK(errs.isEmpty());

  // Disabling vector_base too invalidates spatial_analysis.
  CHECK(reg.setRuntimeEnabled(FunctionalDomain::VectorBase, false));
  CHECK(!reg.validateDependencies(&errs));
  CHECK(errs.size() == 1);

  // Compiled-out domain cannot be re-enabled at runtime.
  reg.setCompiledInForTesting(FunctionalDomain::Display, false);
  CHECK(!reg.isCompiledIn(FunctionalDomain::Display));
  CHECK(!reg.setRuntimeEnabled(FunctionalDomain::Display, true, &err));
}

void testBuiltinProfiles() {
  ++g_cases;
  const QStringList profiles = {
      QStringLiteral("full"),
      QStringLiteral("headless_science"),
      QStringLiteral("raster_only"),
      QStringLiteral("vector_only"),
      QStringLiteral("classification_focus"),
      QStringLiteral("spatial_focus"),
      QStringLiteral("minimal_foundation"),
  };
  for (const auto &p : profiles) {
    auto reg = DomainFeatureRegistry::fromProfile(p);
    CHECK(reg.has_value());
    CHECK(reg->activeProfile() == p);
    QStringList errs;
    CHECK(reg->validateDependencies(&errs));
  }
  CHECK(!DomainFeatureRegistry::fromProfile(QStringLiteral("does_not_exist")).has_value());
}

void testFullAssemblyAndReverseTeardown() {
  ++g_cases;
  DomainFeatureRegistry reg; // all 8 domains enabled
  UiComponentHost host(reg);
  registerBuiltinWorkbenchDescriptors(host);
  CHECK(host.allComponents().size() == 12);

  RecordingSink sink;
  const AssemblyReport rep = host.assemble(sink, false);
  CHECK(rep.ok);
  CHECK(rep.assembledCount() == 12);
  CHECK(rep.skippedCount() == 0);
  CHECK(sink.mounted.size() == 12);
  // Foundation must mount first; map_canvas before layer_tree; supervised before obia.
  CHECK(rep.assembledOrder.first() == QStringLiteral("workbench.foundation.shell_core"));
  CHECK(rep.assembledOrder.indexOf(QStringLiteral("workbench.display.map_canvas")) <
        rep.assembledOrder.indexOf(QStringLiteral("workbench.display.layer_tree")));
  CHECK(rep.assembledOrder.indexOf(QStringLiteral("workbench.classification.supervised")) <
        rep.assembledOrder.indexOf(QStringLiteral("workbench.classification.obia")));

  const QStringList unmounted = host.teardown(sink);
  CHECK(unmounted.size() == 12);
  CHECK(unmounted.first() == rep.assembledOrder.last());
  CHECK(unmounted.last() == rep.assembledOrder.first());
  CHECK(host.assembledIds().isEmpty());
}

void testFeatureGatingAndHeadlessMode() {
  ++g_cases;
  DomainFeatureRegistry reg;
  reg.setCompiledInForTesting(FunctionalDomain::Display, false);
  reg.setRuntimeEnabled(FunctionalDomain::Classification, false);

  UiComponentHost host(reg);
  registerBuiltinWorkbenchDescriptors(host);

  RecordingSink sink;
  const AssemblyReport rep = host.assemble(sink, false);
  CHECK(rep.ok);
  // 12 total - 2 display - 2 classification = 8 mounted, 4 skipped.
  CHECK(rep.assembledCount() == 8);
  CHECK(rep.skippedCount() == 4);
  CHECK(!rep.assembledOrder.contains(QStringLiteral("workbench.display.layer_tree")));
  CHECK(!rep.assembledOrder.contains(QStringLiteral("workbench.classification.obia")));
  host.teardown(sink);

  // Headless mode mounts only headlessCompatible components (4 of 12 when all domains enabled).
  DomainFeatureRegistry fullReg;
  UiComponentHost headlessHost(fullReg);
  registerBuiltinWorkbenchDescriptors(headlessHost);
  RecordingSink headlessSink;
  const AssemblyReport hRep = headlessHost.assemble(headlessSink, true);
  CHECK(hRep.ok);
  CHECK(hRep.assembledCount() == 4);
  CHECK(hRep.skippedCount() == 8);
}

void testCycleDetectionAndRollback() {
  ++g_cases;
  DomainFeatureRegistry reg;
  UiComponentHost cycleHost(reg);
  CHECK(cycleHost.registerComponent({QStringLiteral("a"), QStringLiteral("A"),
                                     FunctionalDomain::Foundation, UiExtensionSlot::StatusWidget,
                                     {QStringLiteral("b")}, {}, 10, true, QStringLiteral("t")}));
  CHECK(cycleHost.registerComponent({QStringLiteral("b"), QStringLiteral("B"),
                                     FunctionalDomain::Foundation, UiExtensionSlot::StatusWidget,
                                     {QStringLiteral("a")}, {}, 20, true, QStringLiteral("t")}));
  RecordingSink cycleSink;
  const AssemblyReport cRep = cycleHost.assemble(cycleSink, true);
  CHECK(!cRep.ok);
  CHECK(!cRep.errors.isEmpty());
  CHECK(cycleSink.mounted.isEmpty());

  // Rollback test: fail on 3rd component, ensure first 2 are unmounted in reverse order.
  UiComponentHost rbHost(reg);
  CHECK(rbHost.registerComponent({QStringLiteral("c1"), QStringLiteral("C1"),
                                  FunctionalDomain::Foundation, UiExtensionSlot::StatusWidget,
                                  {}, {}, 10, true, QStringLiteral("t")}));
  CHECK(rbHost.registerComponent({QStringLiteral("c2"), QStringLiteral("C2"),
                                  FunctionalDomain::Foundation, UiExtensionSlot::StatusWidget,
                                  {QStringLiteral("c1")}, {}, 20, true, QStringLiteral("t")}));
  CHECK(rbHost.registerComponent({QStringLiteral("c3"), QStringLiteral("C3"),
                                  FunctionalDomain::Foundation, UiExtensionSlot::StatusWidget,
                                  {QStringLiteral("c2")}, {}, 30, true, QStringLiteral("t")}));
  RecordingSink rbSink;
  rbSink.failOnId = QStringLiteral("c3");
  const AssemblyReport rbRep = rbHost.assemble(rbSink, true);
  CHECK(!rbRep.ok);
  CHECK(rbSink.mounted == QStringList({QStringLiteral("c1"), QStringLiteral("c2")}));
  CHECK(rbSink.unmounted == QStringList({QStringLiteral("c2"), QStringLiteral("c1")}));
  CHECK(rbHost.assembledIds().isEmpty());
}

} // namespace

int main() {
  testCompileFlagsAndRoundTrip();
  testFeatureDependencyValidation();
  testBuiltinProfiles();
  testFullAssemblyAndReverseTeardown();
  testFeatureGatingAndHeadlessMode();
  testCycleDetectionAndRollback();

  std::cout << "test_domain_assembly: " << g_assertions << " assertions in " << g_cases
            << " test cases, " << g_failures << " failures\n";
  return g_failures == 0 ? 0 : 1;
}
