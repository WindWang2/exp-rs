// src/operators/rs/rs_spectral_reference_input.cpp — shared spectral reference seam
#include "rs_spectral_reference_input.h"

#include "operators/framework/rs_json_params.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/algorithms/spectral_library.h"
#include "operators/algorithms/spectral_resampling.h"
#include "operators/algorithms/spectral_table.h"
#include "operators/algorithms/spectral_wavelength.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>
#include <set>
#include <string>

namespace sicnu::operators::rs {

using namespace params;

namespace {

[[noreturn]] void refuse( ErrorCode code, const std::string &message )
{
    throw RSOperatorError( code, message );
}

QString gridExtentNm( const std::vector<float> &centers )
{
    if ( centers.empty() )
        return QStringLiteral( "without wavelengths" );
    return QStringLiteral( "[%1, %2] nm" )
        .arg( static_cast<double>( centers.front() ), 0, 'f', 1 )
        .arg( static_cast<double>( centers.back() ), 0, 'f', 1 );
}

SpectralWavelength::Grid gridOf( const std::vector<float> &centers,
                                 const std::vector<float> &fwhm )
{
    SpectralWavelength::Grid grid;
    grid.centersNm = centers;
    grid.fwhmNm = fwhm;
    return grid;
}

struct LoadedRows
{
    std::vector<std::vector<float>> spectra;
    std::vector<float> wavelengthsNm; ///< optional shared grid
    std::vector<float> fwhmNm;        ///< optional shared grid
    QStringList labels;
    QStringList materials;
    QString description;
    QString license;
    QString citation;
    bool synthetic = false;
    bool measured = false;
};

/// Parse a JSON file into either a spectral table or a library. Returns
/// false with a typed message when the content matches neither contract.
bool loadRowsFromPath( const QString &path, const QString &refKey, LoadedRows *out,
                       QString *error )
{
    QFile file( path );
    if ( !file.open( QIODevice::ReadOnly ) )
    {
        *error = QStringLiteral( "%1: cannot open spectral reference file: %2" )
                     .arg( refKey, path );
        return false;
    }
    // Read-nothing precheck: a JSON reference above this size cannot satisfy
    // the cell bound anyway (worst-case ~20 bytes per cell in JSON).
    constexpr qint64 kMaxReferenceFileBytes = 256LL * 1024LL * 1024LL;
    if ( file.size() > kMaxReferenceFileBytes )
    {
        *error = QStringLiteral( "%1: reference file is %2 bytes, above the %3-byte "
                                 "pre-read bound" )
                     .arg( refKey )
                     .arg( file.size() )
                     .arg( kMaxReferenceFileBytes );
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson( file.readAll(), &parseError );
    if ( parseError.error != QJsonParseError::NoError || !doc.isObject() )
    {
        *error = QStringLiteral( "%1: not a valid JSON spectral reference: %2 (%3)" )
                     .arg( refKey, path, parseError.errorString() );
        return false;
    }
    const QJsonObject root = doc.object();

    const QString kind = root[QStringLiteral( "kind" )].toString();
    if ( kind == SpectralTable::kKind )
    {
        SpectralTable::Table table;
        QString tableError;
        if ( !SpectralTable::loadValidated( path, &table, &tableError ) )
        {
            *error = QStringLiteral( "%1: %2" ).arg( refKey, tableError );
            return false;
        }
        out->spectra = table.spectra;
        out->wavelengthsNm = table.wavelengthsNm;
        out->fwhmNm = table.fwhmNm;
        out->labels = table.labels;
        out->materials = table.materials;
        out->description = QStringLiteral( "spectral table '%1' (%2 spectra x %3 bands)" )
                               .arg( table.id )
                               .arg( table.count() )
                               .arg( table.bandCount );
        if ( !table.labels.isEmpty() )
            out->description += QStringLiteral( ", labels [%1]" )
                                    .arg( table.labels.join( ", " ) );
        out->license = table.license;
        out->citation = table.citation;
        out->synthetic = table.provenance.synthetic;
        out->measured = !table.provenance.synthetic;
        return true;
    }

    // Library shape: root "entries" array. loadValidated applies the curation
    // rules; v1 libraries without an id still load.
    if ( root.contains( QStringLiteral( "entries" ) ) )
    {
        SpectralLibrary::Library library;
        QString libraryError;
        if ( !SpectralLibrary::Library::loadValidated( path, &library, &libraryError ) )
        {
            *error = QStringLiteral( "%1: %2" ).arg( refKey, libraryError );
            return false;
        }
        // Anti-abuse bound on the materialized rows (the library domain has
        // no entry-count bound of its own).
        long long cells = 0;
        for ( const auto &entry : library.entries )
            cells += static_cast<long long>( entry.spectrum.size() );
        if ( cells > SpectralTable::kMaxCells )
        {
            *error = QStringLiteral( "%1: library materializes %2 spectral cells, above "
                                     "the %3-cell bound" )
                         .arg( refKey )
                         .arg( cells )
                         .arg( SpectralTable::kMaxCells );
            return false;
        }
        out->spectra.reserve( static_cast<size_t>( library.entries.size() ) );
        QStringList materials;
        for ( const auto &entry : library.entries )
        {
            out->spectra.push_back( entry.spectrum );
            materials.append( entry.material );
            out->labels.append( entry.name );
        }
        out->materials = materials;
        out->wavelengthsNm = library.wavelengths();
        out->fwhmNm = library.fwhm();
        // Table-level claims stay conservative: a library is "synthetic" only
        // when every entry is, and the license echoes only when uniform.
        bool allSynthetic = !library.entries.isEmpty();
        bool anySynthetic = false;
        bool uniformLicense = !library.entries.isEmpty();
        bool anyLicense = false;
        QString firstLicense;
        for ( const auto &entry : library.entries )
        {
            allSynthetic = allSynthetic && entry.synthetic;
            anySynthetic = anySynthetic || entry.synthetic;
            if ( entry.license.isEmpty() )
            {
                // A licensed library with unlicensed entries does not echo a
                // single license — the echo stays conservative.
                uniformLicense = false;
                continue;
            }
            if ( firstLicense.isEmpty() )
                firstLicense = entry.license;
            anyLicense = true;
            if ( entry.license != firstLicense )
                uniformLicense = false;
        }
        out->synthetic = allSynthetic;
        out->measured = !allSynthetic && !anySynthetic;
        out->license = !anyLicense ? QString()
                       : ( uniformLicense ? firstLicense : QStringLiteral( "mixed" ) );
        out->description = QStringLiteral( "spectral library '%1' (%2 entries)" )
                               .arg( library.libraryId().isEmpty()
                                         ? QStringLiteral( "<unnamed>" )
                                         : library.libraryId() )
                               .arg( library.entries.size() );
        return true;
    }

    *error = QStringLiteral( "%1: unrecognized spectral reference (expected kind "
                             "\"%2\" or a spectral library): %3" )
                 .arg( refKey, SpectralTable::kKind, path );
    return false;
}

/// Apply a material filter to loaded library rows (no-op for an empty filter).
void applyMaterialFilter( const QStringList &filter, LoadedRows *rows )
{
    if ( filter.isEmpty() )
        return;
    const std::set<QString> wanted( filter.cbegin(), filter.cend() );

    std::vector<std::vector<float>> spectra;
    QStringList labels;
    QStringList materials;
    for ( int i = 0; i < rows->materials.size() && i < static_cast<int>( rows->spectra.size() );
          ++i )
    {
        if ( !wanted.count( rows->materials.at( i ) ) )
            continue;
        spectra.push_back( rows->spectra[static_cast<size_t>( i )] );
        labels.append( rows->labels.value( i ) );
        materials.append( rows->materials.at( i ) );
    }
    if ( spectra.empty() )
        refuse( ErrorCode::InvalidParameter,
                "libraryMaterials filter matched no entries; requested [" +
                    filter.join( ", " ).toStdString() + "] but the library offers [" +
                    rows->materials.join( ", " ).toStdString() + "]" );
    rows->spectra = std::move( spectra );
    rows->labels = labels;
    rows->materials = materials;
    rows->description += QStringLiteral( ", material filter [%1]" ).arg( filter.join( ", " ) );
}

/// Reconcile reference rows onto the input band grid; fills out->flat/width.
void reconcileWidths( const LoadedRows &rows, const RasterWavelengthGrid &inputGrid,
                      int inputBandCount, const char *refKey, const QString &path,
                      ResolvedSpectralReference *out )
{
    const int sourceWidth =
        rows.spectra.empty() ? 0 : static_cast<int>( rows.spectra.front().size() );
    const bool sourceHasGrid = !rows.wavelengthsNm.empty();

    if ( inputGrid.present && sourceHasGrid )
    {
        std::string reason;
        if ( !SpectralWavelength::rangesOverlap( inputGrid.grid,
                                                 gridOf( rows.wavelengthsNm, rows.fwhmNm ),
                                                 &reason ) )
        {
            refuse( ErrorCode::InvalidInputData,
                    std::string( refKey ) + ": " + reason + " — input " +
                        gridExtentNm( inputGrid.grid.centersNm ).toStdString() +
                        ", reference " + gridExtentNm( rows.wavelengthsNm ).toStdString() +
                        " (" + path.toStdString() + ")" );
        }

        const bool useGaussian = inputGrid.grid.hasFwhm() && !rows.fwhmNm.empty();
        if ( useGaussian )
        {
            SpectralResampling::CoverageReport coverage;
            if ( SpectralResampling::analyzeResamplingCoverage(
                     rows.wavelengthsNm.data(), static_cast<int>( rows.wavelengthsNm.size() ),
                     inputGrid.grid.centersNm.data(), inputGrid.grid.fwhmNm.data(),
                     inputBandCount, &coverage )
                 && coverage.partial > 0 )
            {
                refuse( ErrorCode::InvalidInputData,
                        std::string( refKey ) + ": " +
                            std::to_string( coverage.partial ) +
                            " input band(s) have edge-truncated Gaussian SRFs against "
                            "the reference wavelength grid; widen the reference coverage "
                            "or drop FWHM to use linear resampling (" +
                            path.toStdString() + ")" );
            }
        }
        // Resampling can widen every row: enforce the cell bound on the OUTPUT
        // shape (count x input-band-count), not just the source.
        const long long outCells = static_cast<long long>( rows.spectra.size() )
                                   * inputBandCount;
        if ( outCells > SpectralTable::kMaxCells )
            refuse( ErrorCode::InvalidInputData,
                    std::string( refKey ) + ": resampled reference would hold " +
                        std::to_string( outCells ) + " cells (count x input bands), above " +
                        "the " + std::to_string( SpectralTable::kMaxCells ) + "-cell bound; " +
                        "reduce the reference count or select fewer input bands" );
        out->flat.reserve( rows.spectra.size() * static_cast<size_t>( inputBandCount ) );
        std::vector<float> resampled( static_cast<size_t>( inputBandCount ), 0.0f );
        for ( size_t r = 0; r < rows.spectra.size(); ++r )
        {
            const auto &src = rows.spectra[r];
            const int srcBands = static_cast<int>( src.size() );
            if ( srcBands < 2 || static_cast<int>( rows.wavelengthsNm.size() ) != srcBands )
                refuse( ErrorCode::InvalidInputData,
                        std::string( refKey ) + ": spectrum " + std::to_string( r ) +
                            " lacks a usable wavelength grid for resampling (" +
                            path.toStdString() + ")" );
            const bool ok =
                useGaussian
                    ? SpectralResampling::resampleSpectrumGaussian(
                          src.data(), rows.wavelengthsNm.data(), srcBands,
                          inputGrid.grid.centersNm.data(), inputGrid.grid.fwhmNm.data(),
                          inputBandCount, resampled.data() )
                    : SpectralResampling::resampleSpectrum(
                          src.data(), rows.wavelengthsNm.data(), srcBands,
                          inputGrid.grid.centersNm.data(), inputBandCount, resampled.data() );
            if ( !ok )
                refuse( ErrorCode::InvalidInputData,
                        std::string( refKey ) + ": failed to resample spectrum " +
                            std::to_string( r ) + " onto the input band grid (" +
                            path.toStdString() + ")" );
            for ( int b = 0; b < inputBandCount; ++b )
                if ( !std::isfinite( resampled[static_cast<size_t>( b )] ) )
                    refuse( ErrorCode::InvalidInputData,
                            std::string( refKey ) + ": input band " +
                                std::to_string( b + 1 ) + " (" +
                                std::to_string( inputGrid.grid.centersNm[static_cast<size_t>( b )] ) +
                                " nm) lies outside the reference wavelength coverage " +
                                gridExtentNm( rows.wavelengthsNm ).toStdString() +
                                ", or the reference spectrum carries a non-finite value "
                                "within this band's SRF support; select input bands inside "
                                "the coverage and a finite reference (" +
                                path.toStdString() + ")" );
            out->flat.insert( out->flat.end(), resampled.begin(), resampled.end() );
        }
        out->width = inputBandCount;
        out->count = static_cast<int>( rows.spectra.size() );
        out->resampled = true;
        return;
    }

    // No wavelength reconciliation possible: exact width equality required.
    if ( sourceWidth != inputBandCount )
    {
        const char *missingSide = inputGrid.present
                                      ? "the reference lacks wavelength metadata"
                                      : "the input raster lacks WAVELENGTH band metadata";
        refuse( ErrorCode::InvalidParameter,
                std::string( refKey ) + ": reference width " +
                    std::to_string( sourceWidth ) + " != input band count " +
                    std::to_string( inputBandCount ) +
                    "; resampling requires wavelength metadata on both sides, but " +
                    missingSide + " (" + path.toStdString() + ")" );
    }
    for ( const auto &src : rows.spectra )
        out->flat.insert( out->flat.end(), src.begin(), src.end() );
    out->width = inputBandCount;
    out->count = static_cast<int>( rows.spectra.size() );
}

} // namespace

RasterWavelengthGrid RasterWavelengthGrid::read( const GdalDatasetWrapper &ds,
                                                 const std::vector<int> &bands,
                                                 QString *error )
{
    RasterWavelengthGrid result;
    std::vector<std::pair<double, std::string>> wavelengths;
    std::vector<std::pair<double, std::string>> fwhm;
    int withWavelength = 0;
    int withFwhm = 0;

    for ( int band : bands )
    {
        const QString wl = ds.bandMetadataItem( band, "WAVELENGTH" );
        if ( wl.isEmpty() )
        {
            wavelengths.emplace_back( 0.0, std::string() );
            continue;
        }
        ++withWavelength;
        bool ok = false;
        const double value = wl.toDouble( &ok );
        if ( !ok )
        {
            if ( error )
                *error = QStringLiteral( "band %1 WAVELENGTH is not numeric: %2" )
                             .arg( band )
                             .arg( wl );
            return result;
        }
        const QString units = ds.bandMetadataItem( band, "WAVELENGTH_UNITS" );
        wavelengths.emplace_back( value, units.toStdString() );

        // FWHM is optional per band; the grid helper treats an EMPTY vector
        // as "absent" (linear resampling fallback), so it is only built when
        // coverage turns out complete below.
        const QString fw = ds.bandMetadataItem( band, "FWHM" );
        if ( fw.isEmpty() )
            continue;
        ++withFwhm;
        const double fValue = fw.toDouble( &ok );
        if ( !ok )
        {
            if ( error )
                *error = QStringLiteral( "band %1 FWHM is not numeric: %2" )
                             .arg( band )
                             .arg( fw );
            return result;
        }
        const QString fUnits = ds.bandMetadataItem( band, "FWHM_UNITS" );
        fwhm.emplace_back( fValue, fUnits.toStdString() );
    }
    if ( withFwhm != withWavelength )
    {
        // Partial FWHM coverage cannot feed the Gaussian kernel; fall back to
        // linear resampling rather than refusing (FWHM is optional metadata).
        fwhm.clear();
    }

    if ( withWavelength == 0 )
        return result; // absent: a legal state, consumers demand width equality
    if ( withWavelength != static_cast<int>( bands.size() ) )
    {
        if ( error )
            *error = QStringLiteral( "partial wavelength metadata: %1 of %2 selected bands "
                                     "carry WAVELENGTH" )
                         .arg( withWavelength )
                         .arg( static_cast<int>( bands.size() ) );
        return result;
    }

    SpectralWavelength::Grid grid;
    const SpectralWavelength::Status status =
        SpectralWavelength::gridFromBandValues( wavelengths, fwhm, &grid );
    if ( status != SpectralWavelength::Status::Ok )
    {
        if ( error )
            *error = QStringLiteral( "invalid input wavelength grid: %1" )
                         .arg( SpectralWavelength::statusText( status ) );
        return result;
    }
    result.grid = std::move( grid );
    result.present = true;
    return result;
}

const float *ResolvedSpectralReference::single() const
{
    if ( count != 1 || flat.empty() )
        return nullptr;
    return flat.data();
}

ResolvedSpectralReference resolveSpectralReference(
    const Json::Value &params, const char *inlineKey, const char *refKey,
    const GdalDatasetWrapper &input, const std::vector<int> &bands,
    const RasterWavelengthGrid &inputGrid )
{
    Q_UNUSED( input ); // band metadata enters through inputGrid; kept for call-site clarity

    const int inputBandCount = static_cast<int>( bands.size() );

    const bool hasInline = params.isMember( inlineKey ) && params[inlineKey].isArray()
                           && !params[inlineKey].empty();
    const bool hasRef = params.isMember( refKey ) && params[refKey].isString()
                        && !params[refKey].asString().empty();
    const bool acceptsLibrary = std::string( inlineKey ) != "interference";
    const bool hasLibrary = acceptsLibrary
                            && params.isMember( "libraryPath" ) && params["libraryPath"].isString()
                            && !params["libraryPath"].asString().empty();

    int sources = 0;
    if ( hasInline )
        ++sources;
    if ( hasRef )
        ++sources;
    if ( hasLibrary )
        ++sources;
    const std::string alternatives = acceptsLibrary
                                         ? std::string( "'" ) + inlineKey + "', '" + refKey +
                                               "' or 'libraryPath'"
                                         : std::string( "'" ) + inlineKey + "' or '" + refKey + "'";
    if ( sources == 0 )
        refuse( ErrorCode::InvalidParameter,
                std::string( "one of " ) + alternatives + " is required" );
    if ( sources > 1 )
        refuse( ErrorCode::InvalidParameter,
                std::string( "ambiguous spectral reference: supply only one of " ) + alternatives );

    ResolvedSpectralReference out;

    if ( hasInline )
    {
        // Legacy contract: exact width match, no wavelength reconciliation.
        // Two inline shapes exist across the operators: a flat spectrum
        // (rs:matched_filter / rs:ace "target") and an array-of-arrays
        // (rs:sam_classify "refs", rs:spectral_unmixing "endmembers"). The
        // first element disambiguates; anything else is a typed refusal.
        const Json::Value &arr = params[inlineKey];
        const bool flat = arr[0].isNumeric();
        if ( flat )
        {
            if ( static_cast<int>( arr.size() ) != inputBandCount )
                refuse( ErrorCode::InvalidParameter,
                        std::string( inlineKey ) + " must be an array of " +
                            std::to_string( inputBandCount ) + " numbers (one per band), got " +
                            std::to_string( arr.size() ) );
            for ( Json::ArrayIndex b = 0; b < arr.size(); ++b )
            {
                if ( !arr[b].isNumeric() )
                    refuse( ErrorCode::InvalidParameter,
                            std::string( inlineKey ) + " contains a non-numeric value" );
                out.flat.push_back( static_cast<float>( arr[b].asDouble() ) );
            }
            out.width = inputBandCount;
            out.count = 1;
            out.sourceDescription = QStringLiteral( "inline %1 (single spectrum)" )
                                        .arg( inlineKey );
            return out;
        }
        // File-backed references are bounded by SpectralTable::kMaxCells;
        // the inline form materializes the same table, so it must honour the
        // same bound instead of growing with the JSON array (#2159).
        const long long maxInlineSpectra =
            SpectralTable::kMaxCells / std::max( 1, inputBandCount );
        if ( static_cast<long long>( arr.size() ) > maxInlineSpectra )
            refuse( ErrorCode::InvalidParameter,
                    std::string( inlineKey ) + " carries " +
                        std::to_string( arr.size() ) + " spectra; the " +
                        std::to_string( SpectralTable::kMaxCells ) +
                        "-cell bound allows at most " +
                        std::to_string( maxInlineSpectra ) +
                        " at this band count" );
        for ( Json::ArrayIndex r = 0; r < arr.size(); ++r )
        {
            const Json::Value &row = arr[r];
            if ( !row.isArray() || static_cast<int>( row.size() ) != inputBandCount )
                refuse( ErrorCode::InvalidParameter,
                        std::string( inlineKey ) + " spectrum " + std::to_string( r ) +
                            " must be an array of " + std::to_string( inputBandCount ) +
                            " numbers" );
            for ( Json::ArrayIndex b = 0; b < row.size(); ++b )
            {
                if ( !row[b].isNumeric() )
                    refuse( ErrorCode::InvalidParameter,
                            std::string( inlineKey ) + " spectrum " + std::to_string( r ) +
                                " contains a non-numeric value" );
                out.flat.push_back( static_cast<float>( row[b].asDouble() ) );
            }
        }
        out.width = inputBandCount;
        out.count = static_cast<int>( arr.size() );
        out.sourceDescription = QStringLiteral( "inline %1 (%2 spectra)" )
                                    .arg( inlineKey )
                                    .arg( out.count );
        return out;
    }

    const std::string path = hasLibrary ? params["libraryPath"].asString()
                                        : params[refKey].asString();
    const char *usedKey = hasLibrary ? "libraryPath" : refKey;
    LoadedRows rows;
    QString error;
    if ( !loadRowsFromPath( QString::fromStdString( path ), QString::fromLatin1( usedKey ),
                            &rows, &error ) )
        refuse( ErrorCode::InvalidParameter, error.toStdString() );
    if ( hasLibrary )
        applyMaterialFilter(
            [&params]() {
                QStringList filter;
                for ( const std::string &m : params::getStringArray( params, "libraryMaterials" ) )
                    filter.append( QString::fromStdString( m ) );
                return filter;
            }(),
            &rows );

    reconcileWidths( rows, inputGrid, inputBandCount, usedKey,
                     QString::fromStdString( path ), &out );

    out.labels = rows.labels;
    out.materials = rows.materials;
    out.sourceDescription = rows.description;
    out.license = rows.license;
    out.citation = rows.citation;
    out.synthetic = rows.synthetic;
    out.measured = rows.measured;
    return out;
}

Json::Value referenceInputSchemaProps( const char *inlineKey, const char *refKey,
                                       const char *inlineDescription )
{
    Json::Value props( Json::objectValue );

    Json::Value inlineArr( Json::objectValue );
    inlineArr["type"] = "array";
    // Nested shape: an array of arrays of band-count floats. Declaring the
    // items type is load-bearing: without it the registry adapter defaulted
    // the item type to String and the runtime validator rejected the
    // documented nested arrays (lab10 rs:sam_classify refs, 2027-01
    // certification). typeStringToDataType("array") degrades to Any (X-AG-06),
    // which is the honest constraint for the nesting DataType cannot express.
    inlineArr["items"]["type"] = "array";
    inlineArr["description"] = inlineDescription;
    props[inlineKey] = inlineArr;

    Json::Value ref( Json::objectValue );
    ref["type"] = "string";
    ref["description"] =
        "Path to a spectral-table artifact (exp-rs:spectral-table) or a spectral "
        "library JSON; wavelength metadata on both sides enables automatic resampling "
        "onto the input bands";
    props[refKey] = ref;

    Json::Value library( Json::objectValue );
    library["type"] = "string";
    library["description"] =
        "Path to a spectral library JSON (validated); use libraryMaterials to select entries";
    props["libraryPath"] = library;

    Json::Value materials( Json::objectValue );
    materials["type"] = "array";
    materials["description"] = "Material labels to select from the library (requires libraryPath)";
    materials["items"]["type"] = "string";
    props["libraryMaterials"] = materials;

    return props;
}

} // namespace sicnu::operators::rs
