// src/agent/harness/harness_verification.cpp
#include "harness_verification.h"

#include "verification/result_lattice.h"

#include <gdal_priv.h>
#include <ogrsf_frmts.h>

#include <algorithm>
#include <cmath>
#include <set>

#include <QFileInfo>

namespace sicnu::agent::harness {

namespace {

constexpr int kMaxProbeSamples = 64;          // bounded read grid per dimension
constexpr int kMaxClassProbeUnique = 4096;    // unique-value cap for class checks

void addCheck( std::vector<VerificationCheck> &checks, const std::string &name, bool passed,
               const std::string &code, const std::string &severity = "info",
               Json::Value details = Json::Value() )
{
  VerificationCheck check;
  check.check = name;
  check.passed = passed;
  check.severity = passed ? severity : "error";
  if ( !passed && !code.empty() )
    check.code = code;
  check.details = std::move( details );
  checks.push_back( std::move( check ) );
}

/// Detects a provenance sidecar: <path>.provenance.json (workflow_runtime
/// convention) or a governance derivation record when the asset is registered.
bool provenanceSidecarExists( const std::string &path )
{
  return QFileInfo::exists( QString::fromStdString( path + ".provenance.json" ) );
}

/// Harness 7.0 uncertainty-path convention (mission Area F/G): recipes may
/// declare an uncertainty companion product; the default writer puts it at
/// <path>.uncertainty.json.
bool uncertaintySidecarExists( const std::string &path )
{
  return QFileInfo::exists( QString::fromStdString( path + ".uncertainty.json" ) );
}

Verdict verdictFromChecks( const std::vector<VerificationCheck> &checks )
{
  // Roll-up converged on the shared result lattice (#2319):
  //   empty check list            -> Indeterminate (vacuous truth is not success)
  //   any failed error check      -> Fail (failure dominates)
  //   any failed indeterminate    -> Indeterminate (partial evidence surfaces)
  //   any failed warning          -> PassWithWarnings
  //   else                        -> Pass
  // The lattice algebra itself lives in verification/result_lattice.h; the
  // severity-to-lattice mapping below is this module's side of the contract.
  bool anyError = false;
  bool anyWarning = false;
  bool anyIndeterminate = false;
  for ( const VerificationCheck &check : checks )
  {
    if ( check.passed )
      continue;
    if ( check.severity == "error" )
      anyError = true;
    else if ( check.severity == "indeterminate" )
      anyIndeterminate = true;
    else if ( check.severity == "warning" || check.severity == "info" )
      anyWarning = true;
    else
      // Lattice rule 3 (#2319): a severity outside the closed vocabulary —
      // typo or future drift — is unknown evidence, never a silent warning.
      anyIndeterminate = true;
  }
  if ( checks.empty() )
    return Verdict::Indeterminate;
  if ( anyError )
    return Verdict::Fail;
  if ( anyIndeterminate )
    return Verdict::Indeterminate;
  return anyWarning ? Verdict::PassWithWarnings : Verdict::Pass;
}

std::string inferKind( const std::string &path )
{
  const QString lowered =
    QString::fromStdString( path ).toLower();
  if ( lowered.endsWith( QStringLiteral( ".gpkg" ) ) ||
       lowered.endsWith( QStringLiteral( ".shp" ) ) ||
       lowered.endsWith( QStringLiteral( ".geojson" ) ) )
    return "vector";
  return "raster";
}

} // namespace

std::string verdictToString( Verdict verdict )
{
  switch ( verdict )
  {
    case Verdict::Pass:
      return "pass";
    case Verdict::PassWithWarnings:
      return "pass_with_warnings";
    case Verdict::Fail:
      return "fail";
    case Verdict::Indeterminate:
      return "indeterminate";
  }
  return "indeterminate";
}

const char *verdictToStringWire( Verdict verdict )
{
  switch ( verdict )
  {
    case Verdict::Pass:
      return "PASS";
    case Verdict::PassWithWarnings:
      return "PASS_WITH_WARNINGS";
    case Verdict::Fail:
      return "FAIL";
    case Verdict::Indeterminate:
      return "INDETERMINATE";
  }
  return "INDETERMINATE";
}

Json::Value ArtifactVerification::toJson() const
{
  Json::Value v( Json::objectValue );
  v["path"] = path;
  v["kind"] = kind;
  v["verdict"] = verdictToStringWire( verdict );
  Json::Value arr( Json::arrayValue );
  for ( const VerificationCheck &check : checks )
  {
    Json::Value entry( Json::objectValue );
    entry["check"] = check.check;
    entry["passed"] = check.passed;
    entry["severity"] = check.severity;
    if ( !check.code.empty() )
      entry["code"] = check.code;
    if ( check.details.isObject() && !check.details.empty() )
      entry["details"] = check.details;
    arr.append( entry );
  }
  v["checks"] = arr;
  return v;
}

ArtifactVerification verifyArtifact( const std::string &path,
                                     const VerificationExpectations &expectations )
{
  ArtifactVerification result;
  result.path = path;
  result.kind = expectations.kind.empty() ? inferKind( path ) : expectations.kind;

  const QString qpath = QString::fromStdString( path );
  if ( path.empty() )
  {
    addCheck( result.checks, "artifact_exists", false, error_codes::kOutputInvalid );
    result.verdict = Verdict::Fail;
    return result;
  }
  addCheck( result.checks, "artifact_exists", QFileInfo::exists( qpath ),
            error_codes::kOutputInvalid );

  if ( result.kind == "vector" )
  {
    OGRRegisterAll();
    // GDAL_OF_UNIQUE (X-EN-01-F03): the artifact may already be open through
    // a QGIS layer's shared handle; a plain read-only open can return that
    // shared dataset, which the render thread may be using concurrently.
    std::unique_ptr<GDALDataset> ds(
      GDALDataset::Open( qpath.toUtf8().constData(), GDAL_OF_VECTOR | GDAL_OF_UNIQUE ) );
    const bool opened = ds != nullptr;
    addCheck( result.checks, "opens", opened, error_codes::kOutputInvalid );
    if ( opened )
    {
      OGRLayer *layer = ds->GetLayer( 0 );
      const bool hasLayer = layer != nullptr;
      addCheck( result.checks, "layer_present", hasLayer, error_codes::kOutputInvalid );
      if ( hasLayer )
      {
        const long long count = static_cast<long long>( layer->GetFeatureCount( FALSE ) );
        Json::Value details;
        details["feature_count"] = static_cast<Json::Int64>( count );
        const bool nonEmpty = !expectations.requireNonEmpty || count > 0;
        addCheck( result.checks, "non_empty", nonEmpty, error_codes::kOutputInvalid,
                  "info", details );
        const OGRSpatialReference *srs = layer->GetSpatialRef();
        addCheck( result.checks, "crs_present", srs != nullptr, error_codes::kOutputInvalid );
        if ( srs && !expectations.crs.empty() )
        {
          const char *authorityName = srs->GetAuthorityName( nullptr );
          const char *authorityCode = srs->GetAuthorityCode( nullptr );
          const std::string found = authorityName && authorityCode
                                      ? std::string( authorityName ) + ":" + authorityCode
                                      : std::string();
          addCheck( result.checks, "crs_matches", found == expectations.crs,
                    error_codes::kCrsMismatch );
        }
      }
    }
  }
  else
  {
    static const bool kDrivers = [] { GDALAllRegister(); return true; }();
    ( void )kDrivers;
    std::unique_ptr<GDALDataset> ds(
      GDALDataset::Open( qpath.toUtf8().constData(), GDAL_OF_RASTER | GDAL_OF_UNIQUE ) );
    const bool opened = ds != nullptr;
    addCheck( result.checks, "opens", opened, error_codes::kOutputInvalid );
    if ( opened )
    {
      Json::Value dims;
      dims["width"] = ds->GetRasterXSize();
      dims["height"] = ds->GetRasterYSize();
      const bool dimsOk = ds->GetRasterXSize() > 0 && ds->GetRasterYSize() > 0 &&
                          ds->GetRasterCount() > 0;
      addCheck( result.checks, "dimensions", dimsOk, error_codes::kOutputInvalid, "info", dims );

      // Harness 8.0 (Area G): declared band-count expectation. Multimodal and
      // classified chains break silently when a producer drops bands.
      if ( expectations.expectedBandCount > 0 )
      {
        Json::Value bands;
        bands["expected"] = expectations.expectedBandCount;
        bands["found"] = ds->GetRasterCount();
        addCheck( result.checks, "band_count_matches",
                  ds->GetRasterCount() == expectations.expectedBandCount,
                  error_codes::kOutputInvalid, "info", bands );
      }

      if ( expectations.width )
        addCheck( result.checks, "width_matches",
                  expectations.width == ds->GetRasterXSize(), error_codes::kGridMismatch );
      if ( expectations.height )
        addCheck( result.checks, "height_matches",
                  expectations.height == ds->GetRasterYSize(), error_codes::kGridMismatch );

      const char *proj = ds->GetProjectionRef();
      const bool crsPresent = proj && *proj;
      addCheck( result.checks, "crs_present", crsPresent, error_codes::kOutputInvalid );
      if ( crsPresent && !expectations.crs.empty() )
      {
        std::string projection = proj;
        OGRSpatialReference srs;
        srs.importFromWkt( projection.c_str() );
        const char *code = srs.GetAuthorityCode( nullptr );
        const char *name = srs.GetAuthorityName( nullptr );
        const std::string found =
          ( name && code ) ? std::string( name ) + ":" + code : std::string();
        Json::Value details;
        details["expected"] = expectations.crs;
        details["found"] = found;
        addCheck( result.checks, "crs_matches", found == expectations.crs,
                  error_codes::kCrsMismatch, "info", details );
      }

      // Harness 7.0 (Area F): expected-extent coverage. The output extent
      // (geotransform) must cover the declared AOI rectangle; a shortfall
      // means the product does not answer the question it was run for.
      if ( expectations.expectedExtent.isObject() &&
           expectations.expectedExtent.isMember( "xmin" ) )
      {
        // R4 (type confusion): the declared AOI rectangle is caller data.
        // A non-numeric member is a structural lie — report it as an honest
        // failing check instead of throwing on asDouble().
        auto numericMember = []( const Json::Value &doc, const char *key ) {
          return doc.isMember( key ) && doc[key].isNumeric();
        };
        if ( !numericMember( expectations.expectedExtent, "xmin" ) ||
             !numericMember( expectations.expectedExtent, "ymin" ) ||
             !numericMember( expectations.expectedExtent, "xmax" ) ||
             !numericMember( expectations.expectedExtent, "ymax" ) )
        {
          VerificationCheck check;
          check.check = "extent_covers_aoi";
          check.passed = false;
          check.severity = "error";
          check.code = error_codes::kOutputInvalid;
          check.details["reason"] = "expected_extent members must be numeric";
          result.checks.push_back( std::move( check ) );
          result.verdict = verdictFromChecks( result.checks );
          return result;
        }
        double gt[6] = { 0, 1, 0, 0, 0, 1 };
        const bool hasTransform = ds->GetGeoTransform( gt ) == CE_None;
        const bool extentUsable = hasTransform && gt[2] == 0 && gt[4] == 0;
        if ( extentUsable )
        {
          const double xmin = gt[0];
          const double ymax = gt[3];
          const double xmax = gt[0] + gt[1] * ds->GetRasterXSize();
          const double ymin = gt[3] + gt[5] * ds->GetRasterYSize();
          const double aoiXmin = expectations.expectedExtent.get( "xmin", 0 ).asDouble();
          const double aoiYmin = expectations.expectedExtent.get( "ymin", 0 ).asDouble();
          const double aoiXmax = expectations.expectedExtent.get( "xmax", 0 ).asDouble();
          const double aoiYmax = expectations.expectedExtent.get( "ymax", 0 ).asDouble();
          constexpr double kEpsilon = 1e-6;
          Json::Value details;
          details["output"] = [ = ] {
            Json::Value v( Json::arrayValue );
            v.append( xmin ); v.append( ymin ); v.append( xmax ); v.append( ymax );
            return v;
          }();
          details["expected"] = expectations.expectedExtent;
          const bool covers = xmin <= aoiXmin + kEpsilon && ymin <= aoiYmin + kEpsilon &&
                              xmax >= aoiXmax - kEpsilon && ymax >= aoiYmax - kEpsilon;
          addCheck( result.checks, "extent_covers_aoi", covers,
                    error_codes::kOutputInvalid, "info", details );
        }
        else
        {
          // Coverage is NOT VERIFIABLE here, not wrong: the check rides as
          // an honest warning (built directly — addCheck escalates every
          // failed check to error severity, which would turn an
          // unverifiable extent into a false FAIL).
          VerificationCheck check;
          check.check = "extent_covers_aoi";
          check.passed = false;
          check.severity = "warning";
          check.code = error_codes::kOutputInvalid;
          check.details["reason"] = "rotated or missing geotransform; coverage not verifiable";
          result.checks.push_back( std::move( check ) );
        }
      }

      // Bounded sample statistics over band 1: finite + NoData fractions.
      GDALRasterBand *band = ds->GetRasterBand( 1 );
      if ( band )
      {
        const int width = ds->GetRasterXSize();
        const int height = ds->GetRasterYSize();
        const int stepX = std::max( 1, width / kMaxProbeSamples );
        const int stepY = std::max( 1, height / kMaxProbeSamples );
        const int samplesX = std::min( width, kMaxProbeSamples );
        const int samplesY = std::min( height, kMaxProbeSamples );
        std::vector<float> buffer( static_cast<size_t>( samplesX ) * samplesY );
        const CPLErr err = band->RasterIO( GF_Read, 0, 0, width, height, buffer.data(),
                                           samplesX, samplesY, GDT_Float32, 0,
                                           sizeof( float ) * samplesX );
        if ( err == CE_None )
        {
          int hasNoData = 0;
          const double noData = band->GetNoDataValue( &hasNoData );
          long long total = 0;
          long long finite = 0;
          long long nodata = 0;
          std::set<float> unique; // bounded class-domain probe
          bool uniqueOverflow = false;
          for ( float value : buffer )
          {
            ++total;
            if ( std::isfinite( value ) )
              ++finite;
            const bool isNoDataValue = hasNoData &&
              ( std::isnan( noData ) ? std::isnan( value )
                                    : std::fabs( value - static_cast<float>( noData ) ) < 1e-6 );
            if ( isNoDataValue )
              ++nodata;
            if ( !uniqueOverflow )
            {
              // Saturation IS overflow (#2319): the probe grid caps at
              // kMaxProbeSamples^2 samples, which equals kMaxClassProbeUnique,
              // so a strict-greater trigger can never fire — the overflow
              // branch was dead code and continuous rasters fell through to
              // hard error comparison instead of the honest indeterminate.
              // A probe that reaches its ceiling cannot distinguish a
              // complete enumeration from a truncated one: that is exactly
              // the lattice's partial-evidence state.
              if ( static_cast<int>( unique.size() ) < kMaxClassProbeUnique )
                unique.insert( value );
              if ( static_cast<int>( unique.size() ) >= kMaxClassProbeUnique )
                uniqueOverflow = true;
            }
          }
          const double finiteFraction = total ? static_cast<double>( finite ) / total : 0.0;
          const double noDataFraction = total ? static_cast<double>( nodata ) / total : 0.0;
          Json::Value fractions;
          fractions["finite_fraction"] = finiteFraction;
          fractions["nodata_fraction"] = noDataFraction;
          fractions["sampled"] = static_cast<Json::Int64>( total );
          addCheck( result.checks, "finite_fraction",
                    finiteFraction >= expectations.minFiniteFraction,
                    error_codes::kOutputInvalid, "info", fractions );
          addCheck( result.checks, "nodata_fraction",
                    noDataFraction <= expectations.maxNodataFraction,
                    error_codes::kOutputInvalid, "info", fractions );

          // R4 residual (#1395, agent-harness-r4 review #15): a non-numeric
          // member in the declared class domain is a structural lie by the
          // CALLER. Letting it reach the probe comparison reports it as
          // "unexpected_value" — the raster is blamed for the plan's own
          // mistake. Reject the declaration instead: one honest failing check
          // that names the contract, never a throw on asDouble().
          const bool classDomainDeclared = expectations.classValues.isArray()
                                           && !expectations.classValues.empty()
                                           && expectations.classValues.size() <= kMaxClassProbeUnique;
          const bool classDomainTypeConfused =
            classDomainDeclared
            && std::any_of( expectations.classValues.begin(),
                            expectations.classValues.end(),
                            []( const Json::Value &allowed ) {
                              return !allowed.isNumeric();
                            } );
          if ( classDomainTypeConfused )
          {
            Json::Value details;
            details["reason"] = "class_values members must be numeric";
            details["declared"] = expectations.classValues;
            addCheck( result.checks, "class_values", false, error_codes::kOutputInvalid,
                      "error", details );
          }
          else if ( classDomainDeclared && uniqueOverflow )
          {
            // More distinct values than the bounded probe means the output is
            // almost certainly continuous-valued rather than a class raster.
            // Do not silently skip the declared domain — and do not call it a
            // warning either: the evidence needed for a verdict is absent, so
            // this is the lattice's Indeterminate state (#2319), surfaced as
            // the "indeterminate" severity that verdictFromChecks rolls up.
            VerificationCheck check;
            check.check = "class_values";
            check.passed = false;
            check.severity = "indeterminate";
            check.code = error_codes::kOutputInvalid;
            check.details["reason"] =
              "class-domain verification exceeded the bounded unique-value probe";
            check.details["unique_probe_bound"] = kMaxClassProbeUnique;
            result.checks.push_back( std::move( check ) );
          }
          else if ( classDomainDeclared && !uniqueOverflow )
          {
            bool allKnown = true;
            for ( double value : unique )
            {
              // R4 (type confusion): a numeric member that cannot be reached
              // never matches a probed value — compare on the documented
              // tolerance only.
              const bool found = std::any_of(
                expectations.classValues.begin(), expectations.classValues.end(),
                [ value ]( const Json::Value &allowed ) {
                  if ( !allowed.isNumeric() )
                    return false;
                  return std::fabs( allowed.asDouble() - value ) < 1e-6;
                } );
              if ( !found )
              {
                Json::Value details;
                details["unexpected_value"] = value;
                addCheck( result.checks, "class_values", false, error_codes::kOutputInvalid,
                          "error", details );
                allKnown = false;
                break;
              }
            }
            if ( allKnown )
              addCheck( result.checks, "class_values", true, "" );
          }
        }
        else
        {
          addCheck( result.checks, "sample_read", false, error_codes::kOutputInvalid );
        }
      }
    }
  }

  // Provenance/uncertainty presence are ADVISORY: addCheck escalates any
  // failed check to error severity, which would turn a missing sidecar into
  // a FAIL for an otherwise valid product (no codepath writes these sidecars
  // yet — adversarial review F1). They are recorded as honest failing
  // checks with warning severity so the verdict degrades to
  // PASS_WITH_WARNINGS, never a false FAIL and never a silent pass.
  const auto advisoryCheck = [ & ]( const std::string &name, bool present ) {
    VerificationCheck check;
    check.check = name;
    check.passed = present;
    check.severity = "warning";
    if ( !present )
      check.code = error_codes::kOutputInvalid;
    result.checks.push_back( std::move( check ) );
  };
  if ( expectations.requireProvenance )
    advisoryCheck( "provenance_present", provenanceSidecarExists( path ) );
  if ( expectations.requireUncertainty )
    advisoryCheck( "uncertainty_present", uncertaintySidecarExists( path ) );

  result.verdict = verdictFromChecks( result.checks );
  return result;
}

Verdict aggregateVerdict( const std::vector<ArtifactVerification> &artifacts )
{
  // Roll-up converged on the shared result lattice (#2319). The lattice owns
  // the Fail/Indeterminate backbone — empty artifact list included: a run
  // that verified nothing is Indeterminate, never a vacuous Pass. The
  // warning tier is this module's own refinement, applied after the lattice
  // has spoken: a PassWithWarnings artifact is a pass-tier lattice input.
  using sicnu::verification::LatticeVerdict;
  using sicnu::verification::latticeCombine;
  std::vector<LatticeVerdict> latticeInputs;
  latticeInputs.reserve( artifacts.size() );
  bool anyWarning = false;
  for ( const ArtifactVerification &artifact : artifacts )
  {
    switch ( artifact.verdict )
    {
      case Verdict::Fail:
        latticeInputs.push_back( LatticeVerdict::Fail );
        break;
      case Verdict::Indeterminate:
        latticeInputs.push_back( LatticeVerdict::Indeterminate );
        break;
      case Verdict::PassWithWarnings:
        anyWarning = true;
        latticeInputs.push_back( LatticeVerdict::Pass );
        break;
      case Verdict::Pass:
        latticeInputs.push_back( LatticeVerdict::Pass );
        break;
    }
  }
  const LatticeVerdict combined =
    latticeCombine( latticeInputs.begin(), latticeInputs.end() );
  if ( combined == LatticeVerdict::Fail )
    return Verdict::Fail;
  if ( combined == LatticeVerdict::Indeterminate )
    return Verdict::Indeterminate;
  return anyWarning ? Verdict::PassWithWarnings : Verdict::Pass;
}

void appendCheck( ArtifactVerification &artifact, VerificationCheck check )
{
  artifact.checks.push_back( std::move( check ) );
  artifact.verdict = verdictFromChecks( artifact.checks );
}

} // namespace sicnu::agent::harness
