/***************************************************************************
 * rs_recode_operator.cpp  —  Class recode RSOperator
 ***************************************************************************/
#include "platform/jsonio.h"
#include "rs_recode_operator.h"

#include "rs_post_process.h"
#include "operators/framework/rs_json_params.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/framework/rs_schema.h"
#include "processing/gdal/gdal_dataset_wrapper.h"
#include "processing/gdal/gdal_multiband_block_stream.h"

#include <gdal_priv.h>
#include <QFileInfo>
#include <QDir>
#include <QMap>
#include <QString>
#include <QVector>
#include <QRgb>

#include <algorithm>
#include <charconv>
#include <limits>
#include <utility>
#include <vector>
#include <sstream>

namespace sicnu::operators::rs {

using namespace params;

namespace {

void loadRasterColorTable( const QString &path, QVector<QRgb> &table )
{
  table.clear();
  GDALAllRegister();
  GDALDataset *ds = static_cast<GDALDataset *>(
    GDALOpen( path.toUtf8().constData(), GA_ReadOnly ) );
  if ( !ds )
    return;
  GDALRasterBand *band = ds->GetRasterBand( 1 );
  GDALColorTable *ct = band ? band->GetColorTable() : nullptr;
  if ( ct )
  {
    const int n = ct->GetColorEntryCount();
    table.resize( std::max( 0, n ) );
    for ( int i = 0; i < n; ++i )
    {
      const GDALColorEntry *e = ct->GetColorEntry( i );
      if ( e )
        table[i] = qRgba( e->c1, e->c2, e->c3, e->c4 );
      else
        table[i] = qRgba( 0, 0, 0, 0 );
    }
  }
  GDALClose( ds );
}

/// Identity entries (old == new) are applied last so a merge onto a class
/// that also maps to itself keeps that class's color, not the highest
/// source id's (#2721). A pure rename still copies the old color.
void remappedColorTable( QVector<QRgb> &table, const QMap<int, int> &map )
{
  if ( table.isEmpty() || map.isEmpty() )
    return;

  QVector<QRgb> out = table;
  int maxNew = table.size() - 1;
  for ( auto it = map.constBegin(); it != map.constEnd(); ++it )
    maxNew = std::max( maxNew, it.value() );
  if ( maxNew >= out.size() )
    out.resize( maxNew + 1 );

  const auto paint = [&table, &out]( int oldId, int newId ) {
    if ( oldId >= 0 && oldId < table.size() && newId >= 0 )
      out[newId] = table[oldId];
  };
  for ( auto it = map.constBegin(); it != map.constEnd(); ++it )
  {
    if ( it.key() != it.value() )
      paint( it.key(), it.value() );
  }
  for ( auto it = map.constBegin(); it != map.constEnd(); ++it )
  {
    if ( it.key() == it.value() )
      paint( it.key(), it.value() );
  }
  table = std::move( out );
}

QMap<int, int> parseRecodeMap( const Json::Value &params )
{
  QMap<int, int> map;
  Json::Value mapValue;

  if ( params.isMember( "recode_map" ) )
    mapValue = params["recode_map"];
  else if ( params.isMember( "map" ) )
    mapValue = params["map"];
  else if ( params.isMember( "recode" ) )
    mapValue = params["recode"];

  if ( mapValue.isString() )
  {
    // #2759: bounded parse — depth pin + byte cap.
    Json::Value parsed;
    if ( sicnu::jsonio::parseBounded( mapValue.asString(), parsed, nullptr, 128, 16 * 1024 * 1024 ) && parsed.isObject() )
    {
      mapValue = parsed;
    }
  }

  if ( mapValue.isObject() )
  {
    for ( const auto &key : mapValue.getMemberNames() )
    {
      // R10-A/PR-12: distinguish key errors from value errors. A non-numeric
      // key maps nothing and stays tolerable; a malformed VALUE used to be
      // swallowed by the same catch(...) and the class remapping silently
      // vanished (classification semantics changed with exit success).
      // Value errors now refuse the whole mapping typed: integers only —
      // strings throw asInt(), fractional reals silently truncate.
      int srcId = 0;
      const char *keyBegin = key.data();
      const char *keyEnd = keyBegin + key.size();
      const auto parsed = std::from_chars( keyBegin, keyEnd, srcId );
      if ( parsed.ec != std::errc() || parsed.ptr != keyEnd )
        continue; // non-integer key: maps nothing (tolerated as before)
      const Json::Value &dst = mapValue[key];
      if ( !dst.isInt() )
        throw RSOperatorError(
          ErrorCode::InvalidParameter,
          "recode mapping '" + key + "' has a non-integer target value; class "
            "remappings must be integer -> integer (whole mapping refused, "
            "entries are never silently dropped)" );
      // The target is a USER-supplied class id: an unbounded value would be
      // resized into a huge palette vector later (remappedColorTable
      // maxNew+1) and can never index a GDAL color table anyway. Bound it
      // here even when no palette is written.
      if ( dst.asInt() < 0 || dst.asInt() > 65535 )
        throw RSOperatorError(
          ErrorCode::InvalidParameter,
          "recode mapping '" + key + "' targets class id " +
            std::to_string( dst.asInt() ) +
            "; recoded class ids must be in [0, 65535]" );
      map[srcId] = dst.asInt();
    }
  }

  return map;
}

} // namespace

Json::Value RsRecodeOperator::schema() const {
    using namespace schema;
    Json::Value props(Json::objectValue);
    props["input"] = makeRasterParam("input", "Input single-band classification label raster");
    props["output"] = makeOutputParam("output", "Output recoded raster path", "tif");
    props["recode_map"] = makeStringParam("recode_map", "Recode mapping dictionary {from_class_id: to_class_id}");
    // Contract Platform 9.0: the implementation still accepts these legacy
    // spellings of recode_map (params["map"] / params["recode"]); declaring
    // them keeps the schema equal to what run() actually consumes.
    {
        // run() consumes the mapping as a JSON object ({from: to}).
        const auto mappingParam = []( const char *name ) {
            using namespace schema;
            Json::Value p(Json::objectValue);
            p["name"] = name;
            p["type"] = "object";
            p["description"] = std::string( "Legacy alias of recode_map" );
            return p;
        };
        props["map"] = mappingParam( "map" );
        props["recode"] = mappingParam( "recode" );
    }

    Json::Value outputs(Json::objectValue);
    outputs["output"] = makeRasterParam("output", "Output raster path");

    Json::Value root = makeRootSchema(displayName(), description(), props, outputs);
    root["required"] = makeRequired({"input"});
    return root;
}

Json::Value RsRecodeOperator::metadata() const {
    Json::Value meta(Json::objectValue);
    meta["group"] = group();
    meta["displayName"] = displayName();
    meta["description"] = description();
    meta["tags"].append("classification");
    meta["tags"].append("postprocess");
    meta["tags"].append("recode");
    meta["purpose"] = "Remap integer class labels according to a recode mapping table.";
    meta["prerequisites"].append("Input raster must be a single-band integer classification raster.");
    return meta;
}

Json::Value RsRecodeOperator::executionEstimate() const {
    // FullRaster (base policy): the label raster is loaded into a CV_32S
    // cv::Mat and recode writes a second full CV_32S output, i.e.
    // 2 x 1024 x 1024 x 4 B for a typical 1024x1024 input.
    Json::Value estimate(Json::objectValue);
    estimate["tileWidth"] = 0;         // full-raster processing: tiling not applicable
    estimate["tileHeight"] = 0;
    estimate["estimatedRamBytes"] = 2 * 1024 * 1024 * 4; // ~8 MiB
    return estimate;
}

Json::Value RsRecodeOperator::run(const Json::Value& params, RSOperatorContext& context) {
    if (!params.isObject()) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "Operator parameters must be a JSON object");
    }

    const std::string inputPath = requireString(params, "input");
    if (!fileExists(inputPath)) {
        throw RSOperatorError(ErrorCode::FileNotFound,
                              "Input raster not found: " + inputPath);
    }

    std::string outputPath = getString(params, "output", "");
    if (outputPath.empty()) {
        QFileInfo fi(QString::fromStdString(inputPath));
        outputPath = fi.dir().filePath(fi.completeBaseName() + QStringLiteral("_recode.tif")).toStdString();
    }

    const QMap<int, int> recodeMap = parseRecodeMap(params);
    if (recodeMap.isEmpty()) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "recode_map must contain at least one valid {from_class: to_class} mapping");
    }
    // Flat copy for the per-pixel sweeps: class maps are tiny (cache-resident),
    // so a linear scan over contiguous pairs beats a tree walk per pixel.
    // Semantics are identical to QMap::value(lbl, lbl).
    std::vector<std::pair<int, int>> flatMap;
    flatMap.reserve( static_cast<size_t>( recodeMap.size() ) );
    for ( auto it = recodeMap.cbegin(); it != recodeMap.cend(); ++it )
        flatMap.emplace_back( it.key(), it.value() );
    auto mapLabel = [&flatMap](int lbl) -> int {
        for (const auto &mapping : flatMap) {
            if (mapping.first == lbl)
                return mapping.second;
        }
        return lbl;
    };

    context.logInfo("Running class recode on " + inputPath);
    context.reportProgress(0.1, "Loading classification label raster");

    context.throwIfCancelled();
    context.reportProgress(0.3, "Recoding class labels");

    // Streaming execution (#665, ADR 0124 grade bit-exact): pass 1 sweeps the
    // raster in row-blocks to learn the recoded value range (the save-side
    // dtype policy is a function of the OUTPUT values), pass 2 streams the
    // mapping again and writes each block. Output values are bit-identical to
    // the former full-raster path; only the memory profile changed.
    GdalDatasetWrapper inDs;
    if (!inDs.open(QString::fromStdString(inputPath))) {
        throw RSOperatorError(ErrorCode::GdalError,
                              "Failed to open label raster: " + inputPath);
    }
    const int width = inDs.width();
    const int height = inDs.height();
    const int blockRows = std::max(1, std::min(256, height));
    const size_t blockSize = static_cast<size_t>(width) * blockRows;

    // #2769: a GDAL-declared FINITE integer NoData is declared void, not a
    // class. It used to flow through toLabel and participate in the dtype
    // range scan, and the output carried no NoData declaration. The sentinel
    // now bypasses mapping and range statistics, passes through to the
    // output, and is re-declared there. Only sentinels that are exact
    // integers representable in BOTH float32 reads (|v| <= 2^24) and Int32
    // output can ride through verbatim — huge float sentinels (-3.4e38),
    // fractional sentinels (-0.5) or beyond-mantissa integers would overflow
    // static_cast<int> (UB) or collide with neighbouring labels, so they
    // keep the toLabel typed InvalidInputData refusal (D-015).
    bool hasInputNoData = false;
    const double declaredNoData = inDs.bandNoDataValue(1, &hasInputNoData);
    constexpr double kMaxExactFloatInt = 16777216.0; // 2^24
    if (!(hasInputNoData && std::isfinite(declaredNoData)
           && declaredNoData == std::floor(declaredNoData)
           && declaredNoData >= -kMaxExactFloatInt && declaredNoData <= kMaxExactFloatInt))
        hasInputNoData = false;
    const float inputSentinel =
        hasInputNoData ? static_cast<float>(declaredNoData)
                       : std::numeric_limits<float>::quiet_NaN();

    // A class id that collides with the declared NoData sentinel would be
    // written successfully and then read back as void by every downstream
    // GDAL consumer. Recode is a class remap, not a masking operator: refuse
    // the collision instead of silently deleting a category (#2959).
    if (hasInputNoData) {
        for (auto it = recodeMap.cbegin(); it != recodeMap.cend(); ++it) {
            // Sentinel-sourced entries are inert: declared void pixels bypass
            // the mapping, so a full identity table may legitimately carry
            // NoData -> NoData without creating a valid class at that id.
            if (static_cast<double>(it.key()) != declaredNoData
                && static_cast<double>(it.value()) == declaredNoData) {
                throw RSOperatorError(
                    ErrorCode::InvalidParameter,
                    "recode mapping '" + std::to_string(it.key()) + "' targets class id "
                        + std::to_string(it.value())
                        + ", which equals the input NoData value; use an explicit masking "
                          "operator to invalidate pixels instead of recoding a class to NoData");
            }
        }
    }

    // Float read windows deliver exact values for Byte/UInt16 label rasters,
    // but a float NoData sentinel (e.g. -3.4e38) or NaN must never reach the
    // int cast: converting an out-of-range float is UB (x86 cvttss2si yields
    // INT_MIN), and the garbage would masquerade as a real class in a
    // classification deliverable. Labels are integral by definition — refuse
    // the run and point at the masking operators instead (parity with the
    // majority filter's cast guard, #700).
    auto toLabel = [&](float fv) -> int {
        if (!std::isfinite(fv) || fv < -2147483648.0f || fv >= 2147483648.0f
            || fv != std::floor(fv)) {
            throw RSOperatorError(
                ErrorCode::InvalidInputData,
                "Label band contains a value that is not a float32-exact "
                "integer class (NaN, infinity, a fractional value, a float "
                "sentinel, or a label beyond the float32-exact int32 range). "
                "Recode expects an integral class map — mask non-class pixels "
                "first (rs:apply_mask / rs:qa_mask).");
        }
        return static_cast<int>(fv);
    };

    // Pass 1: recoded value range. Input values are read through a float
    // window (GdalDatasetWrapper's conversion read): exact for Byte/UInt16
    // label rasters; Int32 labels beyond the float mantissa (> 2^24) would
    // lose precision — pathological for class maps, noted here so the
    // boundary is explicit.
    double outMin = std::numeric_limits<double>::max();
    double outMax = std::numeric_limits<double>::lowest();
    {
        std::vector<float> block(blockSize);
        for (int y0 = 0; y0 < height; y0 += blockRows) {
            context.throwIfCancelled();
            const int rows = std::min(blockRows, height - y0);
            const size_t n = static_cast<size_t>(width) * rows;
            if (!inDs.readBandWindow(1, 0, y0, width, rows, block.data())) {
                throw RSOperatorError(ErrorCode::GdalError,
                                      "Failed to read label band: " + inputPath);
            }
            for (size_t i = 0; i < n; ++i) {
                if (hasInputNoData && block[i] == inputSentinel)
                    continue; // declared void: excluded from the range scan
                const int v = mapLabel(toLabel(block[i]));
                outMin = std::min(outMin, static_cast<double>(v));
                outMax = std::max(outMax, static_cast<double>(v));
            }
        }
    }
    if (outMin > outMax) { // empty raster guard
        outMin = 0;
        outMax = 0;
    }

    // Dtype policy mirrors saveLabelRaster (ADR 0019 S4): Byte / UInt16 /
    // Int32 by output range; negative labels force Int32. The carried
    // NoData sentinel must also stay representable in the chosen dtype
    // (#2769) — it rides through to the output even though it never
    // participated in the range scan.
    GDALDataType gdt = GDT_Byte;
    if (outMin < 0.0 || outMax > 65535.0
        || (hasInputNoData && (declaredNoData < 0.0 || declaredNoData > 65535.0)))
        gdt = GDT_Int32;
    else if (outMax > 255.0 || (hasInputNoData && declaredNoData > 255.0))
        gdt = GDT_UInt16;

    QVector<QRgb> colorTable;
    loadRasterColorTable(QString::fromStdString(inputPath), colorTable);
    // A palette is attached only for Byte output, and setBandColorTable
    // no-ops on an empty table. The 16-bit bound exists to stop
    // remappedColorTable resizing to target+1; it does not apply when no
    // color table will be written (Int32 / UInt16, or no source palette).
    const bool writePalette = gdt == GDT_Byte && !colorTable.isEmpty();
    if (writePalette) {
        for (auto it = recodeMap.cbegin(); it != recodeMap.cend(); ++it) {
            const int dstId = it.value();
            if (dstId < 0 || dstId > 65535)
                throw RSOperatorError(
                    ErrorCode::InvalidParameter,
                    "recode mapping '" + std::to_string(it.key()) + "' target "
                        + std::to_string(dstId)
                        + " is outside the palette range [0, 65535]");
        }
        remappedColorTable(colorTable, recodeMap);
    }

    GdalStreamingOutput output(QString::fromStdString(outputPath), width, height, 1,
                               static_cast<int>(gdt), inDs.geoTransform(),
                               inDs.projection());
    if (!output.isOpen()) {
        throw RSOperatorError(ErrorCode::FileNotWritable,
                              "Failed to save recoded raster: " + outputPath);
    }
    if (gdt == GDT_Byte) {
        output.setBandColorTable(1, colorTable); // palette only for Byte output
    }
    // #2769: re-declare the carried NoData on the output so downstream
    // readers keep treating sentinel pixels as void.
    if (hasInputNoData)
        output.setBandNoDataValue(1, declaredNoData);

    // Pass 2: stream the mapping and write the output blocks. Any failure or
    // cancel must not leave a partial raster at the output path (#647).
    try {
    const int totalBlocks = (height + blockRows - 1) / blockRows;
    int blockIndex = 0;
    bool ok = true;
    {
        std::vector<float> block(blockSize);
        std::vector<int> outBlock(blockSize);
        std::vector<quint16> u16Block(blockSize);
        std::vector<quint8> u8Block(blockSize);
        for (int y0 = 0; y0 < height && ok; y0 += blockRows, ++blockIndex) {
            context.throwIfCancelled();
            const int rows = std::min(blockRows, height - y0);
            const size_t n = static_cast<size_t>(width) * rows;
            if (!inDs.readBandWindow(1, 0, y0, width, rows, block.data())) {
                throw RSOperatorError(ErrorCode::GdalError,
                                      "Failed to read label band: " + inputPath);
            }
            // Fused map + typed-store: the pass used to fill the int block,
            // then copy it sample-by-sample into the typed block. Mapping and
            // narrowing are fused into one pass per output dtype (the pass-1
            // range scan already picked gdt, so narrowing here is exact —
            // labels are integral and the range guard chose the width).
            const GdalBlockStream::Tile tile{0, y0, width, rows, 0, width, rows,
                                             blockIndex, totalBlocks};
            const void *pixels = nullptr;
            if (gdt == GDT_Byte) {
                for (size_t i = 0; i < n; ++i)
                    u8Block[i] = (hasInputNoData && block[i] == inputSentinel)
                                     ? static_cast<quint8>(declaredNoData)
                                     : static_cast<quint8>(mapLabel(toLabel(block[i])));
                pixels = u8Block.data();
            } else if (gdt == GDT_UInt16) {
                for (size_t i = 0; i < n; ++i)
                    u16Block[i] = (hasInputNoData && block[i] == inputSentinel)
                                      ? static_cast<quint16>(declaredNoData)
                                      : static_cast<quint16>(mapLabel(toLabel(block[i])));
                pixels = u16Block.data();
            } else {
                for (size_t i = 0; i < n; ++i)
                    outBlock[i] = (hasInputNoData && block[i] == inputSentinel)
                                      ? static_cast<int>(declaredNoData)
                                      : mapLabel(toLabel(block[i]));
                pixels = outBlock.data();
            }
            // writeTile writes floats; typed label blocks go through the raw
            // window writer so the output keeps the label dtype.
            ok = output.writeTileRaw(1, tile, pixels, gdt);
            context.reportProgress(0.3 + 0.5 * (static_cast<double>(blockIndex + 1) / totalBlocks),
                                   "Recoding class labels");
        }
    }

    if (!ok) {
        output.abandon();
        throw RSOperatorError(ErrorCode::FileNotWritable,
                              "Failed to save recoded raster: " + outputPath);
    }
    QString closeError;
    if (!output.closeWithError(&closeError)) {
        throw RSOperatorError(ErrorCode::FileNotWritable,
                              "Failed to save recoded raster: " + closeError.toStdString());
    }
    } catch (...) {
        output.abandon();
        throw;
    }

    // Update and preserve sidecar JSON metadata if present
    QHash<int, RsClassDef> classDefs;
    if (RsPostProcess::loadClassMetaData(QString::fromStdString(inputPath), classDefs) && !classDefs.isEmpty()) {
        if (!recodeMap.isEmpty()) {
            QHash<int, RsClassDef> remappedDefs;
            for (auto it = classDefs.constBegin(); it != classDefs.constEnd(); ++it) {
                int oldId = it.key();
                int newId = mapLabel(oldId);
                const RsClassDef &oldDef = it.value();
                RsClassDef newDef( newId, oldDef.name(), oldDef.color() );
                if (!remappedDefs.contains(newId)) {
                    remappedDefs[newId] = newDef;
                }
            }
            RsPostProcess::saveClassMetaData(QString::fromStdString(outputPath), remappedDefs);
        } else {
            RsPostProcess::saveClassMetaData(QString::fromStdString(outputPath), classDefs);
        }
    }

    context.reportProgress(1.0, "Recode complete");

    Json::Value result(Json::objectValue);
    result["output"] = outputPath;
    return result;
}

} // namespace sicnu::operators::rs
