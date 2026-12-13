// src/data/import_preflight.cpp — import preflight explanation report
// (R25-B feature 1). See import_preflight.h for the contract.
//
// Wiring discipline: every fact in the report comes from a production piece
// the import path itself uses — ProductAdapterRegistry (recognition),
// inspectRaster/inspectVector (canonical metadata, one read-only GDAL open),
// localIdentityToken (proven identity) and DataManager::findByPath (dedup
// prediction). Nothing here invents a second catalog, opens a network
// socket, or mutates the catalog.
#include "import_preflight.h"

#include "data_asset.h"
#include "data_manager.h"
#include "providers/gdal_raster_source_provider.h"

#include "geospatial/identity/asset_identity.h"
#include "geospatial/metadata/canonical_metadata.h"
#include "geospatial/products/product_adapters.h"
#include "geospatial/products/product_registry.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QRegularExpression>

namespace sicnu::data
{

namespace
{

bool isRemoteSpelling( const QString &path )
{
    const QString lowered = path.toLower();
    if ( lowered.startsWith( QLatin1String( "http://" ) ) ||
         lowered.startsWith( QLatin1String( "https://" ) ) ||
         lowered.startsWith( QLatin1String( "ftp://" ) ) ||
         lowered.startsWith( QLatin1String( "s3://" ) ) ||
         lowered.startsWith( QLatin1String( "gs://" ) ) )
        return true;
    // Every GDAL virtual system manager prefix (/vsicurl/, /vsis3/,
    // /vsizip/, /vsitar/, /vsigzip/, ...) denotes non-local access — also
    // after a Windows drive letter (C:/vsicurl/...) so a Windows caller gets
    // the out-of-scope verdict instead of a local-open attempt.
    static const QRegularExpression driveVsi( QLatin1String( "^[A-Za-z]:/vsi" ) );
    return lowered.contains( driveVsi )
           || lowered.startsWith( QLatin1String( "/vsi" ) )
           || lowered.contains( QLatin1String( ":/vsi" ) );
}

QString severityError() { return QStringLiteral( "error" ); }
QString severityWarning() { return QStringLiteral( "warning" ); }
QString severityInfo() { return QStringLiteral( "info" ); }

void addFinding( ImportPreflightReport &report, const QString &code, const QString &severity,
                 const QString &message, const QString &remediation = QString() )
{
    ImportPreflightFinding finding;
    finding.code = code;
    finding.severity = severity;
    finding.message = message;
    finding.remediation = remediation;
    report.findings.append( finding );
}

void fillFromRasterMetadata( ImportPreflightReport &report, const geo::RasterMetadata &metadata )
{
    report.driver = QString::fromStdString( metadata.driver );
    report.width = metadata.width;
    report.height = metadata.height;
    report.bandCount = metadata.bandCount;
    report.crsValid = metadata.crs.valid;
    report.crsAuthid = QString::fromStdString( metadata.crs.authid );
    report.crsWkt = QString::fromStdString( metadata.crs.wkt );
    report.hasGeotransform = metadata.hasGeotransform;
    report.hasExtent = metadata.hasExtent;
    report.minX = metadata.minX;
    report.minY = metadata.minY;
    report.maxX = metadata.maxX;
    report.maxY = metadata.maxY;
    report.sensor = QString::fromStdString( metadata.sensor );
    report.platform = QString::fromStdString( metadata.platform );
    report.processingLevel = QString::fromStdString( metadata.processingLevel );
    report.radiometricState = QString::fromStdString( metadata.radiometricState );
    report.acquisitionTime = QString::fromStdString( metadata.acquisitionTime );
    report.hasCloudCover = metadata.hasCloudCover;
    report.cloudCover = metadata.cloudCover;
    report.hasGsd = metadata.hasGsd;
    report.gsd = metadata.gsd;
    report.subdatasetCount = static_cast<int>( metadata.subdatasets.size() );
    // R30-T03 WP07: surface the members as actionable candidates. GDAL emits
    // "SUBDATASET_<n>_NAME=<importable spelling>" / "_DESC=<label>" lines;
    // the NAME side is exactly what a caller may pass back as an explicit
    // selection, so it is reported verbatim (never re-derived here).
    for ( const std::string &entry : metadata.subdatasets )
    {
        const QString line = QString::fromStdString( entry );
        const int eq = line.indexOf( QLatin1Char( '=' ) );
        if ( eq <= 0 )
            continue;
        const QString key = line.left( eq );
        const QString value = line.mid( eq + 1 );
        if ( key.endsWith( QLatin1String( "_NAME" ) ) )
            report.subdatasetNames.append( value );
        else if ( key.endsWith( QLatin1String( "_DESC" ) ) )
            report.subdatasetDescriptions.append( value );
    }
    report.bands.reserve( static_cast<int>( metadata.bands.size() ) );
    for ( const geo::BandInfo &band : metadata.bands )
    {
        ImportPreflightBandFact fact;
        fact.index = band.index;
        fact.dtype = QString::fromStdString( band.dtype );
        fact.role = QString::fromStdString( band.role );
        fact.unit = QString::fromStdString( band.unit );
        fact.hasNoData = band.hasNoData;
        fact.noDataValue = band.noDataValue;
        fact.hasWavelength = band.hasWavelength;
        fact.wavelengthNm = band.wavelengthNm;
        report.bands.append( fact );
    }
}

void appendRasterQualityFindings( ImportPreflightReport &report, bool rasterFactsObserved )
{
    if ( !rasterFactsObserved )
        return;
    if ( report.resourceKind == ImportPreflightResourceKind::Raster ||
         report.resourceKind == ImportPreflightResourceKind::Product )
    {
        if ( !report.crsValid )
            addFinding( report, QStringLiteral( "import.crs_missing" ), severityWarning(),
                        QStringLiteral( "the raster declares no CRS" ),
                        QStringLiteral( "assign a CRS before georeferenced analysis; "
                                         "processing operators will refuse or treat it as raw" ) );
        if ( !report.hasGeotransform )
            addFinding( report, QStringLiteral( "import.geotransform_missing" ), severityWarning(),
                        QStringLiteral( "the raster declares no geotransform (raw pixel grid)" ),
                        QStringLiteral( "georeference the raster or accept pixel-coordinate space" ) );
        bool anyNoData = false;
        bool anyRole = false;
        for ( const ImportPreflightBandFact &band : report.bands )
        {
            anyNoData = anyNoData || band.hasNoData;
            anyRole = anyRole || !band.role.isEmpty();
        }
        if ( report.bandCount > 0 && !anyNoData )
            addFinding( report, QStringLiteral( "import.nodata_undeclared" ), severityInfo(),
                        QStringLiteral( "no band declares a NoData value" ),
                        QStringLiteral( "masked pixels will be indistinguishable from valid data" ) );
        if ( report.bandCount > 0 && !anyRole )
            addFinding( report, QStringLiteral( "import.band_roles_unknown" ), severityInfo(),
                        QStringLiteral( "no band carries a semantic role (NIR/Red/...)" ),
                        QStringLiteral( "role-aware indices (NDVI and friends) will not resolve" ) );
    }
}

bool hasErrorFinding( const ImportPreflightReport &report )
{
    for ( const ImportPreflightFinding &finding : report.findings )
    {
        if ( finding.severity == severityError() )
            return true;
    }
    return false;
}

bool needsUserChoice( const ImportPreflightReport &report )
{
    for ( const ImportPreflightFinding &finding : report.findings )
    {
        if ( finding.code == QLatin1String( "import.container_subdatasets" ) ||
             finding.code == QLatin1String( "import.adapter_ambiguous" ) )
            return true;
    }
    return false;
}

} // namespace

QJsonObject ImportPreflightFinding::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "code" ), code );
    json.insert( QStringLiteral( "severity" ), severity );
    json.insert( QStringLiteral( "message" ), message );
    if ( !remediation.isEmpty() )
        json.insert( QStringLiteral( "remediation" ), remediation );
    return json;
}

