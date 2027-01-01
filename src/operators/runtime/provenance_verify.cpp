// src/operators/runtime/provenance_verify.cpp — consumer-side provenance
// verification (see the header for the contract).
#include "platform/jsonio.h"
#include "operators/runtime/provenance_verify.h"

#include "operators/framework/model_readiness.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/runtime/model_execution_service.h"

#include <gdal.h>
#include <gdal_priv.h>

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QString>

#include <json/json.h>

#include <memory>

namespace sicnu::operators::runtime {

namespace {

/// Opens the published product read-only and checks the recorded output
/// grid (width/height/bands) against the real raster.
/// Returns: 0 = geometry agrees (or nothing recorded), 1 = mismatch
/// (evidence filled), 2 = wrong-typed recorded fields (sidecar malformed).
int gridMismatchEvidence( const QString &productPath, const Json::Value &prov,
                          std::string *evidenceOut )
{
  const Json::Value &output = prov["output"];
  if ( !output.isObject() )
    return 0; // nothing recorded — nothing to contradict (truthful-empty 8.0 docs)
  // #1186: ensemble detection VECTOR products record format "vector" with
  // width/height 0 — never GDALOpen them as rasters (false GridMismatch).
  if ( output.isMember( "format" ) && output["format"].isString()
       && output["format"].asString() == "vector" )
    return 0;
  // Wrong-typed fields are MalformedSidecar evidence, never exceptions
  // (the "never throws" contract). Tri-state: -1 = wrong type, 0 = absent,
  // 1 = a real integer was read into *value.
  const auto typedInt = [ & ]( const char *key, int *value ) -> int {
    const Json::Value &v = output[key];
    if ( v.isNull() )
      return 0;
    if ( v.isInt() )
    {
      *value = v.asInt();
      return 1;
    }
    return -1;
  };
  GDALAllRegister();
  GDALDatasetH dataset = GDALOpen( productPath.toUtf8().constData(), GA_ReadOnly );
  if ( !dataset )
  {
    if ( evidenceOut )
      *evidenceOut = "output raster is no longer openable (deleted or unreadable since publication)";
    return 1;
  }
  const int realWidth = GDALGetRasterXSize( dataset );
  const int realHeight = GDALGetRasterYSize( dataset );
  const int realBands = GDALGetRasterCount( dataset );
  GDALClose( dataset );
  std::string evidence;
  int recorded = 0;
  bool typeError = false;
  const auto field = [ & ]( const char *key, int real ) -> bool {
    const int state = typedInt( key, &recorded );
    if ( state < 0 )
    {
      evidence = std::string( "recorded '" ) + key + "' is not a number";
      typeError = true;
      return true; // stop
    }
    if ( state > 0 && recorded != real )
    {
      evidence = std::string( "recorded " ) + key + " " + std::to_string( recorded )
                   + " but the product has " + std::to_string( real );
      return true;
    }
    return false;
  };
  const bool mismatch = field( "width", realWidth )
                          || ( evidence.empty() && field( "height", realHeight ) )
                          || ( evidence.empty() && field( "bands", realBands ) );
  if ( !mismatch )
    return 0;
  if ( evidenceOut )
    *evidenceOut = evidence + " — the sidecar does not describe this product";
  return typeError ? 2 : 1;
}

} // namespace

std::string provenanceSidecarPath( const std::string &outputPath )
{
  return outputPath + ".prov.json";
}

ProvenanceVerdict verifyProductAgainstModel( const std::string &outputPath,
                                             const std::string &modelReference )
{
  ProvenanceExpectation expectation;
  std::string error;
  const ModelInfo model = resolveModelReference( modelReference, &error );
  if ( model.readiness != ModelReadiness::Ready )
  {
    ProvenanceVerdict verdict;
    verdict.state = ProvenanceVerdict::State::ModelMismatch;
    verdict.detail = "model reference could not be resolved: "
                     + ( error.empty() ? modelReference : error );
    return verdict;
  }
  expectation.modelIdentityTag = model.identityTag();
  expectation.modelContentDigest = model.contentDigest;
  return verifyProductProvenance( outputPath, expectation );
}

ProvenanceVerdict verifyProductProvenance( const std::string &outputPath,
                                           const ProvenanceExpectation &expectation )
{
  ProvenanceVerdict verdict;
  const QFileInfo product( QString::fromStdString( outputPath ) );
  if ( !product.exists() || !product.isFile() )
  {
    verdict.state = ProvenanceVerdict::State::ProductMissing;
    verdict.detail = "output product does not exist: " + outputPath;
    return verdict;
  }

  const QString sidecarPath = QString::fromStdString( provenanceSidecarPath( outputPath ) );
  const QFileInfo sidecar( sidecarPath );
  if ( !sidecar.exists() || !sidecar.isFile() )
  {
    // The 8.0 publish order guarantees this state means "crash between the
    // product rename and the sidecar rename" (or deliberate removal) — the
    // consumer must see it, not silently trust the product.
    verdict.state = ProvenanceVerdict::State::MissingSidecar;
    verdict.detail = "no provenance sidecar at " + sidecarPath.toStdString()
                       + " (publication did not complete or the sidecar was removed)";
    return verdict;
  }

  QFile sidecarFile( sidecarPath );
  if ( !sidecarFile.open( QIODevice::ReadOnly ) )
  {
    verdict.state = ProvenanceVerdict::State::MalformedSidecar;
    verdict.detail = "provenance sidecar is not readable: " + sidecarPath.toStdString();
    return verdict;
  }
  // EN-15-F07: the parse cap is useless if readAll() materialises an
  // unbounded sidecar first. 16 MiB matches parseBounded below.
  constexpr qint64 kMaxProvenanceBytes = 16 * 1024 * 1024;
  const QByteArray raw = sidecarFile.read( kMaxProvenanceBytes + 1 );
  sidecarFile.close();
  if ( raw.size() > kMaxProvenanceBytes )
  {
    verdict.state = ProvenanceVerdict::State::MalformedSidecar;
    verdict.detail = "provenance sidecar exceeds the 16 MiB size bound";
    return verdict;
  }

  Json::Value prov;
  // #2759: bounded parse — a deeply nested sidecar SIGSEGVed the default
  // recursive reader past any catch.
  std::string parseErrors;
  if ( !sicnu::jsonio::parseBounded( std::string_view( raw.constData(), static_cast<std::size_t>( raw.size() ) ), prov, &parseErrors, 128, 16 * 1024 * 1024 ) )
  {
    verdict.state = ProvenanceVerdict::State::MalformedSidecar;
    verdict.detail = "provenance sidecar is not valid JSON: " + parseErrors;
    return verdict;
  }
  verdict.provenance = prov;

  // #2089: jsoncpp's isMember()/operator[] on a non-object document throw
  // Json::LogicError (find()/demand() assert objectValue) — the schema
  // rejection below re-entered isMember("schema") while formatting its own
  // message for an array/scalar sidecar and the exception escaped the
  // documented Never-throws contract. Type the document FIRST, name the
  // offending JSON type, and only read members once it is an object.
  const auto jsonTypeName = []( const Json::Value &v ) -> const char * {
    switch ( v.type() )
    {
      case Json::nullValue: return "null";
      case Json::arrayValue: return "array";
      case Json::stringValue: return "string";
      case Json::booleanValue: return "boolean";
      case Json::intValue:
      case Json::uintValue:
      case Json::realValue: return "number";
      default: return "value";
    }
  };
  if ( !prov.isObject() )
  {
    verdict.state = ProvenanceVerdict::State::UnsupportedSchema;
    verdict.detail = std::string( "provenance sidecar is a JSON " ) + jsonTypeName( prov )
                     + ", not an exp-rs-prov/1 object";
    return verdict;
  }
  if ( !prov.isMember( "schema" )
       || !prov["schema"].isString() || prov["schema"].asString() != "exp-rs-prov/1" )
  {
    verdict.state = ProvenanceVerdict::State::UnsupportedSchema;
    verdict.detail = "provenance sidecar schema '"
                       + ( prov["schema"].isString()
                             ? prov["schema"].asString()
                             : std::string( "<absent>" ) )
                       + "' is not exp-rs-prov/1";
    return verdict;
  }

  // Expectation checks: model identity, digest, backend.
  const Json::Value &model = prov.isMember( "model" ) && prov["model"].isObject()
                               ? prov["model"] : Json::Value( Json::nullValue );
  const auto stringField = [ & ]( const Json::Value &parent, const char *key ) {
    if ( parent.isMember( key ) && parent[key].isString() )
      return parent[key].asString();
    return std::string();
  };
  std::string mismatch;
  if ( !expectation.modelIdentityTag.empty() )
  {
    const std::string tag = model.isNull() ? std::string() : stringField( model, "identity_tag" );
    if ( tag != expectation.modelIdentityTag )
      mismatch = "identity tag '" + tag + "' does not match the expected '"
                   + expectation.modelIdentityTag + "'";
  }
  if ( mismatch.empty() && !expectation.modelContentDigest.empty() )
  {
    const std::string digest =
      model.isNull() ? std::string() : stringField( model, "content_digest" );
    if ( digest != expectation.modelContentDigest )
      mismatch = "content digest '" + digest + "' does not match the expected '"
                   + expectation.modelContentDigest + "'";
  }
  if ( mismatch.empty() && !expectation.backend.empty() )
  {
    const std::string backend =
      prov.isMember( "execution" ) && prov["execution"].isObject()
        ? stringField( prov["execution"], "backend" ) : std::string();
    if ( backend != expectation.backend )
      mismatch = "backend '" + backend + "' does not match the expected '"
                   + expectation.backend + "'";
  }
  if ( !mismatch.empty() )
  {
    verdict.state = ProvenanceVerdict::State::ModelMismatch;
    verdict.detail = mismatch;
    return verdict;
  }

  // Grid consistency: the recorded output geometry must describe THIS file.
  std::string gridEvidence;
  const int gridState =
    gridMismatchEvidence( QString::fromStdString( outputPath ), prov, &gridEvidence );
  if ( gridState == 2 )
  {
    verdict.state = ProvenanceVerdict::State::MalformedSidecar;
    verdict.detail = gridEvidence;
    return verdict;
  }
  if ( gridState == 1 )
  {
    verdict.state = ProvenanceVerdict::State::GridMismatch;
    verdict.detail = gridEvidence;
    return verdict;
  }

  // Staleness: the 8.0 publish order writes the sidecar AFTER the product,
  // so a product whose mtime is NEWER than its sidecar was rewritten without
  // a (complete) republication — exactly the stale-mismatched state the
  // write ordering promised never to leave behind silently.
  const QDateTime productTime = product.lastModified();
  const QDateTime sidecarTime = sidecar.lastModified();
  if ( productTime > sidecarTime )
  {
    verdict.state = ProvenanceVerdict::State::StaleProduct;
    verdict.detail = "product mtime (" + productTime.toString( Qt::ISODateWithMs ).toStdString()
                       + ") is newer than the sidecar ("
                       + sidecarTime.toString( Qt::ISODateWithMs ).toStdString()
                       + ") — the product changed after this provenance was written";
    return verdict;
  }

  verdict.state = ProvenanceVerdict::State::Ok;
  return verdict;
}

} // namespace sicnu::operators::runtime
