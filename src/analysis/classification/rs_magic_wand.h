// rs_magic_wand.h — Qt-free magic-wand region growing (UI3-03-F04 productization).
//
// The BFS flood fill that used to live inside the classification studio
// widget (rs::app::RsRoiMagicWandTool, readLayerPlanes + floodFillMask),
// extracted as a deep module: identical similarity metric (normalized
// squared Euclidean distance across bands vs the seed spectrum), identical
// traversal (FIFO queue, seed-visible marking, outbound-side truncation) and
// identical NoData policy (never seed, never grow through) — plus the
// production gaps the ledger asked for: an accepted-pixel budget with a
// typed partial-result mark, chunked block reads instead of one whole-layer
// materialization, a monotonic progress callback and a cooperative cancel
// token.
//
// This header is Qt-free: only std:: types; QgsRasterLayer appears solely
// as a forward-declared adapter parameter and the adapter implementation
// lives in the .cpp. Consumers on the GUI side (classification studio
// widget, RsMagicWandTool) turn the returned mask into QPainterPath /
// QPolygonF themselves.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

class QgsRasterLayer;

namespace sicnu::analysis
{

  /// Typed outcome of one growth run. The mask always holds exactly the
  /// pixels accepted before the run ended.
  enum class MagicWandStatus
  {
    /// Frontier exhausted; the region is the complete connected component.
    Complete,
    /// Partial: acceptedPixels == maxPixels while the frontier was still
    /// open (the legacy maxPixels truncation, now a typed mark).
    BudgetReached,
    /// Partial: the cancel token fired; pixels accepted so far are kept.
    Cancelled,
    /// Seed out of bounds or NoData — no growth was started, mask is empty.
    InvalidSeed,
    /// Null/empty raster, bad tolerance domain or connectivity not 4|8.
    InvalidInput,
  };

  struct MagicWandRegion
  {
      int width = 0;
      int height = 0;
      /// width*height row-major, 1 = accepted. Empty unless the status is
      /// Complete / BudgetReached / Cancelled.
      std::vector<uint8_t> mask;
      int acceptedPixels = 0;
      MagicWandStatus status = MagicWandStatus::InvalidInput;
  };

  struct MagicWandParams
  {
      int seedX = 0;
      int seedY = 0;
      /// Acceptance bound on the mean-per-band squared spectral distance to
      /// the SEED spectrum (dist2 <= tol*tol). Negative values reproduce the
      /// legacy behavior verbatim (squared, so the sign cancels).
      double spectralTolerance = 0.0;
      /// Accepted-pixel budget (the ledger's pixel budget: budget =
      /// acceptances, matching the legacy accepted < maxPixels bound).
      int maxPixels = 4000000;
      /// 4 or 8; anything else refuses as InvalidInput (legacy contract).
      int connectivity = 8;
      /// Chunked-read tile edge in pixels; the BFS loads tiles on demand.
      int blockSize = 256;
  };

  /// Progress sink: called after every acceptance with the running count —
  /// monotonically non-decreasing within one run.
  using MagicWandProgressFn = std::function<void( int acceptedPixels )>;

  /// Cooperative cancel token: polled once per dequeued pixel; returning
  /// true ends the run as MagicWandStatus::Cancelled with the partial mask.
  using MagicWandCancelFn = std::function<bool()>;

  /// Chunked raster source abstraction (Qt-free). A tile read returns the
  /// per-band sample planes (band-sequential, plane b at offset b*w*h) and
  /// a validity plane where 0 marks pixels that are NoData or non-finite in
  /// ANY band — the legacy readLayerPlanes contract, per tile.
  class MagicWandRasterSource
  {
    public:
      virtual ~MagicWandRasterSource() = default;
      virtual int width() const = 0;
      virtual int height() const = 0;
      virtual int bandCount() const = 0;
      /// Reads the tile at pixel origin (x, y) with size w x h (already
      /// clipped to the raster by the caller's block geometry). Returns
      /// false when the read fails; a failed tile counts as all-invalid.
      virtual bool readBlock( int x, int y, int w, int h,
                              std::vector<float> &samples,
                              std::vector<uint8_t> &valid ) const = 0;
  };

  /// Region growing core. Semantics-locked to the pre-extraction widget
  /// implementation (see the parity fixture in tests/test_magic_wand_core.cpp):
  /// 4/8-connected BFS, acceptance by mean squared spectral distance to the
  /// seed, visited-on-enqueue / masked-on-dequeue marking, truncation when
  /// the accepted count reaches maxPixels.
  MagicWandRegion growMagicWandRegion( const MagicWandRasterSource &source,
                                       const MagicWandParams &params,
                                       const MagicWandProgressFn &onProgress = {},
                                       const MagicWandCancelFn &shouldStop = {} );

  /// QGIS adapter over a raster layer's data provider: chunked
  /// provider->block() reads on the tile grid (thread-safe reads, the same
  /// provider usage the map renderer's background jobs rely on). The layer
  /// must outlive the source; validity is checked per read. For the
  /// synchronous widget seam (main thread, layer alive by contract).
  class RasterLayerMagicWandSource : public MagicWandRasterSource
  {
    public:
      explicit RasterLayerMagicWandSource( const QgsRasterLayer *layer );
      ~RasterLayerMagicWandSource() override;
      int width() const override;
      int height() const override;
      int bandCount() const override;
      bool readBlock( int x, int y, int w, int h,
                      std::vector<float> &samples,
                      std::vector<uint8_t> &valid ) const override;

    private:
      const QgsRasterLayer *mLayer = nullptr;
  };

  /// GDAL adapter that OPENS ITS OWN dataset by path (read-only). Background
  /// jobs use this so a worker never holds a layer-owned provider handle:
  /// the layer may be removed or destroyed mid-growth without any lifetime
  /// coupling (the roi-spectrum tool's by-path worker pattern).
  class RasterFileMagicWandSource : public MagicWandRasterSource
  {
    public:
      /// Opens @p source; check ok() before growing.
      explicit RasterFileMagicWandSource( const std::string &source );
      ~RasterFileMagicWandSource() override;
      RasterFileMagicWandSource( const RasterFileMagicWandSource & ) = delete;
      RasterFileMagicWandSource &operator=( const RasterFileMagicWandSource & ) = delete;
      bool ok() const { return mDataset != nullptr; }
      int width() const override;
      int height() const override;
      int bandCount() const override;
      bool readBlock( int x, int y, int w, int h,
                      std::vector<float> &samples,
                      std::vector<uint8_t> &valid ) const override;

    private:
      void *mDataset = nullptr; // GDALDataset* — GDAL types kept out of this header
  };

} // namespace sicnu::analysis
