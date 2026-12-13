/***************************************************************************
 * rs_mosaic_operator.h  —  Multi-raster mosaic RSOperator
 ***************************************************************************/
#pragma once

#include "operators/framework/rs_operator.h"

namespace sicnu::operators::rs {

/**
 * rs:mosaic — mosaic multiple co-registered single-band rasters into one.
 *
 * Inputs must share CRS and roughly compatible pixel size. Band 1 of each
 * input is read as float and merged via streaming window merge (last-valid
 * wins: later inputs overwrite earlier valid pixels, with CRS/pixel-size/
 * rotation guards and sentinel gap-fill). The
 * standalone Mosaic::merge kernel in processing/algorithms/mosaic.cpp is a
 * legacy in-memory reference used by the panel path; the production rs:mosaic
 * operator implements its own tiled window loop.
 *
 * Parameters:
 *   inputs  (array of string, required) Input raster paths
 *   output  (string, required)          Output GeoTIFF path
 */
class RsMosaicOperator : public RSOperator {
public:
    std::string name() const override { return "rs:mosaic"; }
    std::string displayName() const override { return "Raster Mosaic"; }
    std::string group() const override { return "composition"; }
    std::string description() const override {
        return "Mosaic multiple rasters (band 1) into a single GeoTIFF covering their union extent.";
    }
    /// Published with the Platform 11.0 determinism census: last-valid-wins
    /// overlap is deterministic in the declared input order; replay byte-identical
    /// (test_contract_determinism_11, disjoint-tile order invariance in
    /// test_verification_metamorphic_11).
    std::string determinismGrade() const override { return "bit-exact"; }

    Json::Value schema() const override;
    Json::Value metadata() const override;
    Json::Value executionEstimate() const override;
    /// Input-dependent estimate: union-extent output buffer + input buffers
    /// (probes the inputs; overflow-safe, capped like run()).
    Json::Value estimateExecution(const Json::Value& params) const override;
    Json::Value run(const Json::Value& params, RSOperatorContext& context) override;
};

} // namespace sicnu::operators::rs
