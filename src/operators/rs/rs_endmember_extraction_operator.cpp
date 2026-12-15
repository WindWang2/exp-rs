/***************************************************************************
 * rs_endmember_extraction_operator.cpp  —  PPI endmember extraction RSOperator
 ***************************************************************************/
#include "rs_endmember_extraction_operator.h"

#include "operators/framework/rs_json_params.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/framework/rs_schema.h"
#include "processing/algorithms/endmember_extraction.h"
#include "processing/algorithms/portable_random.h"
#include "processing/algorithms/spectral_table.h"
#include "processing/algorithms/spectral_wavelength.h"
#include "processing/gdal/gdal_dataset_wrapper.h"

#include <QDateTime>
#include <QString>

#include <algorithm>
#include <cmath>
#include <limits>
#include <random>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// Absolute-path alias: this TU lives in sicnu::operators::rs, where a
// relative rs::algorithms lookup would resolve against the wrong namespace.
namespace r22portable = ::rs::algorithms::portable;

namespace sicnu::operators::rs {

using namespace params;

Json::Value RsEndmemberExtractionOperator::schema() const {
    using namespace schema;
    Json::Value props(Json::objectValue);
    props["input"] = makeRasterParam("input", "Input multi-band raster");
    props["nEndmembers"] = makeIntegerParam("nEndmembers", "Number of endmembers to extract", 0);
    props["projections"] = makeIntegerParam("projections", "Random projections (min 16)", 1000);
    props["endmembersOut"] = makeOutputParam(
        "endmembersOut",
        "Optional path for the endmember set as a typed spectral-table artifact "
        "(exp-rs:spectral-table) consumable by downstream workflow steps",
        "json");

    Json::Value outputs(Json::objectValue);
    outputs["endmembers"] = Json::Value(Json::objectValue);
    outputs["endmembers"]["type"] = "array";
    outputs["endmembers"]["description"] = "Extracted endmember spectra";
    outputs["indices"] = Json::Value(Json::objectValue);
    outputs["indices"]["type"] = "array";
    outputs["indices"]["description"] = "Source pixel index per endmember";

    Json::Value root = makeRootSchema(displayName(), description(), props, outputs);
    root["required"] = makeRequired({"input", "nEndmembers"});
    return root;
}

Json::Value RsEndmemberExtractionOperator::metadata() const {
    Json::Value meta(Json::objectValue);
    meta["group"] = group();
    meta["provider"] = "rs";
    meta["tags"] = Json::Value(Json::arrayValue);
    meta["tags"].append("endmember");
    meta["tags"].append("hyperspectral");
    meta["tags"].append("ppi");
    meta["purpose"] = "Extract the purest spectra of a scene by Pixel Purity Index "
                     "for spectral unmixing / matching.";
    meta["workflowHints"].append("Feed the returned endmembers into rs:spectral_unmixing "
                                 "or rs:sam_classify.");
    meta["workflowHints"].append("In workflows set endmembersOut: the artifact path lands in "
                                 "endmembersArtifact and binds to the next step via "
                                 "$<stepId>.endmembersArtifact -> endmembersRef / refsRef.");
    meta["workflowHints"].append("A step producing only the JSON artifact should set "
                                 "verificationPolicy=skip in the workflow definition "
                                 "(nothing raster/vector to verify).");
    meta["limitations"].append("PPI finds pixels at the data hull; it assumes endmembers "
                               "are present as pure pixels in the scene.");
    return meta;
}

Json::Value RsEndmemberExtractionOperator::executionEstimate() const {
    // MultiPassStreaming: 256x256 tile buffers (all bands BIP), the projection
    // directions (projections x bands) and per-pixel PPI counts (4 B/px) — no
    // full-scene pixel buffer. For a 1024x1024x4 float32 input: 4 MiB tile
    // buffers + 1000x4x8 B directions + 4 MiB counts ≈ 9 MiB regardless of
    // band-materialized pixel buffer.
    // Tile buffer (256x256xBIP) scales with the raster's band count; the
    // projection matrix with `projections x bands` doubles. Nominal numbers
    // below assume the 30-band guard of a typical scene.
    Json::Value est(Json::objectValue);
    est["tileWidth"] = 256;
    est["tileHeight"] = 256;
    est["estimatedRamBytes"] = 9437184; // ~9 MiB nominal at ~30 bands
    est["notes"] = "tile bytes = 256*256*bands*4; projections*bands*8 adds "
                   "projections=1000,bands=30 -> ~240 KiB; pixel-count int array "
                   "= 4 B/px. Wide-band cubes scale the tile term linearly.";
    return est;
}

Json::Value RsEndmemberExtractionOperator::run(const Json::Value& params,
                                               RSOperatorContext& context) {
    const std::string inputPath = requireString(params, "input");
    if (!fileExists(inputPath))
        throw RSOperatorError(ErrorCode::FileNotFound,
                              "Input raster not found: " + inputPath);

    const int nEndmembers = getInt(params, "nEndmembers", 0);
    if (nEndmembers < 1)
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "nEndmembers must be at least 1");
    const int projections = getInt(params, "projections", 1000);