QJsonObject ImportPreflightBandFact::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "index" ), index );
    json.insert( QStringLiteral( "dtype" ), dtype );
    if ( !role.isEmpty() )
        json.insert( QStringLiteral( "role" ), role );
    if ( !unit.isEmpty() )
        json.insert( QStringLiteral( "unit" ), unit );
    if ( hasNoData )
        json.insert( QStringLiteral( "nodata" ), noDataValue );
    if ( hasWavelength )
        json.insert( QStringLiteral( "wavelength_nm" ), wavelengthNm );
    return json;
}

QString ImportPreflightReport::verdictString() const
{
    switch ( verdict )
    {
        case ImportPreflightVerdict::Importable:
            return QStringLiteral( "importable" );
        case ImportPreflightVerdict::NeedsUserChoice:
            return QStringLiteral( "needs_user_choice" );
        case ImportPreflightVerdict::Refused:
            return QStringLiteral( "refused" );
        case ImportPreflightVerdict::OutOfScope:
            return QStringLiteral( "out_of_scope" );
    }
    return QStringLiteral( "refused" );
}

QString ImportPreflightReport::resourceKindString() const
{
    switch ( resourceKind )
    {
        case ImportPreflightResourceKind::Raster:
            return QStringLiteral( "raster" );
        case ImportPreflightResourceKind::Vector:
            return QStringLiteral( "vector" );
        case ImportPreflightResourceKind::Product:
            return QStringLiteral( "product" );
        case ImportPreflightResourceKind::Unknown:
            return QStringLiteral( "unknown" );
    }
    return QStringLiteral( "unknown" );
}

