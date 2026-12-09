// gdal_multiband_block_stream.h — multi-band out-of-core streaming iterator.
//
// Companion to GdalBlockStream (single-band). Several per-pixel hyperspectral
// operators (RX anomaly, spectral unmixing, SAM/SID classify, endmember
// extraction, spectral resampling) all share one shape: read every band, scatter
// into a pixel-interleaved (BIP) buffer of size pixelCount*bandCount, run a
// per-pixel kernel (no neighborhood), then re-scatter the output. That pattern
// materializes the whole raster at once and is the largest single-operator
// memory cost in the processing stack (perf/architecture goal §2c).
//
// GdalMultibandBlockStream turns that shape into a tile loop: each tile yields a
// BIP window (all bands, one tile) so a per-pixel kernel runs with O(tile)
// memory instead of O(raster). The tile geometry is identical to GdalBlockStream
// so single- and multi-band streams compose naturally.
//
// Threading contract: forEach() is single-threaded and sequential (GDAL reads
// are not concurrent-safe on one dataset). The BIP buffer is BORROWED for the
// duration of one callback invocation and overwritten by the next tile.
#pragma once

#include "gdal_block_stream.h" // for Tile geometry (reused)

#include <gdal.h>

#include <QColor>   // QRgb (setBandColorTable)
#include <QString>
#include <QVector>

#include <array>
#include <cassert>
#include <cstddef>
#include <functional>
#include <vector>

class GdalDatasetWrapper;

/**
 * Streaming multi-band tile iterator over a GDAL raster.
 *
 * Tiles share GdalBlockStream::Tile geometry (row-major, edge-clamped). Each
 * tile's bands are read into a pixel-interleaved buffer:
 *   pixels[(y * width + x) * bandCount + b]
 * handed to the callback alongside the tile geometry.
 */
class GdalMultibandBlockStream
{
  public:
    /// Reuse GdalBlockStream's tile geometry (identical fields + meaning).
    using Tile = GdalBlockStream::Tile;

    /**
     * @param ds         open dataset wrapper
     * @param bandCount  number of bands to interleave (1..ds.bandCount(), read
     *                   consecutively from band 1)
     * @param tileWidth  nominal tile width in pixels (default 256)
     * @param tileHeight nominal tile height in pixels (default 256)
     */
    GdalMultibandBlockStream( const GdalDatasetWrapper &ds, int bandCount,
                              int tileWidth = 256, int tileHeight = 256 );

    /**
     * Band-subset overload: interleave only the listed (1-based) band numbers.
     * bandCount() == bandList.size(). Used by band-subset operators (SAM/SID
     * classify, spectral index selection, …) that process a subset of bands.
     * @a bandList must be non-empty, 1-based, within ds.bandCount().
     */
    GdalMultibandBlockStream( const GdalDatasetWrapper &ds,
                              const std::vector<int> &bandList,
                              int tileWidth = 256, int tileHeight = 256 );

    int tileCount() const { return static_cast<int>( m_tiles.size() ); }
    const Tile &tile( int i ) const
    {
        // Same defensive bounds assert as the single-band GdalBlockStream.
        assert( i >= 0 && i < static_cast<int>( m_tiles.size() ) );
        return m_tiles[i];
    }
    int tileWidth() const { return m_tileWidth; }
    int tileHeight() const { return m_tileHeight; }
    int rasterWidth() const { return m_rasterWidth; }
    int rasterHeight() const { return m_rasterHeight; }
    int bandCount() const { return static_cast<int>( m_bandList.size() ); }

    /**
     * Stream every tile. For each tile the callback receives the tile geometry
     * and a pixel-interleaved float buffer of size tile.width*tile.height*
     * bandCount filled with all bands' pixel values for that window.
     *
     * BIP layout: pixels[((y * tile.width + x) * bandCount) + b]. The buffer is
     * reused across tiles (borrowed — see the file-level threading contract).
     *
     * @param callback  called once per tile; return false to abort early
     * @return true if all tiles were visited, false if the callback aborted or
     *         a read failed
     */
    using TileCallback =
        std::function<bool( const Tile &tile, const float *pixelsBip )>;
    bool forEach( const TileCallback &callback ) const;

