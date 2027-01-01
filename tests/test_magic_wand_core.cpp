// tests/test_magic_wand_core.cpp — UI3-03-F04 productization: the Qt-free
// magic-wand region-growing core (sicnu::analysis::growMagicWandRegion).
//
// Semantics are locked to the pre-refactor widget implementation
// (classification_studio_widget.cpp @ f4ac91982b, readLayerPlanes +
// floodFillMask): identical similarity metric (mean-per-band squared
// spectral distance to the seed), identical FIFO traversal with
// visited-on-enqueue / masked-on-dequeue marking, identical NoData policy
// and identical outbound-side budget truncation. The two PARITY fixtures
// below are literal dumps of the PRE-REFACTOR outputs (scratch binary run
// against the baseline build before the extraction; see .planning/.../
// BASELINE.md and EVIDENCE.md): a two-band 12x12 scene with a NoData hole,
// and the 100x100 disk truncated at a 1000-pixel budget — the latter pins
// the pop-order-dependent mask composition under truncation.
#include <catch2/catch_test_macros.hpp>

#include "analysis/classification/rs_magic_wand.h"

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace
{

using sicnu::analysis::growMagicWandRegion;
using sicnu::analysis::MagicWandParams;
using sicnu::analysis::MagicWandRasterSource;
using sicnu::analysis::MagicWandRegion;
using sicnu::analysis::MagicWandStatus;

/// In-memory tile source over hand-built planes (pixel-major storage; the
/// readBlock contract is band-sequential planes + a validity plane where 0
/// marks pixels NoData/non-finite in ANY band — the legacy readLayerPlanes
/// contract, per tile).
class MemorySource final : public MagicWandRasterSource
{
  public:
    MemorySource( int w, int h, int bands )
      : mW( w ), mH( h ), mBands( bands )
      , mSamples( static_cast<size_t>( w ) * h * bands, 0.0f )
      , mValid( static_cast<size_t>( w ) * h, 1 )
    {
    }

    int width() const override { return mW; }
    int height() const override { return mH; }
    int bandCount() const override { return mBands; }

    bool readBlock( int x, int y, int w, int h,
                    std::vector<float> &samples,
                    std::vector<uint8_t> &valid ) const override
    {
      samples.clear();
      valid.clear();
      if ( w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > mW || y + h > mH )
        return false;
      const size_t pixels = static_cast<size_t>( w ) * h;
      samples.resize( pixels * static_cast<size_t>( mBands ) );
      valid.assign( pixels, 1 );
      for ( int b = 0; b < mBands; ++b )
        for ( int ty = 0; ty < h; ++ty )
          for ( int tx = 0; tx < w; ++tx )
          {
            const int gx = x + tx, gy = y + ty;
            samples[static_cast<size_t>( b ) * pixels + static_cast<size_t>( ty ) * w + tx] =
              mSamples[( static_cast<size_t>( gy ) * mW + gx ) * mBands + b];
            valid[static_cast<size_t>( ty ) * w + tx] =
              mValid[static_cast<size_t>( gy ) * mW + gx];
          }
      return true;
    }

    float &at( int b, int x, int y )
    {
      return mSamples[( static_cast<size_t>( y ) * mW + x ) * mBands + b];
    }
    void setInvalid( int x, int y ) { mValid[static_cast<size_t>( y ) * mW + x] = 0; }

    int mW, mH, mBands;
    std::vector<float> mSamples;
    std::vector<uint8_t> mValid;
};

/// The 100x100 single-band disk of the studio-widget parity raster
/// (synthetic builder rule: dx*dx + dy*dy <= 20*20 → 100.0, else 0.0).
MemorySource makeDiskPlanes()
{
  MemorySource source( 100, 100, 1 );
  for ( int y = 0; y < 100; ++y )
    for ( int x = 0; x < 100; ++x )
    {
      const double dx = x - 50, dy = y - 50;
      source.at( 0, x, y ) = ( dx * dx + dy * dy <= 400.0 ) ? 100.0f : 0.0f;
    }
  return source;
}

/// The 12x12 two-band hole scene: band1 = 10 inside the rect x∈[2,6) y∈[2,5)
/// else 100; band2 = 5 / 200; pixel (3,3) is NoData in band1 → invalid.
MemorySource makeHolePlanes()
{
  MemorySource source( 12, 12, 2 );
  for ( int y = 0; y < 12; ++y )
    for ( int x = 0; x < 12; ++x )
    {
      const bool inRect = x >= 2 && x < 6 && y >= 2 && y < 5;
      source.at( 0, x, y ) = inRect ? 10.0f : 100.0f;
      source.at( 1, x, y ) = inRect ? 5.0f : 200.0f;
    }
  source.setInvalid( 3, 3 );
  return source;
}

MagicWandParams defaultParams( int seedX, int seedY, double tolerance, int maxPixels = 4000000 )
{
  MagicWandParams params;
  params.seedX = seedX;
  params.seedY = seedY;
  params.spectralTolerance = tolerance;
  params.maxPixels = maxPixels;
  params.connectivity = 8;
  params.blockSize = 256;
  return params;
}

/// The pre-refactor mask, verbatim (baseline floodFillMask dump; see the
/// file header for provenance).
const char *kHoleMaskFixture =
  R"MASK(12 12
000000000000
000000000000
001111000000
001011000000
001111000000
000000000000
000000000000
000000000000
000000000000
000000000000
000000000000
000000000000
)MASK";