const ImportPreflightFinding *ImportPreflightReport::finding( const QString &code ) const
{
    for ( const ImportPreflightFinding &entry : findings )
    {
        if ( entry.code == code )
            return &entry;
    }
    return nullptr;
}

QJsonObject ImportPreflightReport::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "schema" ), QStringLiteral( "sicnu.import.preflight/1" ) );
    json.insert( QStringLiteral( "schema_version" ), kSchemaVersion );
    json.insert( QStringLiteral( "path" ), path );
    if ( !canonicalPath.isEmpty() )
        json.insert( QStringLiteral( "canonical_path" ), canonicalPath );
    json.insert( QStringLiteral( "verdict" ), verdictString() );
    json.insert( QStringLiteral( "resource_kind" ), resourceKindString() );

    QJsonObject identity;
    identity.insert( QStringLiteral( "token" ), identityToken );
    identity.insert( QStringLiteral( "strength" ), identityStrength );
    identity.insert( QStringLiteral( "size_bytes" ),
                     static_cast<qint64>( identitySizeBytes ) );
    identity.insert( QStringLiteral( "hashed_bytes" ),
                     static_cast<qint64>( identityHashedBytes ) );
    json.insert( QStringLiteral( "identity" ), identity );

    QJsonObject dedup;
    dedup.insert( QStringLiteral( "already_registered" ), alreadyRegistered );
    if ( alreadyRegistered )
    {
        dedup.insert( QStringLiteral( "existing_asset_id" ), existingAssetId );
        dedup.insert( QStringLiteral( "existing_asset_revision" ),
                      static_cast<qint64>( existingAssetRevision ) );
    }
    json.insert( QStringLiteral( "dedup" ), dedup );

    QJsonObject recognition;
    recognition.insert( QStringLiteral( "product_kind" ), productKind );
    recognition.insert( QStringLiteral( "adapter_id" ), adapterId );
    if ( !productId.isEmpty() )
        recognition.insert( QStringLiteral( "product_id" ), productId );
    if ( !candidateAdapterIds.isEmpty() )
        recognition.insert( QStringLiteral( "candidate_adapter_ids" ),
                            QJsonArray::fromStringList( candidateAdapterIds ) );
    if ( !completeness.isEmpty() )
    {
        recognition.insert( QStringLiteral( "completeness" ), completeness );
        if ( !missingConstituents.isEmpty() )
            recognition.insert( QStringLiteral( "missing_constituents" ),
                                QJsonArray::fromStringList( missingConstituents ) );
    }
    json.insert( QStringLiteral( "recognition" ), recognition );

    if ( resourceKind == ImportPreflightResourceKind::Raster ||
         resourceKind == ImportPreflightResourceKind::Product )
    {
        QJsonObject raster;
        raster.insert( QStringLiteral( "driver" ), driver );
        raster.insert( QStringLiteral( "width" ), width );
        raster.insert( QStringLiteral( "height" ), height );
        raster.insert( QStringLiteral( "band_count" ), bandCount );
        raster.insert( QStringLiteral( "crs_valid" ), crsValid );
        if ( !crsAuthid.isEmpty() )
            raster.insert( QStringLiteral( "crs_authid" ), crsAuthid );
        raster.insert( QStringLiteral( "has_geotransform" ), hasGeotransform );
        if ( hasExtent )
        {
            QJsonObject extent;
            extent.insert( QStringLiteral( "min_x" ), minX );
            extent.insert( QStringLiteral( "min_y" ), minY );
            extent.insert( QStringLiteral( "max_x" ), maxX );
            extent.insert( QStringLiteral( "max_y" ), maxY );
            raster.insert( QStringLiteral( "extent" ), extent );
        }
        QJsonObject semantics;
        auto putWhenSet = [&semantics]( const char *key, const QString &value )
        {
            if ( !value.isEmpty() )
                semantics.insert( QLatin1String( key ), value );
        };
        putWhenSet( "sensor", sensor );
        putWhenSet( "platform", platform );
        putWhenSet( "processing_level", processingLevel );
        putWhenSet( "radiometric_state", radiometricState );
        putWhenSet( "acquisition_time", acquisitionTime );
        if ( hasCloudCover )
            semantics.insert( QStringLiteral( "cloud_cover_percent" ), cloudCover );
        if ( hasGsd )
            semantics.insert( QStringLiteral( "gsd_meters" ), gsd );
        if ( !semantics.isEmpty() )
            raster.insert( QStringLiteral( "semantics" ), semantics );
        QJsonArray bandArray;
        for ( const ImportPreflightBandFact &band : bands )
            bandArray.append( band.toJson() );
        raster.insert( QStringLiteral( "bands" ), bandArray );
        if ( subdatasetCount > 0 )
        {
            raster.insert( QStringLiteral( "subdataset_count" ), subdatasetCount );
            QJsonArray subdatasetArray;
            for ( const QString &name : subdatasetNames )
                subdatasetArray.append( name );
            raster.insert( QStringLiteral( "subdataset_names" ), subdatasetArray );
        }
        json.insert( QStringLiteral( "raster" ), raster );
    }

    if ( resourceKind == ImportPreflightResourceKind::Vector )
    {
        QJsonObject vector;
        vector.insert( QStringLiteral( "driver" ), driver );
        vector.insert( QStringLiteral( "layer_count" ), layerCount );
        if ( !layerNames.isEmpty() )
            vector.insert( QStringLiteral( "layer_names" ), QJsonArray::fromStringList( layerNames ) );
        json.insert( QStringLiteral( "vector" ), vector );
    }

    QJsonArray findingArray;
    for ( const ImportPreflightFinding &entry : findings )
        findingArray.append( entry.toJson() );
    json.insert( QStringLiteral( "findings" ), findingArray );
    return json;
}