  private:
    const GdalDatasetWrapper &m_ds;
    std::vector<int> m_bandList; ///< 1-based band numbers to interleave
    int m_tileWidth;
    int m_tileHeight;
    int m_rasterWidth;
    int m_rasterHeight;
    std::vector<Tile> m_tiles;

    void buildTiles();
};

/**
 * Streaming output writer: a GeoTIFF created once, written tile-by-tile. The
 * band-major counterpart to writeGdalOutput (which writes the whole raster in
 * one call). Each band is written per tile via writeBandWindow. This lets
 * streaming operators emit output without materializing a full-raster buffer.
 *
 * Usage: construct with the output geometry (mirroring the input), then call
 * writeTile() once per tile per band as the input streams. close() (or the
 * destructor) flushes.
 */
class GdalStreamingOutput
{
  public:
    /// @a dtype is a GDALDataType (GDT_Float32, …) as an int, matching
    /// createOutputTiff's convention.
    GdalStreamingOutput( const QString &path, int width, int height, int bands,
                         int dtype,
                         const std::array<double, 6> &geoTransform,
                         const QString &projection );
    ~GdalStreamingOutput();
    GdalStreamingOutput( const GdalStreamingOutput & ) = delete;
    GdalStreamingOutput &operator=( const GdalStreamingOutput & ) = delete;

    bool isOpen() const { return m_ds != nullptr; }

    /// Write one tile of one band whose buffer is already in a specific GDAL
    /// data type (@a dtype, e.g. GDT_Byte / GDT_UInt16 / GDT_Int32). Label
    /// rasters must keep their integer dtype, so recode streams typed blocks
    /// through this instead of float writeTile (#665).
    bool writeTileRaw( int band, const GdalBlockStream::Tile &tile,
                       const void *pixels, int dtype );

    /// Write one tile of one band. @a pixels is row-major, tile.width*tile.height
    /// floats for band @a band (1-based). Returns false on write failure.
    bool writeTile( int band, const GdalBlockStream::Tile &tile, const float *pixels );

    /// Set the NoData value for a specific band (1-based).
    bool setBandNoDataValue( int band, double nodata );

    /// Set a band-level metadata item (UTF-8 key/value, e.g.
    /// SICNU_BAND_ROLE / WAVELENGTH / FWHM), mirroring GDALSetMetadataItem on
    /// the band. No-op when closed.
    bool setBandMetadataItem( int band, const QString &key, const QString &value );

    /// Set a dataset-level metadata item (UTF-8 key/value), mirroring
    /// GDALSetMetadataItem on the output dataset. No-op when closed (#665).
    bool setMetadataItem( const QString &key, const QString &value );

    /// Attach a palette color table to a band (GDALColorTable interpretation
    /// GPI_RGB), matching saveLabelRaster's Byte-output palette semantics.
    /// No-op when closed or the table is empty (#665).
    bool setBandColorTable( int band, const QVector<QRgb> &colors );

    /// Set the NoData value for all output bands.
    bool setNoDataValue( double nodata );

    /// Flush and release the dataset. Idempotent. Logs errors; use closeWithError
    /// when the caller must surface ENOSPC/flush failures.
    void close();
    bool closeWithError(QString *errorMessage = nullptr);

    /// Mark the output as abandoned: close()/closeWithError() delete the
    /// (truncated) file instead of leaving a partial result at the caller's
    /// output path (#647). Call on every failure/cancellation path.
    void abandon() { m_removeOnClose = true; }
    /// Delete the output file unconditionally (e.g. after closeWithError
    /// already flushed-and-failed). Best effort.
    void removeOutput();

  private:
    GDALDatasetH m_ds = nullptr;
    QString m_path;
    bool m_removeOnClose = false;
    /// Set by close()/closeWithError(); the destructor treats a still-open
    /// output as abandoned (exception unwound past the writer) and removes
    /// the partial file (#647 hygiene, review P2).
    bool m_explicitlyClosed = false;
};