/// Pre-refactor budget-truncated disk mask (maxPixels = 1000, seed (50,50),
/// tolerance 5, 8-connectivity) — pins the pop-order-dependent composition.
const char *kDiskBudgetFixture =
  R"MASK(100 100
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000111111111111111111111111111000000000000000000000000000000000000
0000000000000000000000000000000000001111111111111111111111111111100000000000000000000000000000000000
0000000000000000000000000000000000011111111111111111111111111111110000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000111111111111111111111111111111111000000000000000000000000000000000
0000000000000000000000000000000000011111111111111111111111111111110000000000000000000000000000000000
0000000000000000000000000000000000001111111111111111111111111111100000000000000000000000000000000000
0000000000000000000000000000000000000111111111111111111111111111000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000010000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
)MASK";

std::vector<uint8_t> parseMaskFixture( const char *fixture, int &width, int &height )
{
  std::string text( fixture );
  width = 0;
  height = 0;
  std::vector<uint8_t> mask;
  size_t pos = 0;
  bool headerParsed = false;
  int filledRows = 0;
  while ( pos < text.size() )
  {
    const size_t eol = text.find( '\n', pos );
    const std::string line = text.substr( pos, eol == std::string::npos ? std::string::npos : eol - pos );
    pos = eol == std::string::npos ? text.size() : eol + 1;
    if ( line.empty() )
      continue;
    if ( !headerParsed )
    {
      const size_t space = line.find( ' ' );
      width = std::stoi( line.substr( 0, space ) );
      height = std::stoi( line.substr( space + 1 ) );
      mask.assign( static_cast<size_t>( width ) * height, 0 );
      headerParsed = true;
      continue;
    }
    const int y = filledRows++;
    for ( int x = 0; x < width && x < static_cast<int>( line.size() ); ++x )
      mask[static_cast<size_t>( y ) * width + x] = line[x] == '1' ? 1 : 0;
  }
  return mask;
}

} // namespace

TEST_CASE( "The core grows a compact homogeneous region completely",
           "[ui3][magic_wand_core]" )
{
  MemorySource source( 10, 10, 1 );
  for ( int y = 0; y < 10; ++y )
    for ( int x = 0; x < 10; ++x )
      source.at( 0, x, y ) = 5.0f;

  const MagicWandRegion region = growMagicWandRegion( source, defaultParams( 4, 4, 5.0 ) );
  REQUIRE( region.status == MagicWandStatus::Complete );
  REQUIRE( region.acceptedPixels == 100 );
  REQUIRE( region.mask.size() == 100 );
  for ( uint8_t cell : region.mask )
    REQUIRE( cell == 1 );
}