// R30-T03 WP07: preflight of ONE explicitly selected container member
// (`NETCDF:"/abs/file.nc":tas`). @p colon is the index of the first ':' of the
// spelling and @p rest everything after it (starts with the quoted container).
// The member is inspected as itself: the container must exist locally (a
// remote-wrapped container stays out of scope — no packets), identity is the
// foundation's subdataset token (the container's proven token qualified by the
// selector), dedup predicts on the CANONICAL spelling registration will key
// on, and the raster facts come from one read-only GDAL open of the member.
// A member's verdict is never NeedsUserChoice — the choice was the input.
static ImportPreflightReport inspectSubdatasetMember( const QString &path,
                                                      const providers::SubdatasetSpelling &parsed,
                                                      const DataManager *manager,
                                                      const ImportPreflight::Options &options )
{
    ImportPreflightReport report;
    report.path = path;
    const QString container = parsed.container;
    const QString member = parsed.member;
    if ( isRemoteSpelling( container ) )
    {
        addFinding( report, QStringLiteral( "import.remote_out_of_scope" ), severityInfo(),
                    QStringLiteral( "remote container: local member preflight not attempted "
                                    "(no network)" ),
                    QStringLiteral( "register the remote container directly; its open is "
                                    "deferred" ) );
        report.verdict = ImportPreflightVerdict::OutOfScope;
        return report;
    }
    const QFileInfo containerInfo( container );
    if ( !containerInfo.exists() )
    {
        addFinding( report, QStringLiteral( "import.path_missing" ), severityError(),
                    QStringLiteral( "the selected member's container does not exist: %1" )
                        .arg( container ),
                    QStringLiteral( "check the container path spelling before selecting a "
                                    "member" ) );
        report.verdict = ImportPreflightVerdict::Refused;
        return report;
    }
    report.canonicalPath = path.left( path.indexOf( QLatin1Char( ':' ) ) + 1 )
                           + QLatin1Char( '"' ) + containerInfo.canonicalFilePath()
                           + QLatin1Char( '"' ) + QLatin1Char( ':' ) + member;

    if ( options.probeIdentity )
    {
        geo::AssetIdentityOptions identityOptions;
        identityOptions.local.hashBytes = options.identityHashBytes;
        const geo::AssetIdentity identity =
            geo::assetIdentityToken( path.toStdString(), identityOptions );
        report.identityToken = QString::fromStdString( identity.token );
        report.identityStrength = QString::fromStdString( identity.strength );
        // A member's identity basis IS the container file (sd1: = container
        // token + selector), so the basis size reported is the container's.
        report.identitySizeBytes = static_cast<quint64>( containerInfo.size() );
        if ( !identity.provable() )
            addFinding( report, QStringLiteral( "import.identity_unprovable" ), severityWarning(),
                        QStringLiteral( "no provable identity could be computed for the "
                                        "selected member" ),
                        QStringLiteral( "re-import detection for this member stays "
                                        "path-based" ) );
    }

    if ( manager != nullptr && options.probeDedup )
    {
        const std::optional<AssetSnapshot> existing =
            manager->findByPath( report.canonicalPath );
        if ( existing )
        {
            report.alreadyRegistered = true;
            report.existingAssetId = existing->id().toString();
            report.existingAssetRevision = existing->revision().value();
            addFinding( report, QStringLiteral( "import.already_registered" ), severityWarning(),
                        QStringLiteral( "this member is already registered (asset %1, revision "
                                        "%2)" )
                            .arg( report.existingAssetId )
                            .arg( report.existingAssetRevision ),
                        QStringLiteral( "registerSource will reuse the existing asset and only "
                                        "re-resolve it when the structure changed" ) );
        }
    }

    try
    {
        const geo::RasterMetadata metadata = geo::inspectRaster( path.toStdString() );
        report.resourceKind = ImportPreflightResourceKind::Raster;
        fillFromRasterMetadata( report, metadata );
        addFinding( report, QStringLiteral( "import.subdataset_member" ), severityInfo(),
                    QStringLiteral( "explicitly selected container member %1 of %2" )
                        .arg( member, containerInfo.fileName() ) );
    }
    catch ( const geo::GeoError & )
    {
        addFinding( report, QStringLiteral( "import.unreadable" ), severityError(),
                    QStringLiteral( "the selected member is not an openable raster" ),
                    QStringLiteral( "check the member selector against the container preflight's "
                                    "subdataset_names list" ) );
    }

    appendRasterQualityFindings( report, true );
    report.verdict = hasErrorFinding( report ) ? ImportPreflightVerdict::Refused
                                               : ImportPreflightVerdict::Importable;
    return report;
}

