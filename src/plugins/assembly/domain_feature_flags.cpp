#include "plugins/assembly/domain_feature_flags.h"
#include "sicnu_feature_flags.h"

#include <QJsonDocument>
#include <QJsonObject>

namespace sicnu::assembly {

QString toString(FunctionalDomain domain) {
  switch (domain) {
  case FunctionalDomain::Foundation:
    return QStringLiteral("foundation");
  case FunctionalDomain::Display:
    return QStringLiteral("display");
  case FunctionalDomain::RasterBase:
    return QStringLiteral("raster_base");
  case FunctionalDomain::VectorBase:
    return QStringLiteral("vector_base");
  case FunctionalDomain::Preprocess:
    return QStringLiteral("preprocess");
  case FunctionalDomain::Classification:
    return QStringLiteral("classification");
  case FunctionalDomain::SpatialAnalysis:
    return QStringLiteral("spatial_analysis");
  case FunctionalDomain::Extension:
    return QStringLiteral("extension");
  }
  return QStringLiteral("foundation");
}

QString displayName(FunctionalDomain domain) {
  switch (domain) {
  case FunctionalDomain::Foundation:
    return QStringLiteral("Foundation");
  case FunctionalDomain::Display:
    return QStringLiteral("Display & Rendering");
  case FunctionalDomain::RasterBase:
    return QStringLiteral("Raster Base");
  case FunctionalDomain::VectorBase:
    return QStringLiteral("Vector Base & Remote Map");
  case FunctionalDomain::Preprocess:
    return QStringLiteral("Remote Sensing Preprocess");
  case FunctionalDomain::Classification:
    return QStringLiteral("Classification & OBIA");
  case FunctionalDomain::SpatialAnalysis:
    return QStringLiteral("Spatial Analysis & Workflow");
  case FunctionalDomain::Extension:
    return QStringLiteral("Optional Extensions");
  }
  return QStringLiteral("Foundation");
}

QString cmakeFlagName(FunctionalDomain domain) {
  switch (domain) {
  case FunctionalDomain::Foundation:
    return QStringLiteral("EXP_RS_ENABLE_FOUNDATION");
  case FunctionalDomain::Display:
    return QStringLiteral("EXP_RS_ENABLE_DISPLAY");
  case FunctionalDomain::RasterBase:
    return QStringLiteral("EXP_RS_ENABLE_RASTER_BASE");
  case FunctionalDomain::VectorBase:
    return QStringLiteral("EXP_RS_ENABLE_VECTOR_BASE");
  case FunctionalDomain::Preprocess:
    return QStringLiteral("EXP_RS_ENABLE_PREPROCESS");
  case FunctionalDomain::Classification:
    return QStringLiteral("EXP_RS_ENABLE_CLASSIFICATION");
  case FunctionalDomain::SpatialAnalysis:
    return QStringLiteral("EXP_RS_ENABLE_SPATIAL_ANALYSIS");
  case FunctionalDomain::Extension:
    return QStringLiteral("EXP_RS_ENABLE_EXTENSIONS");
  }
  return QStringLiteral("EXP_RS_ENABLE_FOUNDATION");
}

std::optional<FunctionalDomain> parseFunctionalDomain(const QString &text) {
  const QString norm = text.trimmed().toLower();
  if (norm == QLatin1String("foundation"))
    return FunctionalDomain::Foundation;
  if (norm == QLatin1String("display"))
    return FunctionalDomain::Display;
  if (norm == QLatin1String("raster_base") || norm == QLatin1String("rasterbase"))
    return FunctionalDomain::RasterBase;
  if (norm == QLatin1String("vector_base") || norm == QLatin1String("vectorbase"))
    return FunctionalDomain::VectorBase;
  if (norm == QLatin1String("preprocess"))
    return FunctionalDomain::Preprocess;
  if (norm == QLatin1String("classification"))
    return FunctionalDomain::Classification;
  if (norm == QLatin1String("spatial_analysis") || norm == QLatin1String("spatialanalysis"))
    return FunctionalDomain::SpatialAnalysis;
  if (norm == QLatin1String("extension") || norm == QLatin1String("extensions"))
    return FunctionalDomain::Extension;
  return std::nullopt;
}

DomainFeatureRegistry::DomainFeatureRegistry() {
  m_compiledIn.fill(true);
  m_runtimeEnabled.fill(true);
}

DomainFeatureRegistry DomainFeatureRegistry::fromCompileFlags() {
  DomainFeatureRegistry reg;
  reg.m_profile = QStringLiteral(EXP_RS_ACTIVE_DOMAIN_PROFILE);
  reg.m_compiledIn[indexOf(FunctionalDomain::Foundation)] = (EXP_RS_FEATURE_FOUNDATION != 0);
  reg.m_compiledIn[indexOf(FunctionalDomain::Display)] = (EXP_RS_FEATURE_DISPLAY != 0);
  reg.m_compiledIn[indexOf(FunctionalDomain::RasterBase)] = (EXP_RS_FEATURE_RASTER_BASE != 0);
  reg.m_compiledIn[indexOf(FunctionalDomain::VectorBase)] = (EXP_RS_FEATURE_VECTOR_BASE != 0);
  reg.m_compiledIn[indexOf(FunctionalDomain::Preprocess)] = (EXP_RS_FEATURE_PREPROCESS != 0);
  reg.m_compiledIn[indexOf(FunctionalDomain::Classification)] = (EXP_RS_FEATURE_CLASSIFICATION != 0);
  reg.m_compiledIn[indexOf(FunctionalDomain::SpatialAnalysis)] = (EXP_RS_FEATURE_SPATIAL_ANALYSIS != 0);
  reg.m_compiledIn[indexOf(FunctionalDomain::Extension)] = (EXP_RS_FEATURE_EXTENSIONS != 0);
  reg.m_runtimeEnabled = reg.m_compiledIn;
  return reg;
}

std::optional<DomainFeatureRegistry> DomainFeatureRegistry::fromProfile(const QString &profileName) {
  DomainFeatureRegistry reg = fromCompileFlags();
  const QString p = profileName.trimmed().toLower();
  reg.m_runtimeEnabled.fill(true);

  if (p == QLatin1String("full")) {
    // Keep all compiled-in domains enabled.
  } else if (p == QLatin1String("headless_science")) {
    reg.m_runtimeEnabled[indexOf(FunctionalDomain::Display)] = false;
  } else if (p == QLatin1String("raster_only")) {
    reg.m_runtimeEnabled[indexOf(FunctionalDomain::VectorBase)] = false;
    reg.m_runtimeEnabled[indexOf(FunctionalDomain::Classification)] = false;
    reg.m_runtimeEnabled[indexOf(FunctionalDomain::SpatialAnalysis)] = false;
    reg.m_runtimeEnabled[indexOf(FunctionalDomain::Extension)] = false;
  } else if (p == QLatin1String("vector_only")) {
    reg.m_runtimeEnabled[indexOf(FunctionalDomain::RasterBase)] = false;
    reg.m_runtimeEnabled[indexOf(FunctionalDomain::Preprocess)] = false;
    reg.m_runtimeEnabled[indexOf(FunctionalDomain::Classification)] = false;
    reg.m_runtimeEnabled[indexOf(FunctionalDomain::Extension)] = false;
  } else if (p == QLatin1String("classification_focus")) {
    reg.m_runtimeEnabled[indexOf(FunctionalDomain::VectorBase)] = false;
    reg.m_runtimeEnabled[indexOf(FunctionalDomain::SpatialAnalysis)] = false;
    reg.m_runtimeEnabled[indexOf(FunctionalDomain::Extension)] = false;
  } else if (p == QLatin1String("spatial_focus")) {
    reg.m_runtimeEnabled[indexOf(FunctionalDomain::Preprocess)] = false;
    reg.m_runtimeEnabled[indexOf(FunctionalDomain::Classification)] = false;
    reg.m_runtimeEnabled[indexOf(FunctionalDomain::Extension)] = false;
  } else if (p == QLatin1String("minimal_foundation")) {
    for (auto d : allFunctionalDomains()) {
      reg.m_runtimeEnabled[indexOf(d)] = (d == FunctionalDomain::Foundation);
    }
  } else {
    return std::nullopt;
  }

  // Never mark a compiled-out domain as runtime-enabled.
  for (std::size_t i = 0; i < 8; ++i) {
    reg.m_runtimeEnabled[i] = reg.m_runtimeEnabled[i] && reg.m_compiledIn[i];
  }
  reg.m_profile = p;
  return reg;
}

bool DomainFeatureRegistry::isCompiledIn(FunctionalDomain domain) const noexcept {
  return m_compiledIn[indexOf(domain)];
}

bool DomainFeatureRegistry::isRuntimeEnabled(FunctionalDomain domain) const noexcept {
  return m_runtimeEnabled[indexOf(domain)];
}

bool DomainFeatureRegistry::isEnabled(FunctionalDomain domain) const noexcept {
  return m_compiledIn[indexOf(domain)] && m_runtimeEnabled[indexOf(domain)];
}

bool DomainFeatureRegistry::setRuntimeEnabled(FunctionalDomain domain, bool enabled,
                                              QString *errorOut) {
  if (domain == FunctionalDomain::Foundation && !enabled) {
    if (errorOut)
      *errorOut = QStringLiteral("Foundation domain cannot be disabled");
    return false;
  }
  if (enabled && !m_compiledIn[indexOf(domain)]) {
    if (errorOut) {
      *errorOut = QStringLiteral("Cannot enable domain '%1': %2 was compiled OFF")
                      .arg(toString(domain), cmakeFlagName(domain));
    }
    return false;
  }
  m_runtimeEnabled[indexOf(domain)] = enabled;
  return true;
}

void DomainFeatureRegistry::setCompiledInForTesting(FunctionalDomain domain, bool compiledIn) {
  m_compiledIn[indexOf(domain)] = compiledIn;
  if (!compiledIn) {
    m_runtimeEnabled[indexOf(domain)] = false;
  }
}

bool DomainFeatureRegistry::validateDependencies(QStringList *errorsOut) const {
  QStringList errs;
  if (!isEnabled(FunctionalDomain::Foundation)) {
    errs << QStringLiteral("foundation must be enabled");
  }
  if (isEnabled(FunctionalDomain::Preprocess) && !isEnabled(FunctionalDomain::RasterBase)) {
    errs << QStringLiteral("preprocess requires raster_base");
  }
  if (isEnabled(FunctionalDomain::Classification) && !isEnabled(FunctionalDomain::RasterBase)) {
    errs << QStringLiteral("classification requires raster_base");
  }
  if (isEnabled(FunctionalDomain::SpatialAnalysis) &&
      !(isEnabled(FunctionalDomain::RasterBase) || isEnabled(FunctionalDomain::VectorBase))) {
    errs << QStringLiteral("spatial_analysis requires raster_base or vector_base");
  }
  if (errorsOut) {
    *errorsOut = errs;
  }
  return errs.isEmpty();
}

QVector<DomainFeatureStatus> DomainFeatureRegistry::allStatuses() const {
  QVector<DomainFeatureStatus> out;
  out.reserve(8);
  for (auto d : allFunctionalDomains()) {
    DomainFeatureStatus s;
    s.domain = d;
    s.flagName = cmakeFlagName(d);
    s.compiledIn = isCompiledIn(d);
    s.runtimeEnabled = isRuntimeEnabled(d);
    switch (d) {
    case FunctionalDomain::Preprocess:
    case FunctionalDomain::Classification:
      s.requiredDomains = {QStringLiteral("foundation"), QStringLiteral("raster_base")};
      break;
    case FunctionalDomain::SpatialAnalysis:
      s.requiredDomains = {QStringLiteral("foundation"), QStringLiteral("raster_base|vector_base")};
      break;
    case FunctionalDomain::Foundation:
      s.requiredDomains = {};
      break;
    default:
      s.requiredDomains = {QStringLiteral("foundation")};
      break;
    }
    out.push_back(std::move(s));
  }
  return out;
}

QString DomainFeatureRegistry::toJsonSummary() const {
  QJsonObject domainsObj;
  for (const auto &s : allStatuses()) {
    QJsonObject item;
    item.insert(QStringLiteral("flag"), s.flagName);
    item.insert(QStringLiteral("compiled_in"), s.compiledIn);
    item.insert(QStringLiteral("runtime_enabled"), s.runtimeEnabled);
    item.insert(QStringLiteral("active"), s.isActive());
    domainsObj.insert(toString(s.domain), item);
  }
  QJsonObject root;
  root.insert(QStringLiteral("schema"), QStringLiteral("sicnu.feature_flags/1"));
  root.insert(QStringLiteral("profile"), m_profile);
  root.insert(QStringLiteral("domains"), domainsObj);
  return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

} // namespace sicnu::assembly