    // Anti-abuse caps (typed refusals, not raw allocations): the projection
    // matrix and the endmember payload scale with these.
    constexpr int kMaxProjections = 100000;
    constexpr int kMaxEndmembers = 1024;
    if (projections > kMaxProjections)
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "projections must not exceed " + std::to_string(kMaxProjections));
    if (nEndmembers > kMaxEndmembers)
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "nEndmembers must not exceed " + std::to_string(kMaxEndmembers));

    ensureGdalInit();

    GdalDatasetWrapper ds;
    if (!ds.open(QString::fromStdString(inputPath)))
        throw RSOperatorError(ErrorCode::GdalError,
                              "Failed to open input raster: " + inputPath);

    const int width = ds.width();
    const int height = ds.height();
    const int bandCount = ds.bandCount();
    if (bandCount < 2)
        throw RSOperatorError(ErrorCode::InvalidInputData,
                              "Endmember extraction requires at least 2 bands, got "
                                  + std::to_string(bandCount));
    constexpr int kMaxPpiBands = 4096;
    if (bandCount > kMaxPpiBands)
        throw RSOperatorError(ErrorCode::InvalidInputData,
                              "PPI supports up to " + std::to_string(kMaxPpiBands) +
                                  " bands, got " + std::to_string(bandCount));

    const size_t pixelCount = static_cast<size_t>(width) * height;
    if (pixelCount > static_cast<size_t>(std::numeric_limits<int>::max()))
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "raster too large for endmember extraction "
                              "(pixel indices would exceed 2^31-1)");
    if (static_cast<size_t>(nEndmembers) > pixelCount)
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "nEndmembers exceeds the pixel count");
    if (projections < 16)
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "projections must be at least 16");

    // --- Streaming Pixel Purity Index (3 passes, memory-bounded). ----------
    // Reproduces EndmemberExtraction::pixelPurityIndex deterministically (same
    // RNG sequence, same extreme semantics) but keeps only O(tilePixels*bands
    // + projections*bands + sparse extrema bookkeeping) in memory instead of a
    // full pixelCount*bands float buffer plus pixel-indexed ranking arrays.
    constexpr int kTile = 256;
    const size_t maxTilePixels = static_cast<size_t>(kTile) * kTile;
    const size_t B = static_cast<size_t>(bandCount);
    std::vector<float> tileBip(maxTilePixels * B, 0.0f);
    std::vector<float> bandScratch(maxTilePixels);
    std::vector<int> bandList(bandCount);
    for (int b = 0; b < bandCount; ++b)
        bandList[b] = b + 1;

    auto streamTiles = [&](const auto &fn) {
        size_t cursor = 0;
        for (int y = 0; y < height; y += kTile)
        {
            const int h = std::min(kTile, height - y);
            for (int x = 0; x < width; x += kTile)
            {
                const int w = std::min(kTile, width - x);
                const size_t n = static_cast<size_t>(w) * h;
                context.throwIfCancelled();
                if (!ds.readWindowBip(bandList, x, y, w, h, tileBip.data()))
                {
                    for (int b = 0; b < bandCount; ++b)
                    {
                        if (!ds.readBandWindow(b + 1, x, y, w, h, bandScratch.data()))
                            throw RSOperatorError(ErrorCode::GdalError,
                                                  "Failed to read tile at (" +
                                                      std::to_string(x) + ", " + std::to_string(y) + ")");
                        for (size_t p = 0; p < n; ++p)
                            tileBip[p * B + static_cast<size_t>(b)] = bandScratch[p];
                    }
                }
                if (!fn(tileBip.data(), n, cursor))
                    return false;
                cursor += n;
            }
        }
        return true;
    };

    std::vector<float> noDataValues(bandCount, std::numeric_limits<float>::quiet_NaN());
    std::vector<bool> hasNoData(bandCount, false);
    for (int b = 0; b < bandCount; ++b)
    {
        bool hasNd = false;
        const double nd = ds.bandNoDataValue(b + 1, &hasNd);
        if (hasNd)
        {
            hasNoData[b] = true;
            noDataValues[b] = static_cast<float>(nd);
        }
    }

    auto isPixelValid = [&](const float *spec) {
        for (int b = 0; b < bandCount; ++b)
        {
            const float v = spec[b];
            if (!std::isfinite(v))
                return false;
            if (hasNoData[b] && (v == noDataValues[b] || std::isnan(v)))
                return false;
        }
        return true;
    };

    context.reportProgress(0.1, "PPI pass 1/3: mean");
    std::vector<double> mean(B, 0.0);
    std::vector<float> bandMin(B, 0.0f);
    std::vector<float> bandMax(B, 0.0f);
    uint64_t validPixelCount = 0;
    streamTiles([&](const float *tile, size_t n, size_t) {
        for (size_t p = 0; p < n; ++p)
        {
            const float *spec = tile + p * B;
            if (!isPixelValid(spec))
                continue;
            for (size_t b = 0; b < B; ++b)
            {
                const float v = spec[b];
                mean[b] += v;
                if (validPixelCount == 0)
                {
                    bandMin[b] = v;
                    bandMax[b] = v;
                }
                else
                {
                    if (v < bandMin[b])
                        bandMin[b] = v;
                    if (v > bandMax[b])
                        bandMax[b] = v;
                }
            }
            ++validPixelCount;
        }
        return true;
    });
    if (validPixelCount == 0)
        throw RSOperatorError(ErrorCode::InvalidInputData, "No valid pixels found in raster");
    bool hasVariance = false;
    for (size_t b = 0; b < B; ++b)
    {
        if (bandMax[b] > bandMin[b])
        {
            hasVariance = true;
            break;
        }
    }
    if (!hasVariance)
        throw RSOperatorError(ErrorCode::InvalidInputData,
                              "Zero-variance input: cannot extract endmembers");
    for (size_t b = 0; b < B; ++b)
        mean[b] /= static_cast<double>(validPixelCount);

    // Random projection directions — identical sequence to the full-scene
    // kernel (mt19937(42), portable normal01 Box-Muller, per-projection
    // normalize). normal01 replaces std::normal_distribution (#1685),
    // whose algorithm is implementation-defined and differed across STLs.
    std::mt19937 rng(42);
    std::vector<std::vector<double>> dirs(static_cast<size_t>(projections),
                                          std::vector<double>(bandCount));
    std::vector<bool> dirValid(static_cast<size_t>(projections), true);
    for (int proj = 0; proj < projections; ++proj)
    {
        double norm = 0.0;
        for (int b = 0; b < bandCount; ++b)
        {
            dirs[static_cast<size_t>(proj)][static_cast<size_t>(b)] =
                r22portable::normal01(rng);
            norm += dirs[static_cast<size_t>(proj)][static_cast<size_t>(b)]
                    * dirs[static_cast<size_t>(proj)][static_cast<size_t>(b)];
        }
        norm = std::sqrt(norm);
        if (norm < 1e-12)
        {
            dirValid[static_cast<size_t>(proj)] = false;
            continue;
        }
        for (double &v : dirs[static_cast<size_t>(proj)])
            v /= norm;
    }

    context.reportProgress(0.45, "PPI pass 2/3: projection extremes");
    std::vector<size_t> minP(static_cast<size_t>(projections), 0);
    std::vector<size_t> maxP(static_cast<size_t>(projections), 0);
    std::vector<double> minV(static_cast<size_t>(projections), 0.0);
    std::vector<double> maxV(static_cast<size_t>(projections), 0.0);
    bool firstPixel = true;
    std::vector<double> centered( static_cast<size_t>( bandCount ) );
    streamTiles([&](const float *tile, size_t n, size_t base) {
        for (size_t p = 0; p < n; ++p)
        {
            const float *spectrum = tile + p * B;
            if (!isPixelValid(spectrum))
                continue;
            for (int b = 0; b < bandCount; ++b)
                centered[static_cast<size_t>(b)] = static_cast<double>(spectrum[b]) - mean[static_cast<size_t>(b)];

            const size_t globalPixel = base + p;
            if (firstPixel)
            {
                for (int proj = 0; proj < projections; ++proj)
                {
                    if (!dirValid[static_cast<size_t>(proj)])
                        continue;
                    const double *dir = dirs[static_cast<size_t>(proj)].data();
                    double v = 0.0;
                    for (int b = 0; b < bandCount; ++b)
                        v += dir[b] * centered[static_cast<size_t>(b)];
                    minV[static_cast<size_t>(proj)] = v;
                    maxV[static_cast<size_t>(proj)] = v;
                    minP[static_cast<size_t>(proj)] = globalPixel;
                    maxP[static_cast<size_t>(proj)] = globalPixel;
                }
                firstPixel = false;
            }
            else
            {
                for (int proj = 0; proj < projections; ++proj)
                {
                    if (!dirValid[static_cast<size_t>(proj)])
                        continue;
                    const double *dir = dirs[static_cast<size_t>(proj)].data();
                    double v = 0.0;
                    for (int b = 0; b < bandCount; ++b)
                        v += dir[b] * centered[static_cast<size_t>(b)];
                    if (v < minV[static_cast<size_t>(proj)])
                    {
                        minV[static_cast<size_t>(proj)] = v;
                        minP[static_cast<size_t>(proj)] = globalPixel;
                    }
                    if (v > maxV[static_cast<size_t>(proj)])
                    {
                        maxV[static_cast<size_t>(proj)] = v;
                        maxP[static_cast<size_t>(proj)] = globalPixel;
                    }
                }
            }
        }
        return true;
    });

    // Tally the extreme hits sparsely. At most two pixels per projection can
    // carry a non-zero PPI count, while a dense pixel-indexed counts vector
    // costs 4 B/px (about 8 GiB at the legacy 2^31-pixel guard) before the
    // ranking pass allocates again. The sparse representation preserves the
    // exact ordering contract — positive counts first (count desc, index
    // asc), then zero-count valid pixels in raster order — with memory
    // proportional to `projections`, not raster size.
    std::unordered_map<size_t, int> sparseCounts;
    sparseCounts.reserve(static_cast<size_t>(projections) * 2);
    for (int proj = 0; proj < projections; ++proj)
    {
        if (!dirValid[static_cast<size_t>(proj)])
            continue;
        ++sparseCounts[static_cast<size_t>(minP[static_cast<size_t>(proj)])];
        ++sparseCounts[static_cast<size_t>(maxP[static_cast<size_t>(proj)])];
    }

    std::vector<size_t> positiveOrder;
    positiveOrder.reserve(sparseCounts.size());
    for (const auto &entry : sparseCounts)
        positiveOrder.push_back(entry.first);
    std::sort(positiveOrder.begin(), positiveOrder.end(), [&](size_t a, size_t b) {
        const int ca = sparseCounts.at(a);
        const int cb = sparseCounts.at(b);
        if (ca != cb)
            return ca > cb;
        return a < b;
    });

    const int take = static_cast<int>(std::min<uint64_t>(
        static_cast<uint64_t>(nEndmembers), validPixelCount));

    context.reportProgress(0.8, "PPI pass 3/3: extracting endmembers");
    EndmemberExtraction::EndmemberResult result;
    result.endmembers.resize(static_cast<size_t>(take) * bandCount);
    result.endmemberIndices.resize(take);

    // The per-pixel counts payload is part of the small-raster JSON contract.
    // Large rasters already report ppiCountsTruncated instead of serializing
    // the vector, so materialize the dense compatibility array only when it
    // can actually be emitted.
    constexpr size_t kMaxPpiCountsInJson = 65536;
    if (pixelCount <= kMaxPpiCountsInJson)
    {
        result.ppiCounts.assign(pixelCount, 0);
        for (const auto &entry : sparseCounts)
            if (entry.first < pixelCount)
                result.ppiCounts[entry.first] = entry.second;
    }

    std::unordered_map<size_t, int> slotByPixel;
    slotByPixel.reserve(static_cast<size_t>(take) * 2);
    size_t assigned = 0;
    for (size_t pixel : positiveOrder)
    {
        if (assigned >= static_cast<size_t>(take))
            break;
        const int slot = static_cast<int>(assigned++);
        slotByPixel.emplace(pixel, slot);
        result.endmemberIndices[static_cast<size_t>(slot)] = static_cast<int>(pixel);
    }

    size_t extracted = 0;
    streamTiles([&](const float *tile, size_t n, size_t base) {
        for (size_t p = 0; p < n; ++p)
        {
            const size_t pixel = base + p;
            const float *spectrum = tile + p * B;
            int slot = -1;
            if (const auto it = slotByPixel.find(pixel); it != slotByPixel.end())
            {
                slot = it->second;
            }
            else if (assigned < static_cast<size_t>(take)
                     && sparseCounts.find(pixel) == sparseCounts.end()
                     && isPixelValid(spectrum))
            {
                // Every zero-count valid pixel ties at count 0, so raster
                // scan order is exactly the legacy index-ascending tie-break.
                slot = static_cast<int>(assigned++);
                slotByPixel.emplace(pixel, slot);
                result.endmemberIndices[static_cast<size_t>(slot)] = static_cast<int>(pixel);
            }
            if (slot < 0)
                continue;
            for (int b = 0; b < bandCount; ++b)
                result.endmembers[static_cast<size_t>(slot) * bandCount + b] = spectrum[b];
            ++extracted;
        }
        return extracted < static_cast<size_t>(take);
    });
    if (extracted != static_cast<size_t>(take))
        throw RSOperatorError(ErrorCode::ComputationError,
                              "PPI endmember extraction did not encounter every selected pixel");

    // Optional typed artifact output: the endmember set as a spectral table,
    // consumable by downstream steps through refsRef/endmembersRef.
    const std::string endmembersOut = getString(params, "endmembersOut", "");
    if (!endmembersOut.empty())
    {
        SpectralTable::Table table;
        table.id = QStringLiteral("ppi-endmembers");
        table.bandCount = bandCount;
        table.spectra.resize(static_cast<size_t>(take));
        for (int e = 0; e < take; ++e)
        {
            table.spectra[static_cast<size_t>(e)].reserve(static_cast<size_t>(bandCount));
            for (int b = 0; b < bandCount; ++b)
                table.spectra[static_cast<size_t>(e)].push_back(
                    result.endmembers[static_cast<size_t>(e) * bandCount + b]);
            table.labels.append(QStringLiteral("endmember_%1").arg(e + 1));
        }
        // Carry the raster's wavelength axis when it declares one.
        std::vector<std::pair<double, std::string>> wavelengths;
        bool allWavelengths = true;
        for (int b = 0; b < bandCount && allWavelengths; ++b)
        {
            const QString wl = ds.bandMetadataItem(b + 1, "WAVELENGTH");
            if (wl.isEmpty())
            {
                allWavelengths = false;
                break;
            }
            bool ok = false;
            const double value = wl.toDouble(&ok);
            if (!ok)
            {
                allWavelengths = false;
                break;
            }
            wavelengths.emplace_back(
                value, ds.bandMetadataItem(b + 1, "WAVELENGTH_UNITS").toStdString());
        }
        if (allWavelengths)
        {
            SpectralWavelength::Grid grid;
            if (SpectralWavelength::gridFromBandValues(wavelengths, {}, &grid)
                == SpectralWavelength::Status::Ok)
                table.wavelengthsNm = grid.centersNm;
        }
        table.provenance.sourceOperator = "rs:endmember_extraction";
        table.provenance.sourceInput = QString::fromStdString(inputPath);
        table.provenance.synthetic = false;
        table.provenance.derived = true;
        table.provenance.createdAtMs = QDateTime::currentMSecsSinceEpoch();
        {
            Json::Value paramLog(Json::objectValue);
            paramLog["nEndmembers"] = nEndmembers;
            paramLog["projections"] = projections;
            Json::StreamWriterBuilder builder;
            builder["indentation"] = "";
            table.provenance.parameters =
                QString::fromStdString(Json::writeString(builder, paramLog));
        }
        QStringList tableErrors;
        if (!SpectralTable::validate(table, &tableErrors))
            throw RSOperatorError(
                ErrorCode::ComputationError,
                "Generated endmember table failed validation: " +
                    tableErrors.join("; ").toStdString());
        QString saveError;
        if (!SpectralTable::save(table, QString::fromStdString(endmembersOut), &saveError))
            throw RSOperatorError(ErrorCode::FileNotWritable, saveError.toStdString());
    }

    ds.close();
    context.reportProgress(1.0, "Endmember extraction complete");

    Json::Value json(Json::objectValue);
    Json::Value ends(Json::arrayValue);
    for (int e = 0; e < take; ++e)
    {
        Json::Value spectrum(Json::arrayValue);
        for (int b = 0; b < bandCount; ++b)
            spectrum.append(result.endmembers[static_cast<size_t>(e) * bandCount + b]);
        ends.append(spectrum);
    }
    json["endmembers"] = ends;
    Json::Value indices(Json::arrayValue);
    for (int index : result.endmemberIndices)
        indices.append(index);
    json["indices"] = indices;
    if (pixelCount <= kMaxPpiCountsInJson)
    {
        Json::Value countsJson(Json::arrayValue);
        for (int c : result.ppiCounts)
            countsJson.append(c);
        json["ppiCounts"] = countsJson;
    }
    else
    {
        json["ppiCountsTruncated"] = true;
    }
    if (!endmembersOut.empty())
        json["endmembersArtifact"] = endmembersOut;
    return json;
}

} // namespace sicnu::operators::rs