ImportPreflightReport ImportPreflight::inspect( const QString &path, const DataManager *manager,
                                                const Options &options )
{
    ImportPreflightReport report;
    report.path = path;

    if ( path.trimmed().isEmpty() )
    {
        addFinding( report, QStringLiteral( "import.empty_path" ), severityError(),
                    QStringLiteral( "no source path was given" ) );
        report.verdict = ImportPreflightVerdict::Refused;
        return report;
    }

    if ( isRemoteSpelling( path ) )
    {
        // Doctrine: the preflight never emits packets. Remote sources keep
        // their dedicated registration paths (deferred network open).
        addFinding( report, QStringLiteral( "import.remote_out_of_scope" ), severityInfo(),
                    QStringLiteral( "remote spelling: local preflight not attempted (no network)" ),
                    QStringLiteral( "register the remote source directly; its open is deferred" ) );
        report.verdict = ImportPreflightVerdict::OutOfScope;
        return report;
    }

    // R30-T03 WP07: an explicitly selected container member
    // (`NETCDF:"/abs/file.nc":tas`) is inspected as the member itself: the
    // CONTAINER must exist locally, identity is the container's proven token
    // qualified by the member selector (the foundation's sd1: vocabulary),
    // and the raster facts come from one read-only GDAL open of the
    // spelling. The verdict of a member is never NeedsUserChoice — the
    // choice was the caller's input. The shared provider parser (one
    // grammar, no drifting copy — R1 review P3-4) also rejects an empty
    // member selector, which falls through to the plain-path branch.
    {
        const providers::SubdatasetSpelling parsed =
            providers::parseSubdatasetSpelling( path );
        if ( parsed.valid )
            return inspectSubdatasetMember( path, parsed, manager, options );
    }

    const QFileInfo info( path );
    if ( !info.exists() )
    {
        addFinding( report, QStringLiteral( "import.path_missing" ), severityError(),
                    QStringLiteral( "the source path does not exist" ),
                    QStringLiteral( "check the path spelling or relocate the file before import" ) );
        report.verdict = ImportPreflightVerdict::Refused;
        return report;
    }
    report.canonicalPath = info.canonicalFilePath();

    // --- proven identity (fail-closed: unprovable is reported, not guessed) --
    if ( options.probeIdentity )
    {
        geo::LocalIdentityOptions identityOptions;
        identityOptions.hashBytes = options.identityHashBytes;
        const geo::LocalIdentityToken token =
            geo::localIdentityToken( path.toStdString(), identityOptions );
        report.identityToken = QString::fromStdString( token.token );
        report.identityStrength = QString::fromStdString( token.strength );
        report.identitySizeBytes = static_cast<quint64>( token.sizeBytes );
        report.identityHashedBytes = static_cast<quint64>( token.hashedBytes );
        if ( !token.provable() )
            addFinding( report, QStringLiteral( "import.identity_unprovable" ), severityWarning(),
                        QStringLiteral( "no provable local identity could be computed" ),
                        QStringLiteral( "re-import detection for this source stays path-based" ) );
    }

    // --- dedup prediction (read-only; no registration happens here) ---------
    if ( manager != nullptr && options.probeDedup )
    {
        const std::optional<AssetSnapshot> existing = manager->findByPath( path );
        if ( existing )
        {
            report.alreadyRegistered = true;
            report.existingAssetId = existing->id().toString();
            report.existingAssetRevision = existing->revision().value();
            addFinding( report, QStringLiteral( "import.already_registered" ), severityWarning(),
                        QStringLiteral( "this source is already registered (asset %1, revision %2)" )
                            .arg( report.existingAssetId )
                            .arg( report.existingAssetRevision ),
                        QStringLiteral( "registerSource will reuse the existing asset and only "
                                        "re-resolve it when the structure changed" ) );
        }
    }

    // --- recognition through the production adapter registry ----------------
    const std::string stdPath = path.toStdString();
    geo::ProductAdapterRegistry &registry = geo::ProductAdapterRegistry::instance();
    std::vector<geo::ProductAdapter *> candidates;
    try
    {
        candidates = registry.adaptersAccepting( stdPath );
    }
    catch ( const std::exception & )
    {
        // accepts() is documented cheap/read-only; a throw here is treated as
        // "no candidates" and the generic inspection below still runs.
    }
    for ( const geo::ProductAdapter *candidate : candidates )
        report.candidateAdapterIds.append( QString::fromStdString( candidate->id() ) );

    // Ambiguity = more than one SPECIFIC adapter claims the path. The
    // GenericRaster fallback accepts every openable raster by design (the
    // documented first-match specificity rule), so it never creates an
    // ambiguity — only two competing PRODUCT families do.
    // adaptersAccepting() has already evaluated accepts() on every adapter,
    // so counting the full candidate vector adds no I/O and keeps the
    // diagnostic's claim count exact.
    int specificCandidates = 0;
    QString firstSpecific;
    for ( const geo::ProductAdapter *candidate : candidates )
    {
        if ( candidate->id() != "generic_raster" )
        {
            ++specificCandidates;
            if ( firstSpecific.isEmpty() )
                firstSpecific = QString::fromStdString( candidate->id() );
        }
    }
    if ( specificCandidates > 1 )
    {
        addFinding( report, QStringLiteral( "import.adapter_ambiguous" ), severityInfo(),
                    QStringLiteral( "%1 product adapter families claim this path; the first "
                                    "(%2) wins by registration order" )
                        .arg( specificCandidates )
                        .arg( firstSpecific ),
                    QStringLiteral( "confirm the intended product family before importing" ) );
    }

    bool recognizedAsProduct = false;
    geo::ProductMetadata productMetadata;
    if ( !candidates.empty() )
    {
        try
        {
            const geo::ProductAssets assets = candidates.front()->enumerate( stdPath );
            report.productKind = QString::fromUtf8( geo::productKindName( assets.kind ) );
            report.adapterId = QString::fromStdString( assets.adapterId );
            report.productId = QString::fromStdString( assets.productId );
            report.completeness = QLatin1String( geo::productCompletenessName( assets.completeness ) );
            for ( const std::string &missing : assets.missingConstituents )
                report.missingConstituents.append( QString::fromStdString( missing ) );
            if ( assets.kind != geo::ProductKind::GenericRaster )
                recognizedAsProduct = true;
            productMetadata = assets.metadata;
            if ( assets.completeness == geo::ProductCompleteness::PartialReadable )
                addFinding( report, QStringLiteral( "import.product_incomplete" ), severityWarning(),
                            QStringLiteral( "product is partially readable: %1 core constituent(s) missing" )
                                .arg( report.missingConstituents.size() ),
                            QStringLiteral( "restore the missing constituents or import with the "
                                            "documented gaps" ) );
            else if ( assets.completeness == geo::ProductCompleteness::Invalid )
                addFinding( report, QStringLiteral( "import.product_invalid" ), severityError(),
                            QStringLiteral( "product metadata is missing or unparseable for this family" ) );
            else if ( assets.completeness == geo::ProductCompleteness::UnsupportedVersion )
                addFinding( report, QStringLiteral( "import.product_unsupported_version" ), severityError(),
                            QStringLiteral( "product family recognized but its version is not understood" ) );
        }
        catch ( const geo::GeoError &error )
        {
            if ( error.code() == geo::ErrorCode::UnsupportedProduct )
            {
                addFinding( report, QStringLiteral( "import.product_unsupported" ), severityError(),
                            QString::fromUtf8( error.what() ) );
            }
            // Any other enumerate() failure falls through: the generic
            // raster/vector inspection below is the honest fallback (the
            // file may still be a perfectly importable plain dataset).
        }
    }

    // --- canonical metadata (one read-only GDAL open per kind) --------------
    bool opened = false;
    bool rasterFactsObserved = false;
    try
    {
        const geo::RasterMetadata metadata = geo::inspectRaster( stdPath );
        opened = true;
        rasterFactsObserved = true;
        report.resourceKind = recognizedAsProduct ? ImportPreflightResourceKind::Product
                                                  : ImportPreflightResourceKind::Raster;
        fillFromRasterMetadata( report, metadata );
        // Prefer the adapter's normalized metadata when both sides know it
        // (product adapters parse sidecars the generic open cannot see).
        if ( recognizedAsProduct )
        {
            if ( !productMetadata.productId.empty() )
                report.productId = QString::fromStdString( productMetadata.productId );
            if ( !productMetadata.sensor.empty() )
                report.sensor = QString::fromStdString( productMetadata.sensor );
            if ( !productMetadata.platform.empty() )
                report.platform = QString::fromStdString( productMetadata.platform );
            if ( !productMetadata.processingLevel.empty() )
                report.processingLevel = QString::fromStdString( productMetadata.processingLevel );
            if ( !productMetadata.acquisitionTime.empty() )
                report.acquisitionTime = QString::fromStdString( productMetadata.acquisitionTime );
            if ( !productMetadata.radiometricState.empty() )
                report.radiometricState = QString::fromStdString( productMetadata.radiometricState );
            if ( productMetadata.hasCloudCover )
            {
                report.hasCloudCover = true;
                report.cloudCover = productMetadata.cloudCover;
            }
            if ( productMetadata.hasResolution )
            {
                report.hasGsd = true;
                report.gsd = productMetadata.resolutionMeters;
            }
        }
        if ( report.subdatasetCount > 0 )
            addFinding( report, QStringLiteral( "import.container_subdatasets" ), severityWarning(),
                        QStringLiteral( "dataset is a container with %1 subdataset(s)" )
                            .arg( report.subdatasetCount ),
                        QStringLiteral( "import an explicit member: pass one of this report's "
                                        "subdataset_names spellings (e.g. "
                                        "NETCDF:\"/abs/file.nc\":variable) to the preflight "
                                        "and the import; registering the container keeps it at "
                                        "file level" ) );
    }
    catch ( const geo::GeoError & )
    {
        try
        {
            const geo::VectorMetadata metadata = geo::inspectVector( stdPath );
            opened = true;
            report.resourceKind = ImportPreflightResourceKind::Vector;
            report.driver = QString::fromStdString( metadata.driver );
            report.layerCount = static_cast<int>( metadata.layers.size() );
            for ( const geo::VectorLayerInfo &layer : metadata.layers )
                report.layerNames.append( QString::fromStdString( layer.name ) );
        }
        catch ( const geo::GeoError &vectorError )
        {
            // A directory PRODUCT whose root is not directly openable is the
            // normal shape (SAFE containers, MTL scenes): the adapter already
            // enumerated and verified the constituents; registration goes
            // through the collection path. Only plain files are refusals.
            const bool healthyProduct =
                recognizedAsProduct && !report.completeness.isEmpty()
                && report.completeness != QLatin1String( "invalid" )
                && report.completeness != QLatin1String( "unsupported_version" );
            if ( healthyProduct )
            {
                addFinding( report, QStringLiteral( "import.directory_product_root" ),
                            severityInfo(),
                            QStringLiteral( "directory product: the root is not a directly "
                                            "openable dataset — constituents are enumerated "
                                            "by the %1 adapter" )
                                .arg( report.adapterId ),
                            QStringLiteral( "import through the collection path (per-constituent "
                                            "registration with completeness tracking)" ) );
            }
            else
            {
                addFinding( report, QStringLiteral( "import.unreadable" ), severityError(),
                            QStringLiteral( "source is neither an openable raster nor vector (%1)" )
                                .arg( QString::fromUtf8(
                                    geo::GeoError::errorCodeName( vectorError.code() ) ) ),
                            QStringLiteral( "verify the file format is supported and not "
                                            "corrupted" ) );
            }
        }
    }
    if ( !opened && report.resourceKind == ImportPreflightResourceKind::Unknown )
    {
        // A directory product whose constituents could not be opened directly
        // still deserves an honest kind label from the adapter verdict.
        if ( recognizedAsProduct )
            report.resourceKind = ImportPreflightResourceKind::Product;
    }

    appendRasterQualityFindings( report, rasterFactsObserved );

    if ( hasErrorFinding( report ) )
        report.verdict = ImportPreflightVerdict::Refused;
    else if ( needsUserChoice( report ) )
        report.verdict = ImportPreflightVerdict::NeedsUserChoice;
    else if ( opened || recognizedAsProduct )
        report.verdict = ImportPreflightVerdict::Importable;
    else
        report.verdict = ImportPreflightVerdict::Refused;
    return report;
}

