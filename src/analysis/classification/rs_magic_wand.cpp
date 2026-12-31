// rs_magic_wand.cpp — region-growing core + QgsRasterLayer chunked adapter.
//
// The BFS in growMagicWandRegion() is a line-locked port of the widget's
// floodFillMask (classification_studio_widget.cpp @ f4ac91982b): same
// neighbor order, same visited/mask marking points, same truncation side —
// the parity fixture in tests/test_magic_wand_core.cpp pins the pre-extraction
// output so any semantic drift fails the suite. What changed is the I/O
// shape only: tiles are read on demand through the source abstraction and
// cached for the duration of one run, instead of materializing every band
// of the whole layer up front.
#include "rs_magic_wand.h"

#include "qgsrasterdataprovider.h"
#include "qgsrasterblock.h"
#include "qgsrasterlayer.h"

#include <gdal.h>
#include <gdal_priv.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <queue>
#include <unordered_map>

namespace sicnu::analysis
{

  namespace
  {
    // One loaded tile: clipped geometry + band-sequential planes. Kept
    // smaller than the whole raster by the cache limit below; a cleared
    // tile is simply re-read on demand (BFS locality makes re-reads rare).
    struct WandBlock
    {
        int x0 = 0;
        int y0 = 0;
        int width = 0;
        int height = 0;
        std::vector<float> samples;
        std::vector<uint8_t> valid;
    };

    // 64 tiles of 256x256 = ~16.7M cached pixels per band — a bounded
    // ceiling (tens of MB) regardless of raster size, chosen so that a
    // budget-bounded run (4M accepted pixels) rarely evicts.
    constexpr size_t kMaxCachedBlocks = 64;

    uint64_t blockKey( int bx, int by )
    {
      return ( static_cast<uint64_t>( static_cast<uint32_t>( by ) ) << 32 )
             | static_cast<uint32_t>( bx );
    }
  } // namespace

  namespace
  {
    // Block-resolving plane view over a MagicWandRasterSource. Not thread
    // safe — one instance per growMagicWandRegion() call, owned locally.
    class BlockCache
    {
      public:
        BlockCache( const MagicWandRasterSource &source, int blockSize )
          : mSource( source )
          , mBlockSize( std::max( 1, blockSize ) )
          , mBands( std::max( 1, source.bandCount() ) )
        {
        }

        int bands() const { return mBands; }

        /// Sample of band @p b at global pixel (@p x, @p y). Pixels of a
        /// failed tile read behave as invalid (caller checks validAt first).
        float sample( int b, int x, int y )
        {
          const WandBlock &block = blockAt( x, y );
          const int lx = x - block.x0;
          const int ly = y - block.y0;
          return block.samples[ static_cast<size_t>( b ) * block.width * block.height
                                + static_cast<size_t>( ly ) * block.width + lx ];
        }

        bool validAt( int x, int y )
        {
          const WandBlock &block = blockAt( x, y );
          const int lx = x - block.x0;
          const int ly = y - block.y0;
          return block.valid[ static_cast<size_t>( ly ) * block.width + lx ] != 0;
        }

      private:
        const WandBlock &blockAt( int x, int y )
        {
          const int bx = x / mBlockSize;
          const int by = y / mBlockSize;
          const auto it = mBlocks.find( blockKey( bx, by ) );
          if ( it != mBlocks.end() )
            return it->second;
          if ( mBlocks.size() >= kMaxCachedBlocks )
            mBlocks.clear();
          WandBlock block;
          block.x0 = bx * mBlockSize;
          block.y0 = by * mBlockSize;
          block.width = std::min( mBlockSize, mSource.width() - block.x0 );
          block.height = std::min( mBlockSize, mSource.height() - block.y0 );
          if ( block.width <= 0 || block.height <= 0
               || !mSource.readBlock( block.x0, block.y0, block.width, block.height,
                                      block.samples, block.valid ) )
          {
            block.width = std::max( 1, block.width );
            block.height = std::max( 1, block.height );
            const size_t pixels = static_cast<size_t>( block.width ) * block.height;
            block.samples.assign( pixels * static_cast<size_t>( mBands ), 0.0f );
            block.valid.assign( pixels, 0 );
          }
          return mBlocks.emplace( blockKey( bx, by ), std::move( block ) ).first->second;
        }

        const MagicWandRasterSource &mSource;
        int mBlockSize = 1;
        int mBands = 1;
        std::unordered_map<uint64_t, WandBlock> mBlocks;
    };
  } // namespace

