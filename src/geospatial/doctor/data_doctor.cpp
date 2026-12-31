/***************************************************************************
  geospatial/doctor/data_doctor.cpp
  Geospatial I/O Foundation 4.0 — read-only structured dataset diagnostics.
  ---------------------------
  Begin                : 2026-09
  Copyright            : (C) 2026 SICNU GEO RS
 ***************************************************************************/

#include "geospatial/doctor/data_doctor.h"

#include "geospatial/doctor/data_doctor_internal.h"
#include "geospatial/crs/grid_descriptor.h"
#include "geospatial/formats/format_profiles.h"
#include "geospatial/gdal_guard.h"
#include "geospatial/remote/remote_identity_token.h"
#include "geospatial/remote/remote_source_validator.h"
#include "geospatial/util/atomic_fs.h"
#include "geospatial/util/resource_uri.h"

#include <gdal.h>

#include <cstring>

namespace sicnu::geo
{
namespace
{

void addFinding( Json::Value &findings, const char *check, const char *severity,
                 const std::string &message, Json::Value detail = Json::Value() )
{
  Json::Value finding;
  finding["check"] = check;
  finding["severity"] = severity;
  finding["message"] = message;
  if ( !detail.isNull() )
    finding["detail"] = detail;
  findings.append( finding );
}

/// Remediation advice for a finding check — ADVICE ONLY: the doctor never
/// executes conversions or mutations itself (auto_fixable stays false).
const char *remediationFor( const std::string &check )
{
  static const struct
  {
    const char *check;
    const char *advice;
  } kRemediations[] = {
    { "readability", "Verify the path and that the file exists; run the doctor again after fixing" },
    { "existence", "Check the path spelling and that the file was not moved or deleted" },
    { "crs", "Declare a CRS for the source, or consume it with an explicit fallback policy "
             "(CrsPolicy::allowDeclaredFallback with a declared fallbackCrs)" },
    { "vector_crs", "Assign the layer CRS in the source, or transform it explicitly (io:vector_convert "
                    "with targetCrs) before analysis" },
    { "geotransform", "Georeference the source (world file, metadata) or consume it with an explicit "
                      "placement contract; the layer refuses to guess placement" },
    { "band_nodata", "Declare a NoData value for floating-point bands so masking is unambiguous" },
    { "overviews", "Run io:build_overviews (e.g. GAUSS, levels 2/4/8/16) to speed up display access" },
    { "product_metadata", "Run the product adapter over the scene sidecars (io:product describe) to "
                          "attach sensor/platform vocabulary" },
    { "remote_access", "Verify network reachability and credentials; the range cache serves only what "
                       "the origin still confirms" },
    { "format_profile", "Consume through the profiled contracts, or re-encode into a certified format "
                        "(see docs/io/certified-formats.md)" },
    { "resampling_risk", "Categorical or palette bands must resample with nearest neighbour; conversions "
                         "and COG production must not average category codes" },
    { "cacheability", "Cache reuse stays disabled for origins without a strong ETag: consume via a cache "
                      "that revalidates (RevalidateOnOpen) or accept change-blind reads explicitly" },
    { "reproducibility", "Remote inputs without a provable identity cannot participate in execution-cache "
                         "reuse; stage the asset or use an origin that serves strong validators" },
    { "multidim_axes", "Multidimensional axes without captured coordinates only support index slices; "
                       "add coordinate variables (CF convention) for value-based selection" },
  };
  for ( const auto &entry : kRemediations )
  {
    if ( check == entry.check )
      return entry.advice;
  }
  return nullptr;
}

bool isRemotePath( const std::string &path )
{
  if ( path.rfind( "/vsi", 0 ) == 0 )
    return true;
  return path.rfind( "http://", 0 ) == 0 || path.rfind( "https://", 0 ) == 0;
}

void doctorSidecars( const std::string &path, Json::Value &findings )
{
  if ( isRemotePath( path ) )
  {
    addFinding( findings, "sidecars", "info", "Sidecars are not checked for remote paths" );
    return;
  }
  std::vector<std::string> present;
  for ( const std::string &sidecar : atomic_fs::sidecarsFor( path ) )
  {
    if ( atomic_fs::fileExists( sidecar ) )
      present.push_back( sidecar );
  }
  if ( present.empty() )
  {
    addFinding( findings, "sidecars", "ok", "No sidecar files present" );
    return;
  }
  Json::Value list( Json::arrayValue );
  for ( const std::string &sidecar : present )
    list.append( sidecar );
  addFinding( findings, "sidecars", "info", "Sidecar files present", list );
}

/// Shared tail of every (partial) report: remediation advice + counts.
void finalizeDoctorReport( DoctorReport &report )
{
  for ( Json::ArrayIndex i = 0; i < report.findings.size(); ++i )
  {
    const Json::Value &finding = report.findings[i];
    const std::string severity = finding["severity"].asString();
    if ( severity != "error" && severity != "warning" )
      continue;
    DoctorRemediation item;
    item.check = finding["check"].asString();
    item.severity = severity;
    const char *advice = remediationFor( item.check );
    item.advice = advice ? advice : "Review this finding manually";
    item.autoFixable = false; // advice only — no destructive auto-conversion
    report.remediation.push_back( item );
  }

  for ( Json::ArrayIndex i = 0; i < report.findings.size(); ++i )
  {
    const std::string severity = report.findings[i]["severity"].asString();
    if ( severity == "error" )
      ++report.errorCount;
    else if ( severity == "warning" )
      ++report.warningCount;
  }
}

} // namespace

// Phase-boundary stop for the batch runner (data_doctor_batch.cpp): a
// cancellation/deadline request is honoured at the doctor's existing section
// boundaries; the partial report leaves finalized, never half-dressed.
#define DOCTOR_CHECKPOINT()                          \
  do                                                 \
  {                                                  \
    if ( control && control->shouldStop() )          \
    {                                                \
      finalizeDoctorReport( report );                \
      return report;                                 \
    }                                                \
  } while ( false )

Json::Value DoctorReport::toJson() const
{
  Json::Value json;
  json["format_version"] = 1;   // legacy consumer compat
  json["doctor_version"] = 2;   // 7.0: sections + remediation
  json["kind"] = "doctor_report";
  json["path"] = path;
  json["dataset_kind"] = kind;
  json["driver"] = driver;
  json["readable"] = readable;
  json["error_count"] = errorCount;
  json["warning_count"] = warningCount;
  json["findings"] = findings;
  json["identity"] = identity;
  json["format"] = format;
  json["grid"] = grid;
  json["remote"] = remote;
  Json::Value remediationJson( Json::arrayValue );
  for ( const DoctorRemediation &item : remediation )
    remediationJson.append( item.toJson() );
  json["remediation"] = remediationJson;
  return json;
}

Json::Value DoctorRemediation::toJson() const
{
  Json::Value json;
  json["check"] = check;
  json["severity"] = severity;
  json["advice"] = advice;
  json["auto_fixable"] = autoFixable;
  return json;
}

Json::Value runInspect( const std::string &path, const InspectOptions &options )
{
  return inspectAny( path, options );
}

DoctorReport runDoctorImpl( const std::string &path, const InspectOptions &options, DoctorRunControl *control )
{
  DoctorReport report;
  report.path = path;
  report.findings = Json::Value( Json::arrayValue ); // a partial report is a well-formed report

  if ( path.empty() )
  {
    addFinding( report.findings, "readability", "error", "Empty path" );
    // EN-16-P3-6: route through the shared tail so the empty-path report
    // carries the same remediation shape as every other (partial) report.
    finalizeDoctorReport( report );
    return report;
  }

  DOCTOR_CHECKPOINT();

  // ── identity (7.0): classification works with or without a dataset ──────
  {
    const ResourceUri uri = ResourceUri::parse( path );
    report.identity["resource_kind"] = resourceKindName( uri.kind );
    report.identity["display_path"] = uri.display();
  }

  // ── readability ──────────────────────────────────────────────────────────
  // A bare network-VSI prefix ("/vsicurl/", "/vsis3/", ...) has no payload.
  // Refuse it before GDALOpenEx: some GDAL builds dereference the empty
  // remainder inside their VSI handler instead of returning CE_Failure.
  const ResourceUri inputUri = ResourceUri::parse( path );
  if ( inputUri.kind == ResourceKind::VsiRemote &&
       ( inputUri.path.empty() || inputUri.path == "/" ) )
  {
    report.readable = false;
    report.kind = "unreadable";
    Json::Value details;
    details["path"] = inputUri.display();
    details["reason"] = "network VSI prefix has no remote payload";
    addFinding( report.findings, "readability", "error",
                "Cannot open dataset: network VSI prefix has no remote payload", details );
    addFinding( report.findings, "existence", "info",
                "Existence is not checked with local filesystem semantics for remote paths" );
    finalizeDoctorReport( report );
    return report;
  }

  Json::Value canonicalJson;
  try
  {
    canonicalJson = inspectAny( path, options );
    report.readable = true;
    addFinding( report.findings, "readability", "ok", "Dataset opens read-only" );
  }
  catch ( const GeoError &error )
  {
    report.readable = false;
    report.kind = "unreadable";
    addFinding( report.findings, "readability", "error", error.what(), error.details() );
    if ( isRemotePath( path ) )
      addFinding( report.findings, "existence", "info", "Existence is not checked with local filesystem semantics for remote paths" );
    else if ( !atomic_fs::fileExists( path ) )
      addFinding( report.findings, "existence", "error", "File does not exist at the given path" );
    // Remediation rides the early exit too — unreadable inputs deserve
    // advice, not a bare failure.
    for ( Json::ArrayIndex i = 0; i < report.findings.size(); ++i )
    {
      const Json::Value &finding = report.findings[i];
      const std::string severity = finding["severity"].asString();
      if ( severity != "error" && severity != "warning" )
        continue;
      DoctorRemediation item;
      item.check = finding["check"].asString();
      item.severity = severity;
      const char *advice = remediationFor( item.check );
      item.advice = advice ? advice : "Review this finding manually";
      item.autoFixable = false;
      report.remediation.push_back( item );
      if ( severity == "error" )
        ++report.errorCount;
      else if ( severity == "warning" )
        ++report.warningCount;
    }
    return report;
  }

  DOCTOR_CHECKPOINT();

  const std::string kind = canonicalJson.get( "kind", "" ).asString();
  report.kind = kind;
  report.driver = canonicalJson.get( "driver", "" ).asString();

  // ── identity (7.0): classification + redacted display form ──────────
  {
    const ResourceUri uri = ResourceUri::parse( path );
    report.identity["resource_kind"] = resourceKindName( uri.kind );
    report.identity["display_path"] = uri.display();
    report.identity["dataset_kind"] = kind;
    report.identity["driver"] = report.driver;
  }

  // ── format capabilities (7.0): one read-only introspection pass ─────
  try
  {
    const ResolvedCapabilities capabilities = resolveDatasetCapabilities( path );
    report.format["capabilities"] = capabilityNames( capabilities.caps ).empty()
                                      ? Json::Value( Json::arrayValue )
                                      : [ &capabilities ] {
                                          Json::Value list( Json::arrayValue );
                                          for ( const std::string &name : capabilityNames( capabilities.caps ) )
                                            list.append( name );
                                          return list;
                                        }();
    report.format["profile"] = capabilities.profileId;
    report.format["driver"] = capabilities.driver;
    report.format["remote"] = capabilities.remote;
    report.format["is_cog"] = capabilities.isCog;
    report.format["notes"] = capabilities.notes;
  }
  catch ( const GeoError &error )
  {
    report.format["unavailable"] = error.what();
  }

  // ── format profile posture ───────────────────────────────────────────────
  const FormatRegistry &registry = FormatRegistry::instance();
  const FormatProfile *profile = registry.profileForPath( path );
  if ( !profile && kind == "raster" && report.driver == "GTiff" )
    profile = registry.find( "GeoTIFF" );
  if ( profile )
  {
    const bool available = registry.driverAvailable( *profile );
    const std::string certification = !available ? "unavailable_in_build"
                                      : profile->certification == Certification::Certified ? "certified"
                                      : profile->certification == Certification::Accessible ? "accessible"
                                                                                            : "unsupported";
    const char *severity = certification == "certified" ? "ok" : "info";
    addFinding( report.findings, "format_profile", severity,
                "Profile " + profile->id + " (" + certification + ")",
                profile->toJson( available ) );
  }
  else
  {
    addFinding( report.findings, "format_profile", "info",
                "No certified profile matches this file type; driver access only" );
  }

  DOCTOR_CHECKPOINT();

  if ( kind == "raster" )
  {
    const RasterMetadata meta = RasterMetadata::fromJson( canonicalJson );

    // ── CRS ──────────────────────────────────────────────────────────
    if ( !meta.crs.valid )
      addFinding( report.findings, "crs", "warning",
                  "No CRS declared — the foundation layer refuses to guess; declare a fallback policy "
                  "explicitly when consuming" );
    else if ( meta.crs.wkt.empty() && meta.crs.authid.empty() )
      addFinding( report.findings, "crs", "error", "CRS block present but empty" );
    else
      addFinding( report.findings, "crs", "ok", "CRS declared",
                  Json::Value( meta.crs.authid.empty() ? meta.crs.wkt.substr( 0, 120 ) : meta.crs.authid ) );
    if ( meta.crs.valid && meta.crs.hasCoordinateEpoch )
      addFinding( report.findings, "coordinate_epoch", "info",
                  "Coordinate epoch " + std::to_string( meta.crs.coordinateEpoch ) );

    // ── georeferencing ───────────────────────────────────────────────
    if ( !meta.hasGeotransform )
      addFinding( report.findings, "geotransform", "warning", "No geotransform; pixel placement unknown" );
    else if ( std::fabs( meta.geotransform[0] ) < 1e-12 && std::fabs( meta.geotransform[3] ) < 1e-12
              && meta.geotransform[1] == 1.0 && meta.geotransform[5] == -1.0 )
      addFinding( report.findings, "geotransform", "warning", "Identity geotransform — likely ungeoreferenced" );
    else
      addFinding( report.findings, "geotransform", "ok", "Geotransform declared" );

    // ── bands ────────────────────────────────────────────────────────
    bool anyNoData = false;
    bool anyScaleOffset = false;
    bool anyRole = false;
    for ( const BandInfo &band : meta.bands )
    {
      // Phase-2 WP A (review R2-4): the budget/cancel stop now reaches inside
      // the per-band section, so wide rasters stop promptly instead of only at
      // the section boundary. The partial report is finalized exactly like at
      // the section checkpoints.
      DOCTOR_CHECKPOINT();
      anyNoData = anyNoData || band.hasNoData;
      anyScaleOffset = anyScaleOffset || band.hasScale || band.hasOffset;
      anyRole = anyRole || !band.role.empty();
      if ( !band.hasNoData && ( band.dtype == "Float32" || band.dtype == "Float64" ) )
        addFinding( report.findings, "band_nodata", "warning",
                    "Band " + std::to_string( band.index ) + " is floating-point without a declared NoData; "
                    "NaN semantics are ambiguous" );
      if ( ( band.hasScale || band.hasOffset ) && !meta.radiometricState.empty() )
        addFinding( report.findings, "radiometric", "info",
                    "Band " + std::to_string( band.index ) + " carries scale/offset with radiometric state "
                      + meta.radiometricState );
      // 8.0: categorical resampling risk — averaging category codes corrupts
      // them; surface the risk wherever a categorical band is declared.
      // EN-16-P3-7: the canonical classifier (grid_descriptor's
      // resamplingCategoryFor) is the single criterion — the inline
      // palette/QA/role heuristic here diverged from it. It classifies a
      // whole dataset, so ask it about THIS band alone: a dataset-level
      // answer repeated per band flagged every band of a mixed raster.
      RasterMetadata bandMeta = meta;
      bandMeta.bands.assign( 1, band );
      if ( resamplingCategoryFor( bandMeta ) == ResamplingCategory::Categorical )
        addFinding( report.findings, "resampling_risk", "warning",
                    "Band " + std::to_string( band.index ) + " is categorical (palette/QA/classification); "
                    "any resampling or COG production must use nearest neighbour" );
    }
    addFinding( report.findings, "nodata", anyNoData ? "ok" : "warning",
                anyNoData ? "NoData declared on at least one band" : "No NoData declared on any band" );
    addFinding( report.findings, "scale_offset", anyScaleOffset ? "ok" : "info",
                anyScaleOffset ? "Scale/offset present (physical values = stored * scale + offset)"
                               : "No scale/offset (stored values are uncalibrated unless product metadata says otherwise)" );
    addFinding( report.findings, "band_roles", anyRole ? "ok" : "info",
                anyRole ? "Band roles declared (SICNU_BAND_ROLE)" : "No band roles declared" );

    // ── overviews for large rasters ──────────────────────────────────
    const bool large = meta.width >= 2048 || meta.height >= 2048;
    if ( large && meta.overviewCount <= 0 )
      addFinding( report.findings, "overviews", "warning",
                  "Large raster without overviews; display access will be slow. Run io:build_overviews." );
    else if ( meta.overviewCount > 0 )
      addFinding( report.findings, "overviews", "ok",
                  std::to_string( meta.overviewCount ) + " overview level(s)" );

    // ── compression / product context ────────────────────────────────
    if ( meta.compression.empty() )
      addFinding( report.findings, "compression", "info", "No compression (raw storage)" );
    if ( !meta.subdatasets.empty() )
      addFinding( report.findings, "subdatasets", "info",
                  std::to_string( meta.subdatasets.size() / 2 ) + " subdataset(s); use the multidim contract "
                  "or subdataset names for access" );
    if ( meta.hasGcps || meta.hasRpc )
      addFinding( report.findings, "georeferencing_extras", "info",
                  meta.hasGcps ? "Ground control points present" : "RPC coefficients present" );
    if ( meta.sensor.empty() && meta.platform.empty() )
      addFinding( report.findings, "product_metadata", "info",
                  "No sensor/platform declared; run a product adapter over sidecars if applicable" );

    // ── grid verdict (7.0): north-up is a special case, never an assumption
    const GridDescriptor descriptor = GridDescriptor::fromMetadata( meta );
    report.grid["kind"] = gridKindName( descriptor.kind );
    report.grid["rotation_degrees"] = descriptor.rotationDegrees;
    report.grid["flipped_x"] = descriptor.flippedX;
    report.grid["flipped_y"] = descriptor.flippedY;
    report.grid["has_gcps"] = descriptor.hasGcps;
    report.grid["has_rpc"] = descriptor.hasRpcs;
    report.grid["resampling_category"] =
      resamplingCategoryName( resamplingCategoryFor( meta ) );
    addFinding( report.findings, "grid_kind", "info",
                std::string( "Placement: " ) + gridKindName( descriptor.kind ) );

    doctorSidecars( path, report.findings );
  }
  else if ( kind == "vector" )
  {
    const VectorMetadata meta = VectorMetadata::fromJson( canonicalJson );
    for ( const VectorLayerInfo &layer : meta.layers )
    {
      // Phase-2 WP A (review R2-4): per-layer stop, same partial-report
      // semantics as the section checkpoints.
      DOCTOR_CHECKPOINT();
      if ( !layer.crs.valid )
        addFinding( report.findings, "vector_crs", "warning",
                    "Layer '" + layer.name + "' has no CRS; the foundation layer refuses to guess" );
      if ( layer.featureCount < 0 )
        addFinding( report.findings, "vector_count", "info",
                    "Layer '" + layer.name + "' has no cheap feature count (scan needed for exact count)" );
      if ( layer.geometryTypeName.empty() || layer.geometryTypeName == "None" )
        addFinding( report.findings, "vector_geometry", "info",
                    "Layer '" + layer.name + "' is geometryless" );
      if ( layer.supportsFastSpatialFilter )
        addFinding( report.findings, "vector_spatial_index", "ok",
                    "Layer '" + layer.name + "' supports fast spatial filtering" );
      else
        addFinding( report.findings, "vector_spatial_index", "info",
                    "Layer '" + layer.name + "' has no fast spatial filter (bbox filters will scan)" );
    }
    doctorSidecars( path, report.findings );
  }
  else if ( kind == "multidimensional" )
  {
    const Json::Value &variables = canonicalJson["variables"];
    addFinding( report.findings, "multidim", "info",
                std::to_string( variables.size() ) + " variable(s); slices are lazy through the multidim contract" );
    // 8.0: axis-capture posture — numeric/string/bounded axes decide whether
    // value-based (coordinate) selection is possible at all.
    const Json::Value &dimensions = canonicalJson["dimensions"];
    Json::Value axes( Json::arrayValue );
    int axesWithNumeric = 0;
    int axesWithString = 0;
    int axesBounded = 0;
    for ( const Json::Value &dim : dimensions )
    {
      // Phase-2 WP A (review R2-4): per-axis stop, same partial-report
      // semantics as the section checkpoints.
      DOCTOR_CHECKPOINT();
      if ( !dim.isObject() )
        continue;
      Json::Value entry;
      entry["name"] = dim.get( "name", "" ).asString();
      if ( dim.get( "has_values", false ).asBool() )
      {
        entry["axis"] = "numeric";
        ++axesWithNumeric;
        if ( dim.get( "values_bounded", false ).asBool() )
        {
          entry["bounded"] = true;
          ++axesBounded;
        }
      }
      else if ( dim.get( "has_string_values", false ).asBool() )
      {
        entry["axis"] = "string";
        ++axesWithString;
        if ( dim.get( "string_values_bounded", false ).asBool() )
        {
          entry["bounded"] = true;
          ++axesBounded;
        }
      }
      else
      {
        entry["axis"] = "none";
      }
      axes.append( entry );
    }
    if ( dimensions.isArray() && !dimensions.empty() )
    {
      addFinding( report.findings, "multidim_axes",
                  axesWithNumeric + axesWithString > 0 ? "ok" : "warning",
                  "Coordinate axes captured: " + std::to_string( axesWithNumeric ) + " numeric, " +
                    std::to_string( axesWithString ) + " string" +
                    ( axesBounded > 0 ? " (some truncated at the capture bound)" : "" ),
                  axes );
    }
    doctorSidecars( path, report.findings );
  }

  DOCTOR_CHECKPOINT();

  // ── remote posture (7.0): bounded validator identity for remote sources ─
  if ( isRemotePath( path ) )
  {
    if ( options.includeRemoteProbe && RemoteSourceValidator::isRemoteUrl( path ) )
    {
      const RemoteSourceValidator validator = RemoteSourceValidator::probe( path );
      report.remote = validator.identity().toJson();
      const bool healthy = validator.identity().state == RemoteSourceState::Fresh ||
                           validator.identity().state == RemoteSourceState::Stale;
      addFinding( report.findings, "remote_access", healthy ? "ok" : "warning",
                  std::string( "Remote identity: " ) + remoteSourceStateName( validator.identity().state ) +
                    ( validator.identity().lastError.empty() ? "" : " (" + validator.identity().lastError + ")" ) );

      // 8.0: cacheability + reproducibility verdicts over the identity.
      // Advice-only: the doctor never mutates cache configuration.
      const RemoteSourceIdentity &identity = validator.identity();
      const bool tokenProvable = identity.freshnessProvable();
      Json::Value cacheability;
      cacheability["strong_etag"] = tokenProvable;
      cacheability["accepts_ranges"] = identity.acceptsRanges;
      cacheability["range_cacheable"] = tokenProvable && identity.acceptsRanges;
      addFinding( report.findings, "cacheability", tokenProvable ? "ok" : "warning",
                  tokenProvable
                    ? std::string( "Origin proves byte-level freshness (strong ETag); range-cache and "
                                   "execution-identity reuse are provable" )
                    : std::string( "Origin identity is weak (no strong ETag); cache reuse stays fail-closed "
                                   "and must never be claimed as freshness" ),
                  cacheability );
      if ( !tokenProvable )
        addFinding( report.findings, "reproducibility", "warning",
                    "Executions over this remote input cannot prove input freshness across runs; "
                    "the execution fingerprint will treat the input as uncacheable" );
    }
    else
      addFinding( report.findings, "remote_access", "info",
                  "Remote path accepted; accessibility was verified by the successful open "
                  "(pass includeRemoteProbe for a bounded identity probe)" );
  }

  // ── remediation (7.0): advice for every error/warning finding ───────────
  finalizeDoctorReport( report );
  return report;
}

DoctorReport runDoctor( const std::string &path, const InspectOptions &options )
{
  return runDoctorImpl( path, options, nullptr );
}


Json::Value gdalCapabilityMatrix()
{
  Json::Value json;
  json["gdal_version"] = GDALVersionInfo( "RELEASE" );
  json["gdal_runtime_name"] = GDALVersionInfo( "--version" );
  ensureGdalRegistered();

  Json::Value formats( Json::arrayValue );
  const FormatRegistry &registry = FormatRegistry::instance();
  for ( const FormatProfile &profile : registry.profiles() )
  {
    // Driver truth first: every declared short name is resolved against
    // THIS build; a profile is "driver_available" only when at least one is.
    Json::Value drivers( Json::arrayValue );
    bool anyAvailable = false;
    bool anyCreate = false;
    bool anyCreateCopy = false;
    bool anyOpen = false;
    for ( const std::string &driverName : profile.driverNames )
    {
      GDALDriverH driver = GDALGetDriverByName( driverName.c_str() );
      if ( driver == nullptr )
        continue;
      anyAvailable = true;
      Json::Value driverJson;
      driverJson["name"] = driverName;
      driverJson["create"] = GDALGetMetadataItem( driver, GDAL_DCAP_CREATE, nullptr ) != nullptr;
      driverJson["create_copy"] = GDALGetMetadataItem( driver, GDAL_DCAP_CREATECOPY, nullptr ) != nullptr;
      driverJson["open"] = GDALGetMetadataItem( driver, GDAL_DCAP_OPEN, nullptr ) != nullptr;
      anyCreate = anyCreate || driverJson["create"].asBool();
      anyCreateCopy = anyCreateCopy || driverJson["create_copy"].asBool();
      anyOpen = anyOpen || driverJson["open"].asBool();
      drivers.append( driverJson );
    }
    Json::Value entry = profile.toJson( anyAvailable );
    entry["drivers"] = drivers;             // live per-driver truth (vs declared names)
    entry["driver_available"] = anyAvailable;
    entry["can_create"] = anyCreate;
    entry["can_create_copy"] = anyCreateCopy;
    entry["can_open"] = anyOpen;
    formats.append( entry );
  }
  json["formats"] = formats;
  return json;
}

} // namespace sicnu::geo