ImportPreflightBatchReport ImportPreflight::inspectBatch( const QStringList &paths,
                                                          const DataManager *manager,
                                                          const Options &options )
{
    // R28-T02 WP04 batch preflight: one call, one machine-readable aggregate.
    // Every member report is the SAME per-source inspection the import path
    // uses (inspect) — the batch layer only counts and never reinterprets a
    // verdict, so a consumer cannot disagree with the single-source surface.
    // Sources are inspected in the caller's order; per-source failures stay
    // inside their reports (inspect never throws).
    ImportPreflightBatchReport batch;
    batch.reports.reserve( paths.size() );
    for ( const QString &path : paths )
        batch.reports.push_back( inspect( path, manager, options ) );
    return batch;
}

int ImportPreflightBatchReport::importableCount() const
{
    int n = 0;
    for ( const auto &report : reports )
        if ( report.verdict == ImportPreflightVerdict::Importable )
            ++n;
    return n;
}

int ImportPreflightBatchReport::needsUserChoiceCount() const
{
    int n = 0;
    for ( const auto &report : reports )
        if ( report.verdict == ImportPreflightVerdict::NeedsUserChoice )
            ++n;
    return n;
}

int ImportPreflightBatchReport::refusedCount() const
{
    int n = 0;
    for ( const auto &report : reports )
        if ( report.verdict == ImportPreflightVerdict::Refused )
            ++n;
    return n;
}

