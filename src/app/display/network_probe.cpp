#include "network_probe.h"

#include <QNetworkRequest>
#include <QUrl>
#include <QUrlQuery>

#include <qgsapplication.h>
#include <qgsauthmanager.h>
#include <qgsblockingnetworkrequest.h>
#include <qgsfeedback.h>
#include <qgsnetworkaccessmanager.h>
#include "geospatial/remote/offline_gate.h"

#include <qgsnetworkreply.h>

namespace sicnu::display
{

namespace
{

/// Builds the WMS/WMTS GetCapabilities URL (KVP form) from a service base URL.
/// The base may already carry a query string; append rather than clobber.
QString getCapabilitiesUrl( const QString &baseUrl, data::RemoteMapService service,
                            const QString &wmsVersion = QStringLiteral( "1.3.0" ) )
{
  QUrl url( baseUrl );
  QUrlQuery query( url );
  query.addQueryItem( QStringLiteral( "SERVICE" ),
                      service == data::RemoteMapService::Wmts
                          ? QStringLiteral( "WMTS" )
                          : QStringLiteral( "WMS" ) );
  query.addQueryItem( QStringLiteral( "REQUEST" ),
                      QStringLiteral( "GetCapabilities" ) );
  // WMS 1.3.0 for WMS; WMTS 1.0.0 advertises its own version in the response.
  query.addQueryItem( QStringLiteral( "VERSION" ),
                      service == data::RemoteMapService::Wmts
                          ? QStringLiteral( "1.0.0" )
                          : wmsVersion );
  url.setQuery( query );
  return url.toString();
}

/// Substitutes the {z}/{x}/{y} placeholders in a tile template with a known
/// center triplet at the declared minimum zoom (or 0 if none). Used to probe a
/// single representative tile for reachability. TMS addresses rows from the
/// bottom, so its row is mirrored; both the explicit `{-y}` spelling and the
/// plain `{y}` templates (which buildRemoteMapUri flips for QGIS) are
/// substituted.
QString substitutedTileUrl( const QString &templateUrl,
                            const QMap<QString, QString> &options,
                            data::RemoteMapService service )
{
  // Probe at the minimum declared zoom (or 0); a center tile at low zoom is
  // the most likely to exist on any reasonable service.
  int z = options.value( QStringLiteral( "zMin" ), QStringLiteral( "0" ) ).toInt();
  // Signed `1 << z` is undefined when z is negative or >= 31. External zMin
  // is untrusted. The probe only needs one tile that can exist, so clamp.
  if ( z < 0 )
    z = 0;
  else if ( z > 30 )
    z = 30;
  // A rough center for z (not a precise geographic center).
  const int span = z > 0 ? ( 1 << z ) : 1;
  const int x = span / 2;
  const int y = span / 2;
  // TMS row indices count from the bottom edge; QGIS's `{-y}` spelling and
  // the TMS scheme both mean "this row, mirrored".
  const int tmsY = span - 1 - y;
  const bool isTms = service == data::RemoteMapService::Tms;
  QString url = templateUrl;
  url.replace( QStringLiteral( "{z}" ), QString::number( z ) );
  url.replace( QStringLiteral( "{x}" ), QString::number( x ) );
  // Substitute {-y} before {y}; an unsubstituted {-y} would be requested
  // literally (404 on a valid TMS service). The {-y} placeholder itself means
  // "mirrored row" (QGIS's inverted-Y spelling), and for TMS a plain {y}
  // template is mirrored exactly as buildRemoteMapUri mirrors it for display.
  url.replace( QStringLiteral( "{-y}" ), QString::number( tmsY ) );
  url.replace( QStringLiteral( "{y}" ),
               QString::number( isTms ? tmsY : y ) );
  return url;
}

/// Maps an HTTP status to the conservative probe state for a 2xx-or-error
/// reply body that could not be parsed as capabilities (or for XYZ/TMS, which
/// has no body to parse).
data::AssetState stateForHttpStatus( int httpStatus )
{
  if ( httpStatus == 401 || httpStatus == 403 )
    return data::AssetState::AuthenticationRequired;
  if ( httpStatus >= 200 && httpStatus < 300 )
    return data::AssetState::Ready;
  // 404, 5xx, etc.: treat as unreachable, not malformed (the service answered,
  // just not with the resource we wanted).
  return data::AssetState::Offline;
}

} // namespace

QgisNetworkProbe::QgisNetworkProbe( const CapabilitiesFetcher *fetcher )
  : m_fetcher( fetcher )
{
}

data::internal::ProbeOutcome
QgisNetworkProbe::probe( data::RemoteMapService service,
                         const QString &url,
                         const QMap<QString, QString> &options ) const
{
  data::internal::ProbeOutcome outcome;
  outcome.structure.service = service;

  // A null fetcher is the conservative default (NoNetworkProbe parity): an
  // unwired host still registers assets Offline rather than crashing.
  if ( m_fetcher == nullptr )
  {
    outcome.state = data::AssetState::Offline;
    return outcome;
  }

  const QString authConfigId = options.value( QStringLiteral( "authConfigId" ) );

  // #2842: the registration probe is an SSRF surface — anyone who can submit
  // a RemoteMap SourceDescriptor could probe cloud-metadata or intranet
  // targets through the victim's session (and a 2xx XYZ answer even marks
  // them Ready). Only http(s) services may be probed at all, and
  // private/loopback/link-local/metadata hosts are refused unless the user
  // explicitly opts in (intranet labs) — same idiom as
  // SICNU_HTTP_ALLOW_PRIVATE / SICNU_STAC_ALLOW_PRIVATE.
  {
    const QUrl parsed( url );
    const QString scheme = parsed.scheme().toLower();
    if ( scheme != QLatin1String( "http" ) && scheme != QLatin1String( "https" ) )
    {
      outcome.state = data::AssetState::Error;
      return outcome;
    }
    static const bool allowPrivate = [] {
      const QByteArray raw = qgetenv( "SICNU_REMOTEMAP_ALLOW_PRIVATE" );
      const QByteArray value = raw.trimmed().toLower();
      return value == "1" || value == "true" || value == "yes" || value == "on";
    }();
    if ( !allowPrivate && // Non-resolving on purpose: the probe is connect-and-see — an
      // unresolvable name errors out as Offline on its own, a blocking
      // getaddrinfo must not stall this GUI-thread caller, and the rebinding
      // residue is a documented transport-layer concern.
      sicnu::geo::offline::isPrivateHostNonResolving( url.toStdString() ) )
    {
      outcome.state = data::AssetState::Error;
      return outcome;
    }
  }

  if ( service == data::RemoteMapService::Wms ||
       service == data::RemoteMapService::Wmts )
  {
    const std::optional<CapabilitiesResponse> response =
        m_fetcher->fetch( getCapabilitiesUrl( url, service ), authConfigId );
    if ( !response )
    {
      outcome.state = data::AssetState::Offline; // network error / timeout
      return outcome;
    }
    if ( response->httpStatus != 200 )
    {
      outcome.state = stateForHttpStatus( response->httpStatus );
      return outcome;
    }
    // 200: parse the capabilities body. WMS and WMTS use distinct parsers.
    data::RemoteMapStructure structure =
        service == data::RemoteMapService::Wmts
            ? parseWmtsCapabilities( response->body )
            : parseWmsCapabilities( response->body );
    if ( !structure.valid && service == data::RemoteMapService::Wms )
    {
      // Some legacy servers reject the 1.3.0 probe with a 200-encoded
      // ServiceException even though they fully support 1.1.1 (which the
      // parser handles). Negotiate once before declaring the service malformed.
      const std::optional<CapabilitiesResponse> legacyResponse =
          m_fetcher->fetch( getCapabilitiesUrl( url, service, QStringLiteral( "1.1.1" ) ), authConfigId );
      if ( legacyResponse && legacyResponse->httpStatus == 200 )
        structure = parseWmsCapabilities( legacyResponse->body );
    }
    if ( !structure.valid )
    {
      // 200 OK but not a capabilities document (e.g. an error page): the
      // service is malformed, which is a distinct failure from unreachable.
      outcome.state = data::AssetState::Error;
      return outcome;
    }
    outcome.state = data::AssetState::Ready;
    outcome.structure = structure;
    outcome.structure.service = service; // parser stamps the family for clarity
    return outcome;
  }

  // XYZ / TMS: probe a single substituted tile for reachability.
  const std::optional<CapabilitiesResponse> response =
      m_fetcher->fetch( substitutedTileUrl( url, options, service ), authConfigId );
  if ( !response )
  {
    outcome.state = data::AssetState::Offline;
    return outcome;
  }
  outcome.state = stateForHttpStatus( response->httpStatus );
  return outcome;
}

// ---------------------------------------------------------------------------
// Production fetcher: a thin synchronous wrapper over
// QgsNetworkAccessManager::blockingGet, which applies auth (via
// QgsAuthManager) and proxy settings. Short transfer timeout so a slow server
// does not block registration indefinitely.
// ---------------------------------------------------------------------------

/// Short transfer timeout for capabilities/tile probes. The probe runs on the
/// GUI thread inside registerSource, so this caps the worst-case block.
constexpr int kProbeTimeoutMs = 3000;

/// #2846: hard response-byte budget for probe downloads. blockingGet buffers
/// the whole reply before returning, so a malicious capabilities endpoint
/// could push unbounded memory into the GUI thread within the 3 s timeout;
/// cancelling mid-stream through the feedback is the only honest bound.
/// 8 MiB is far beyond any legitimate WMS/WMTS capabilities document.
constexpr qint64 kMaxProbeBodyBytes = 8 * 1024 * 1024;

class QgsBlockingCapabilitiesFetcher final : public CapabilitiesFetcher
{
  public:
    std::optional<CapabilitiesResponse>
    fetch( const QString &url, const QString &authConfigId ) const override
    {
      QNetworkRequest request{ QUrl( url ) };
      request.setTransferTimeout( kProbeTimeoutMs );
      // QgsBlockingNetworkRequest applies the authConfigId via QgsAuthManager
      // and blocks until the reply returns (safe on the GUI thread) — the
      // same contract as blockingGet, plus a downloadProgress hook we use to
      // abort once the byte budget is exceeded instead of buffering the full
      // response first.
      QgsBlockingNetworkRequest blocking;
      blocking.setAuthCfg( authConfigId );
      QgsFeedback feedback;
      QObject::connect( &blocking, &QgsBlockingNetworkRequest::downloadProgress,
                        &feedback, [&feedback]( qint64 bytesReceived, qint64 ) {
                          if ( bytesReceived > kMaxProbeBodyBytes )
                            feedback.cancel();
                        } );
      blocking.get( request, false, &feedback );
      const QgsNetworkReplyContent reply = blocking.reply();
      if ( reply.error() != QNetworkReply::NoError &&
           reply.attribute( QNetworkRequest::HttpStatusCodeAttribute ).isNull() )
      {
        // No HTTP status means no reply arrived (timeout / DNS / connection
        // refused / budget-aborted before headers) — the service is
        // unreachable, not erroring.
        return std::nullopt;
      }
      CapabilitiesResponse response;
      response.httpStatus =
          reply.attribute( QNetworkRequest::HttpStatusCodeAttribute ).toInt();
      response.body = reply.content();
      if ( response.body.size() > kMaxProbeBodyBytes )
      {
        // Belt and braces behind the progress-abort (a cache-hit reply never
        // re-travels the progress signal): an over-budget body is never
        // parsed — dropping it makes the service read as malformed, which is
        // the honest verdict for a server ignoring reasonable bounds.
        response.body.clear();
      }
      response.contentType =
          QString::fromUtf8( reply.rawHeader( QByteArrayLiteral( "Content-Type" ) ) );
      return response;
    }
};

std::unique_ptr<CapabilitiesFetcher> makeProductionCapabilitiesFetcher()
{
  return std::make_unique<QgsBlockingCapabilitiesFetcher>();
}

} // namespace sicnu::display