TEST_CASE( "Threshold boundary: exactly tol squared is accepted, above is not",
           "[ui3][magic_wand_core]" )
{
  // Single band: dist2 = (v - 100)^2; tolerance 5 → tol2 = 25.
  MemorySource source( 5, 3, 1 );
  for ( int y = 0; y < 3; ++y )
    for ( int x = 0; x < 5; ++x )
      source.at( 0, x, y ) = 100.0f;
  source.at( 0, 1, 1 ) = 95.0f;  // dist2 = 25 → accepted (<= tol2)
  source.at( 0, 3, 1 ) = 94.0f;  // dist2 = 36 → rejected

  const MagicWandRegion region = growMagicWandRegion( source, defaultParams( 0, 1, 5.0 ) );
  REQUIRE( region.status == MagicWandStatus::Complete );
  REQUIRE( region.mask[static_cast<size_t>( 1 ) * 5 + 1] == 1 );
  REQUIRE( region.mask[static_cast<size_t>( 1 ) * 5 + 3] == 0 );
  REQUIRE( region.acceptedPixels == 14 ); // every pixel except (3,1)

  // Two bands: the metric is the MEAN per band — diffs (7,3) → 29 > 25 even
  // though neither band alone would be extreme.
  MemorySource two( 2, 1, 2 );
  two.at( 0, 0, 0 ) = 100.0f;
  two.at( 1, 0, 0 ) = 50.0f;
  two.at( 0, 1, 0 ) = 107.0f;
  two.at( 1, 1, 0 ) = 53.0f;
  const MagicWandRegion twoRegion = growMagicWandRegion( two, defaultParams( 0, 0, 5.0 ) );
  REQUIRE( twoRegion.acceptedPixels == 1 );
}

TEST_CASE( "A NoData seed refuses with a typed mark and no growth",
           "[ui3][magic_wand_core]" )
{
  MemorySource source = makeDiskPlanes();
  source.setInvalid( 50, 50 );
  const MagicWandRegion region = growMagicWandRegion( source, defaultParams( 50, 50, 5.0 ) );
  REQUIRE( region.status == MagicWandStatus::InvalidSeed );
  REQUIRE( region.acceptedPixels == 0 );
  for ( uint8_t cell : region.mask )
    REQUIRE( cell == 0 );
}

TEST_CASE( "Out-of-bounds and malformed input refuse with typed marks",
           "[ui3][magic_wand_core]" )
{
  MemorySource source = makeDiskPlanes();

  auto offX = defaultParams( -1, 50, 5.0 );
  REQUIRE( growMagicWandRegion( source, offX ).status == MagicWandStatus::InvalidSeed );
  auto offY = defaultParams( 50, 100, 5.0 );
  REQUIRE( growMagicWandRegion( source, offY ).status == MagicWandStatus::InvalidSeed );

  auto zeroBudget = defaultParams( 50, 50, 5.0 );
  zeroBudget.maxPixels = 0;
  REQUIRE( growMagicWandRegion( source, zeroBudget ).status == MagicWandStatus::InvalidInput );

  auto badConnectivity = defaultParams( 50, 50, 5.0 );
  badConnectivity.connectivity = 5;
  REQUIRE( growMagicWandRegion( source, badConnectivity ).status == MagicWandStatus::InvalidInput );
}

TEST_CASE( "PARITY: the two-band hole scene reproduces the pre-refactor mask "
           "pixel for pixel",
           "[ui3][magic_wand_core][parity]" )
{
  MemorySource source = makeHolePlanes();
  const MagicWandRegion region = growMagicWandRegion( source, defaultParams( 4, 4, 5.0 ) );
  REQUIRE( region.status == MagicWandStatus::Complete );

  int width = 0, height = 0;
  const std::vector<uint8_t> expected = parseMaskFixture( kHoleMaskFixture, width, height );
  REQUIRE( width == region.width );
  REQUIRE( height == region.height );
  REQUIRE( expected == region.mask );

  // Analytic shape: the 12-pixel rect (x∈[2,6), y∈[2,5)) minus the NoData hole.
  REQUIRE( region.acceptedPixels == 11 );
  REQUIRE( region.mask[static_cast<size_t>( 3 ) * 12 + 3] == 0 );
  REQUIRE( region.mask[static_cast<size_t>( 4 ) * 12 + 4] == 1 );
}

TEST_CASE( "PARITY: the budget-truncated disk reproduces the pre-refactor pop "
           "order mask exactly",
           "[ui3][magic_wand_core][parity]" )
{
  MemorySource source = makeDiskPlanes();
  const MagicWandRegion region = growMagicWandRegion( source, defaultParams( 50, 50, 5.0, 1000 ) );
  REQUIRE( region.status == MagicWandStatus::BudgetReached );
  REQUIRE( region.acceptedPixels == 1000 );

  int width = 0, height = 0;
  const std::vector<uint8_t> expected = parseMaskFixture( kDiskBudgetFixture, width, height );
  REQUIRE( width == region.width );
  REQUIRE( height == region.height );
  REQUIRE( expected == region.mask );
}