int ImportPreflightBatchReport::outOfScopeCount() const
{
    int n = 0;
    for ( const auto &report : reports )
        if ( report.verdict == ImportPreflightVerdict::OutOfScope )
            ++n;
    return n;
}

QJsonObject ImportPreflightBatchReport::toJson() const
{
    QJsonObject root;
    root.insert( QStringLiteral( "schema" ),
                 QStringLiteral( "sicnu.import.preflight.batch/%1" ).arg( kSchemaVersion ) );
    root.insert( QStringLiteral( "total" ), reports.size() );
    root.insert( QStringLiteral( "importable" ), importableCount() );
    root.insert( QStringLiteral( "needs_user_choice" ), needsUserChoiceCount() );
    root.insert( QStringLiteral( "refused" ), refusedCount() );
    root.insert( QStringLiteral( "out_of_scope" ), outOfScopeCount() );
    // Batch-level action guidance (the "可直接导入 / 需要明确选择 / 拒绝及原因"
    // triage WP04 promises): a batch where every source is importable needs
    // no decision; any needs-choice or refusal names the paths to act on.
    const QString action = refusedCount() > 0
                               ? QStringLiteral( "fix-or-drop-refused" )
                               : ( needsUserChoiceCount() > 0
                                       ? QStringLiteral( "resolve-choices" )
                                       : QStringLiteral( "import-ready" ) );
    root.insert( QStringLiteral( "suggested_action" ), action );
    QJsonArray array;
    for ( const auto &report : reports )
        array.append( report.toJson() );
    root.insert( QStringLiteral( "sources" ), array );
    return root;
}

} // namespace sicnu::data
