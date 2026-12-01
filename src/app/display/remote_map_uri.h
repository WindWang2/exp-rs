#pragma once

#include <QMap>
#include <QString>

namespace sicnu::display
{

/// Build the final QGIS raster-layer URI for a remote-map asset. The vendored
/// QGIS registers WMS, WMTS, XYZ and TMS through the single ``wms`` provider:
/// WMS uses its layers/crs/format form, WMTS adds ``type=wmts`` and a
/// capabilities URL recognized by ``QgsWmsProvider::isUrlForWMTS``, and XYZ/TMS
/// use ``type=xyz`` with a percent-encoded tile-template ``url``. TMS flips
/// the row placeholder from ``{y}`` to ``{-y}``. Declared zoom limits are
/// emitted as sibling ``zmin``/``zmax`` parameters.
///
/// This is a PURE function (no QGIS, no auth resolution) so the exact provider
/// URI contract can be unit-tested for every service family.
QString buildRemoteMapUri( const QString &providerKey,
                           const QString &canonicalSource,
                           const QMap<QString, QString> &dataOptions );

/// Map a RemoteMap service key to the provider key registered by QGIS.
/// ``wms``, ``xyz``, ``tms`` and ``wmts`` all materialize through ``wms``;
/// unknown keys pass through unchanged.
QString qgisRemoteMapProviderKey( const QString &serviceKey );

} // namespace sicnu::display