TEST_CASE( "Cancelling mid-run returns Cancelled and keeps the pixels accepted "
           "so far",
           "[ui3][magic_wand_core]" )
{
  MemorySource source = makeDiskPlanes();
  const MagicWandRegion region = growMagicWandRegion(
    source, defaultParams( 50, 50, 5.0 ), {},
    [] { return true; } ); // cancel at the first dequeue
  REQUIRE( region.status == MagicWandStatus::Cancelled );
  REQUIRE( region.acceptedPixels == 0 );
  REQUIRE( ( region.mask.empty() || std::all_of( region.mask.begin(), region.mask.end(),
                                                 []( uint8_t c ) { return c == 0; } ) ) );
}

TEST_CASE( "Progress is monotonic non-decreasing and ends at acceptedPixels",
           "[ui3][magic_wand_core]" )
{
  MemorySource source = makeDiskPlanes();
  std::vector<int> ticks;
  const MagicWandRegion region = growMagicWandRegion(
    source, defaultParams( 50, 50, 5.0 ),
    [&ticks]( int accepted ) { ticks.push_back( accepted ); } );
  REQUIRE( region.status == MagicWandStatus::Complete );
  REQUIRE( region.acceptedPixels > 1000 );
  REQUIRE( !ticks.empty() );
  for ( size_t i = 1; i < ticks.size(); ++i )
    REQUIRE( ticks[i] >= ticks[i - 1] );
  REQUIRE( ticks.front() == 1 );
  REQUIRE( ticks.back() == region.acceptedPixels );
}

TEST_CASE( "4-connectivity does not grow through diagonal-only neighbors",
           "[ui3][magic_wand_core]" )
{
  // The SEED is the center. The four edge pixels are far outside tolerance
  // and block every 4-directional step; the corners share the seed's
  // spectrum but touch it ONLY diagonally. 4-connectivity must stay at the
  // seed; 8-connectivity must reach the corners (similarity is always
  // measured against the seed spectrum, not the neighbor chain).
  MemorySource source( 3, 3, 1 );
  for ( int y = 0; y < 3; ++y )
    for ( int x = 0; x < 3; ++x )
      source.at( 0, x, y ) = ( x == 1 && y == 1 ) ? 10.0f
                              : ( x == 1 || y == 1 ) ? 100.0f
                                                     : 10.0f;

  auto four = defaultParams( 1, 1, 5.0 );
  four.connectivity = 4;
  const MagicWandRegion fourRegion = growMagicWandRegion( source, four );
  REQUIRE( fourRegion.status == MagicWandStatus::Complete );
  REQUIRE( fourRegion.acceptedPixels == 1 ); // every 4-neighbor is 100

  auto eight = defaultParams( 1, 1, 5.0 );
  eight.connectivity = 8;
  const MagicWandRegion eightRegion = growMagicWandRegion( source, eight );
  REQUIRE( eightRegion.status == MagicWandStatus::Complete );
  REQUIRE( eightRegion.acceptedPixels == 5 ); // seed + four diagonal corners
  REQUIRE( eightRegion.mask[static_cast<size_t>( 0 ) * 3 + 0] == 1 );
  REQUIRE( eightRegion.mask[static_cast<size_t>( 2 ) * 3 + 2] == 1 );
  REQUIRE( eightRegion.mask[static_cast<size_t>( 1 ) * 3 + 0] == 0 ); // edge blocked
}

TEST_CASE( "Chunked reads across block boundaries yield identical masks",
           "[ui3][magic_wand_core]" )
{
  MemorySource source = makeHolePlanes();
  auto whole = defaultParams( 4, 4, 5.0 );
  const MagicWandRegion wholeRegion = growMagicWandRegion( source, whole );

  auto tinyBlocks = defaultParams( 4, 4, 5.0 );
  tinyBlocks.blockSize = 2; // 6x6 blocks over the 12x12 scene
  const MagicWandRegion tiledRegion = growMagicWandRegion( source, tinyBlocks );
  REQUIRE( tiledRegion.status == wholeRegion.status );
  REQUIRE( tiledRegion.mask == wholeRegion.mask );
  REQUIRE( tiledRegion.acceptedPixels == wholeRegion.acceptedPixels );

  auto hugeBlocks = defaultParams( 4, 4, 5.0 );
  hugeBlocks.blockSize = 4096;
  const MagicWandRegion singleBlockRegion = growMagicWandRegion( source, hugeBlocks );
  REQUIRE( singleBlockRegion.mask == wholeRegion.mask );
}
