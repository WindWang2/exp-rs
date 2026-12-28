#include "virtual_raster_recipe.h"

#include <QCryptographicHash>
#include <QJsonArray>

#include "execution_fingerprint.h"

namespace sicnu::data
{

namespace
{

const QString kInputs = QStringLiteral( "inputs" );
const QString kAssetId = QStringLiteral( "assetId" );
const QString kBandNumber = QStringLiteral( "bandNumber" );
const QString kTargetCrs = QStringLiteral( "targetCrs" );
const QString kTargetResolutionX = QStringLiteral( "targetResolutionX" );
const QString kTargetResolutionY = QStringLiteral( "targetResolutionY" );
const QString kExtentPolicy = QStringLiteral( "extentPolicy" );
const QString kResampling = QStringLiteral( "resampling" );
const QString kNoDataPolicy = QStringLiteral( "noDataPolicy" );
const QString kNoDataFillValue = QStringLiteral( "noDataFillValue" );

QString extentPolicyToString( ExtentPolicy policy )
{
  switch ( policy )
  {
    case ExtentPolicy::Intersection:
      return QStringLiteral( "intersection" );
    case ExtentPolicy::Union:
      return QStringLiteral( "union" );
  }
  Q_UNREACHABLE();
}

Result<ExtentPolicy> extentPolicyFromString( const QString &text )
{
  if ( text == QLatin1String( "intersection" ) )
    return Result<ExtentPolicy>::success( ExtentPolicy::Intersection );
  if ( text == QLatin1String( "union" ) )
    return Result<ExtentPolicy>::success( ExtentPolicy::Union );
  return Result<ExtentPolicy>::failure(
    { QStringLiteral( "recipe.invalid" ),
      QStringLiteral( "Unknown extent policy: %1" ).arg( text ) } );
}

QString resamplingToString( ResamplingMethod method )
{
  switch ( method )
  {
    case ResamplingMethod::NearestNeighbour:
      return QStringLiteral( "nearest" );
    case ResamplingMethod::Bilinear:
      return QStringLiteral( "bilinear" );
    case ResamplingMethod::Cubic:
      return QStringLiteral( "cubic" );
  }
  Q_UNREACHABLE();
}

Result<ResamplingMethod> resamplingFromString( const QString &text )
{
  if ( text == QLatin1String( "nearest" ) )
    return Result<ResamplingMethod>::success( ResamplingMethod::NearestNeighbour );
  if ( text == QLatin1String( "bilinear" ) )
    return Result<ResamplingMethod>::success( ResamplingMethod::Bilinear );
  if ( text == QLatin1String( "cubic" ) )
    return Result<ResamplingMethod>::success( ResamplingMethod::Cubic );
  return Result<ResamplingMethod>::failure(
    { QStringLiteral( "recipe.invalid" ),
      QStringLiteral( "Unknown resampling method: %1" ).arg( text ) } );
}

QString noDataPolicyToString( NoDataPolicy policy )
{
  switch ( policy )
  {
    case NoDataPolicy::Preserve:
      return QStringLiteral( "preserve" );
    case NoDataPolicy::FillValue:
      return QStringLiteral( "fill" );
  }
  Q_UNREACHABLE();
}

Result<NoDataPolicy> noDataPolicyFromString( const QString &text )
{
  if ( text == QLatin1String( "preserve" ) )
    return Result<NoDataPolicy>::success( NoDataPolicy::Preserve );
  if ( text == QLatin1String( "fill" ) )
    return Result<NoDataPolicy>::success( NoDataPolicy::FillValue );
  return Result<NoDataPolicy>::failure(
    { QStringLiteral( "recipe.invalid" ),
      QStringLiteral( "Unknown NoData policy: %1" ).arg( text ) } );
}

QJsonObject bandRefToJson( const BandRef &bandRef )
{
  QJsonObject json;
  json.insert( kAssetId,
               bandRef.asset.isNull() ? QJsonValue( QJsonValue::Null )
                                      : QJsonValue( bandRef.asset.toString() ) );
  json.insert( kBandNumber, bandRef.bandNumber );
  return json;
}

Result<BandRef> bandRefFromJson( const QJsonObject &json )
{
  BandRef bandRef;
  const QJsonValue assetValue = json.value( kAssetId );
  if ( assetValue.isNull() )
  {
    bandRef.asset = AssetId();
  }
  else
  {
    if ( !assetValue.isString() )
    {
      return Result<BandRef>::failure(
        { QStringLiteral( "recipe.invalid" ), QStringLiteral( "assetId must be a string or null" ) } );
    }
    const QString assetText = assetValue.toString();
    const std::optional<AssetId> asset = AssetId::fromString( assetText );
    if ( !asset )
    {
      return Result<BandRef>::failure(
        { QStringLiteral( "recipe.invalid" ),
          QStringLiteral( "assetId is not a valid Asset ID: %1" ).arg( assetText ) } );
    }
    bandRef.asset = *asset;
  }
  // An absent bandNumber defaults to 1 (the struct default); an explicitly
  // present but invalid value (< 1) is rejected below.
  const QJsonValue bandNumberValue = json.value( kBandNumber );
  if ( !bandNumberValue.isUndefined() && !bandNumberValue.isDouble() )
  {
    return Result<BandRef>::failure(
      { QStringLiteral( "recipe.invalid" ), QStringLiteral( "bandNumber must be a number" ) } );
  }
  bandRef.bandNumber = bandNumberValue.toInt( 1 );
  if ( bandRef.bandNumber < 1 || bandNumberValue.toDouble( 1.0 ) != bandRef.bandNumber )
  {
    return Result<BandRef>::failure(
      { QStringLiteral( "recipe.invalid" ),
        QStringLiteral( "bandNumber must be a 1-based band index, got %1" )
          .arg( bandRef.bandNumber ) } );
  }
  return Result<BandRef>::success( bandRef );
}

} // namespace

QJsonObject VirtualRasterRecipe::toJson() const
{
  QJsonObject json;

  QJsonArray inputsJson;
  for ( const BandRef &input : inputs )
    inputsJson.append( bandRefToJson( input ) );
  json.insert( kInputs, inputsJson );

  json.insert( kTargetCrs, targetCrs );
  json.insert( kTargetResolutionX, targetResolutionX );
  json.insert( kTargetResolutionY, targetResolutionY );
  json.insert( kExtentPolicy, extentPolicyToString( extentPolicy ) );
  json.insert( kResampling, resamplingToString( resampling ) );
  json.insert( kNoDataPolicy, noDataPolicyToString( noDataPolicy ) );
  json.insert( kNoDataFillValue, noDataFillValue );
  return json;
}

QString VirtualRasterRecipe::contentDigest() const
{
  const QByteArray canonical = canonicalizeJsonRfc8785( toJson() );
  return QString::fromUtf8(
    QCryptographicHash::hash( canonical, QCryptographicHash::Sha256 ).toHex() );
}

Result<VirtualRasterRecipe> VirtualRasterRecipe::fromJson( const QJsonObject &json )
{
  VirtualRasterRecipe recipe;

  const QJsonValue inputsValue = json.value( kInputs );
  if ( !inputsValue.isArray() )
  {
    return Result<VirtualRasterRecipe>::failure(
      { QStringLiteral( "recipe.invalid" ), QStringLiteral( "inputs must be an array" ) } );
  }
  const QJsonArray inputsJson = inputsValue.toArray();
  if ( inputsJson.isEmpty() )
  {
    return Result<VirtualRasterRecipe>::failure(
      { QStringLiteral( "recipe.invalid" ),
        QStringLiteral( "A virtual raster recipe requires at least one input band" ) } );
  }
  for ( const QJsonValue &inputValue : inputsJson )
  {
    if ( !inputValue.isObject() )
    {
      return Result<VirtualRasterRecipe>::failure(
        { QStringLiteral( "recipe.invalid" ), QStringLiteral( "input entries must be objects" ) } );
    }
    const Result<BandRef> input = bandRefFromJson( inputValue.toObject() );
    if ( !input )
      return Result<VirtualRasterRecipe>::failure( input.diagnostics() );
    recipe.inputs.append( input.value() );
  }

  const QJsonValue targetCrsValue = json.value( kTargetCrs );
  if ( !targetCrsValue.isUndefined() && !targetCrsValue.isString() )
  {
    return Result<VirtualRasterRecipe>::failure(
      { QStringLiteral( "recipe.invalid" ), QStringLiteral( "targetCrs must be a string" ) } );
  }
  recipe.targetCrs = targetCrsValue.toString();
  const QJsonValue resolutionXValue = json.value( kTargetResolutionX );
  const QJsonValue resolutionYValue = json.value( kTargetResolutionY );
  if ( ( !resolutionXValue.isUndefined() && !resolutionXValue.isDouble() )
       || ( !resolutionYValue.isUndefined() && !resolutionYValue.isDouble() ) )
  {
    return Result<VirtualRasterRecipe>::failure(
      { QStringLiteral( "recipe.invalid" ), QStringLiteral( "target resolutions must be numbers" ) } );
  }
  recipe.targetResolutionX = resolutionXValue.toDouble( 0.0 );
  recipe.targetResolutionY = resolutionYValue.toDouble( 0.0 );
  if ( recipe.targetResolutionX < 0.0 || recipe.targetResolutionY < 0.0 )
  {
    return Result<VirtualRasterRecipe>::failure(
      { QStringLiteral( "recipe.invalid" ), QStringLiteral( "target resolutions must be non-negative" ) } );
  }

  // Absent enum keys fall back to the struct defaults (mirroring
  // DerivationRecord's leniency for absent scalars); an explicitly present but
  // unknown spelling is rejected.
  if ( json.contains( kExtentPolicy ) )
  {
    const Result<ExtentPolicy> extentPolicy =
      extentPolicyFromString( json.value( kExtentPolicy ).toString() );
    if ( !extentPolicy )
      return Result<VirtualRasterRecipe>::failure( extentPolicy.diagnostics() );
    recipe.extentPolicy = extentPolicy.value();
  }

  if ( json.contains( kResampling ) )
  {
    const Result<ResamplingMethod> resampling =
      resamplingFromString( json.value( kResampling ).toString() );
    if ( !resampling )
      return Result<VirtualRasterRecipe>::failure( resampling.diagnostics() );
    recipe.resampling = resampling.value();
  }

  if ( json.contains( kNoDataPolicy ) )
  {
    const Result<NoDataPolicy> noDataPolicy =
      noDataPolicyFromString( json.value( kNoDataPolicy ).toString() );
    if ( !noDataPolicy )
      return Result<VirtualRasterRecipe>::failure( noDataPolicy.diagnostics() );
    recipe.noDataPolicy = noDataPolicy.value();
  }

  // EN-29-F10: a fill value must be a JSON number. A string/bool/null used
  // to fold silently into 0.0 — an externally hand-edited recipe then fills
  // NoData with a value the author never chose. Absent key keeps the struct
  // default (0.0), mirroring the leniency for absent scalars above.
  if ( json.contains( kNoDataFillValue ) )
  {
    const QJsonValue fillValue = json.value( kNoDataFillValue );
    if ( !fillValue.isDouble() )
    {
      return Result<VirtualRasterRecipe>::failure(
        { QStringLiteral( "recipe.invalid" ),
          QStringLiteral( "noDataFillValue must be a number when present" ) } );
    }
    recipe.noDataFillValue = fillValue.toDouble();
  }
  return Result<VirtualRasterRecipe>::success( recipe );
}

} // namespace sicnu::data