  MagicWandRegion growMagicWandRegion( const MagicWandRasterSource &source,
                                       const MagicWandParams &params,
                                       const MagicWandProgressFn &onProgress,
                                       const MagicWandCancelFn &shouldStop )
  {
    MagicWandRegion region;
    const int w = source.width();
    const int h = source.height();
    if ( w <= 0 || h <= 0 || params.maxPixels <= 0
         || ( params.connectivity != 4 && params.connectivity != 8 ) )
    {
      region.status = MagicWandStatus::InvalidInput;
      return region;
    }
    if ( params.seedX < 0 || params.seedX >= w || params.seedY < 0 || params.seedY >= h )
    {
      region.status = MagicWandStatus::InvalidSeed;
      return region;
    }

    region.width = w;
    region.height = h;
    region.mask.assign( static_cast<size_t>( w ) * h, 0 );

    BlockCache cache( source, params.blockSize );
    const int bands = cache.bands();
    const size_t seedIdx = static_cast<size_t>( params.seedY ) * w + params.seedX;
    if ( !cache.validAt( params.seedX, params.seedY ) )
    {
      region.status = MagicWandStatus::InvalidSeed; // NoData: never seed (legacy contract)
      return region;
    }
    std::vector<float> seed( bands );
    for ( int b = 0; b < bands; ++b )
      seed[b] = cache.sample( b, params.seedX, params.seedY );

    const double tol2 = params.spectralTolerance * params.spectralTolerance;
    std::vector<uint8_t> visited( static_cast<size_t>( w ) * h, 0 );
    std::queue<std::pair<int, int>> queue;
    visited[seedIdx] = 1;
    queue.push( { params.seedX, params.seedY } );
    int accepted = 0;

    static constexpr int kDx8[] = { 1, -1, 0, 0, 1, 1, -1, -1 };
    static constexpr int kDy8[] = { 0, 0, 1, -1, 1, -1, 1, -1 };
    const int neighbors = ( params.connectivity == 4 ) ? 4 : 8;

    bool cancelled = false;
    while ( !queue.empty() && accepted < params.maxPixels )
    {
      if ( shouldStop && shouldStop() )
      {
        cancelled = true;
        break;
      }
      const auto [cx, cy] = queue.front();
      queue.pop();
      const size_t idx = static_cast<size_t>( cy ) * w + cx;
      region.mask[idx] = 1;
      ++accepted;
      if ( onProgress )
        onProgress( accepted );

      for ( int n = 0; n < neighbors; ++n )
      {
        const int nx = cx + kDx8[n], ny = cy + kDy8[n];
        if ( nx < 0 || nx >= w || ny < 0 || ny >= h )
          continue;
        const size_t nIdx = static_cast<size_t>( ny ) * w + nx;
        if ( visited[nIdx] || !cache.validAt( nx, ny ) )
          continue;
        double dist2 = 0.0;
        for ( int b = 0; b < bands; ++b )
        {
          const double d = static_cast<double>( cache.sample( b, nx, ny ) ) - seed[b];
          dist2 += d * d;
        }
        dist2 /= bands;
        if ( dist2 <= tol2 )
        {
          visited[nIdx] = 1;
          queue.push( { nx, ny } );
        }
      }
    }

    region.acceptedPixels = accepted;
    if ( cancelled )
      region.status = MagicWandStatus::Cancelled;
    else if ( accepted >= params.maxPixels && !queue.empty() )
      region.status = MagicWandStatus::BudgetReached;
    else
      region.status = MagicWandStatus::Complete;
    return region;
  }

  // ---------------------------------------------------------------------------
  // RasterLayerMagicWandSource — chunked provider reads
  // ---------------------------------------------------------------------------

  RasterLayerMagicWandSource::RasterLayerMagicWandSource( const QgsRasterLayer *layer )
    : mLayer( layer )
  {
  }

  RasterLayerMagicWandSource::~RasterLayerMagicWandSource() = default;

  int RasterLayerMagicWandSource::width() const
  {
    return mLayer ? mLayer->width() : 0;
  }

  int RasterLayerMagicWandSource::height() const
  {
    return mLayer ? mLayer->height() : 0;
  }

  int RasterLayerMagicWandSource::bandCount() const
  {
    // Legacy readLayerPlanes contract: a 0-band layer still yields one plane.
    return mLayer ? std::max( 1, mLayer->bandCount() ) : 0;
  }

  bool RasterLayerMagicWandSource::readBlock( int x, int y, int w, int h,
                                              std::vector<float> &samples,
                                              std::vector<uint8_t> &valid ) const
  {
    samples.clear();
    valid.clear();
    if ( !mLayer || !mLayer->isValid() || w <= 0 || h <= 0 || !mLayer->dataProvider() )
      return false;
    const int bands = std::max( 1, mLayer->bandCount() );
    const QgsRectangle extent = mLayer->extent();
    if ( extent.isEmpty() || mLayer->width() <= 0 || mLayer->height() <= 0 )
      return false;
    const double pixelW = extent.width() / mLayer->width();
    const double pixelH = extent.height() / mLayer->height();
    if ( !( pixelW > 0.0 ) || !( pixelH > 0.0 ) )
      return false;
    // Tile extent on the layer grid: exact affine sub-rectangle of the full
    // extent, so tile pixel centers coincide with the full-read centers the
    // widget path used (parity fixture guards this).
    const double x0 = extent.xMinimum() + x * pixelW;
    const double y1 = extent.yMaximum() - y * pixelH;
    const QgsRectangle tile( x0, y1 - h * pixelH, x0 + w * pixelW, y1 );

    const size_t pixels = static_cast<size_t>( w ) * h;
    try
    {
      samples.resize( pixels * static_cast<size_t>( bands ) );
      valid.assign( pixels, 1 );
    }
    catch ( const std::bad_alloc & )
    {
      return false;
    }
    // The source takes a const layer (read-only contract); QGIS's provider
    // accessor is not const-marked, so the read path const_casts locally —
    // same seam as the legacy readLayerPlanes.
    QgsRasterDataProvider *provider = const_cast<QgsRasterLayer *>( mLayer )->dataProvider();
    if ( !provider )
      return false;
    for ( int b = 0; b < bands; ++b )
    {
      std::unique_ptr<QgsRasterBlock> block( provider->block( b + 1, tile, w, h ) );
      if ( !block )
        return false;
      const size_t offset = static_cast<size_t>( b ) * pixels;
      for ( int ty = 0; ty < h; ++ty )
        for ( int tx = 0; tx < w; ++tx )
        {
          const size_t p = static_cast<size_t>( ty ) * w + tx;
          bool isNoData = false;
          const double value = block->valueAndNoData( ty, tx, isNoData );
          samples[offset + p] = static_cast<float>( value );
          if ( isNoData || !std::isfinite( value ) )
            valid[p] = 0;
        }
    }
    return true;
  }

  // ---------------------------------------------------------------------------
  // RasterFileMagicWandSource — worker-owned GDAL dataset opened by path
  // ---------------------------------------------------------------------------

  RasterFileMagicWandSource::RasterFileMagicWandSource( const std::string &source )
  {
    if ( source.empty() )
      return;
    mDataset = GDALOpen( source.c_str(), GA_ReadOnly );
  }

  RasterFileMagicWandSource::~RasterFileMagicWandSource()
  {
    if ( mDataset )
      GDALClose( static_cast<GDALDataset *>( mDataset ) );
  }

  int RasterFileMagicWandSource::width() const
  {
    return mDataset ? static_cast<GDALDataset *>( mDataset )->GetRasterXSize() : 0;
  }

  int RasterFileMagicWandSource::height() const
  {
    return mDataset ? static_cast<GDALDataset *>( mDataset )->GetRasterYSize() : 0;
  }

  int RasterFileMagicWandSource::bandCount() const
  {
    // Legacy readLayerPlanes contract: a 0-band raster still yields one plane.
    return mDataset ? std::max( 1, static_cast<GDALDataset *>( mDataset )->GetRasterCount() ) : 0;
  }

  bool RasterFileMagicWandSource::readBlock( int x, int y, int w, int h,
                                             std::vector<float> &samples,
                                             std::vector<uint8_t> &valid ) const
  {
    samples.clear();
    valid.clear();
    auto *dataset = static_cast<GDALDataset *>( mDataset );
    if ( !dataset || w <= 0 || h <= 0 )
      return false;
    const int bands = std::max( 1, dataset->GetRasterCount() );
    const size_t pixels = static_cast<size_t>( w ) * h;
    try
    {
      samples.resize( pixels * static_cast<size_t>( bands ) );
      valid.assign( pixels, 1 );
    }
    catch ( const std::bad_alloc & )
    {
      return false;
    }
    for ( int b = 0; b < bands; ++b )
    {
      GDALRasterBand *band = dataset->GetRasterBand( b + 1 );
      if ( !band )
        return false;
      int hasNoDataFlag = FALSE;
      const double noData = band->GetNoDataValue( &hasNoDataFlag );
      const bool hasNoData = hasNoDataFlag != FALSE && !std::isnan( noData );
      float *dst = samples.data() + static_cast<size_t>( b ) * pixels;
      const CPLErr err = band->RasterIO( GF_Read, x, y, w, h, dst, w, h, GDT_Float32, 0, 0, nullptr );
      if ( err != CE_None )
        return false;
      for ( size_t p = 0; p < pixels; ++p )
        if ( !std::isfinite( dst[p] ) || ( hasNoData && dst[p] == static_cast<float>( noData ) ) )
          valid[p] = 0;
    }
    return true;
  }

} // namespace sicnu::analysis
