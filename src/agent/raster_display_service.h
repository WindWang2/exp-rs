// src/agent/raster_display_service.h
#pragma once

#include <json/json.h>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QThread>
#include <QPair>
#include <QVector>
#include <memory>
#include <optional>
#include <utility>

class QgsMapCanvas;
class QgsRasterLayer;

namespace sicnu::data {
class DataManager;
}

namespace sicnu::display {
class QgisDisplayManager;
}

namespace sicnu::agent {

/**
 * @brief Unified service for managing raster layer display properties.
 *
 * Responsibilities:
 * - Raster renderer management (MultiBandColor, SingleBandGray)
 * - Band composition resolution (including semantic BandRoles such as red, green, blue, nir, swir1, swir2)
 * - Contrast enhancement and stretch settings (minimum_maximum, percent_clip, stddev)
 * - Layer opacity
 * - Display revision tracking for Agent freshness checks
 *
 * All operations are thread-safe and marshaled to the GUI thread.
 */
class RasterDisplayService : public QObject {
  Q_OBJECT

public:
  explicit RasterDisplayService( QObject *parent = nullptr );
  RasterDisplayService( sicnu::display::QgisDisplayManager *displayManager,
                        QgsMapCanvas *canvas,
                        sicnu::data::DataManager *dataManager = nullptr,
                        QObject *parent = nullptr );
  ~RasterDisplayService() override = default;

  void setDisplayManager( sicnu::display::QgisDisplayManager *dm );
  // Accessors are defined in the .cpp: the members are observed through
  // QPointer guards (#2074), whose conversions need the owner types
  // complete — not something every including translation unit has.
  sicnu::display::QgisDisplayManager *displayManager() const;

  void setMapCanvas( QgsMapCanvas *canvas );
  QgsMapCanvas *mapCanvas() const;

  void setDataManager( sicnu::data::DataManager *dm );
  sicnu::data::DataManager *dataManager() const;

  void setActiveLayerName( const QString &name );
  QString activeLayerName() const;

  quint64 displayRevision() const { return m_displayRevision; }

  // Tool: raster:get_display
  // Returns: { "status": "success", "renderer": "...", "bands": {...}, "stretch": {...}, "opacity": 1.0, "displayRevision": N }
  Json::Value getDisplay( const Json::Value &params = Json::Value() );

  // Tool: raster:set_band_composite
  // Parameters: { "layer": "...", "red": "...", "green": "...", "blue": "...", "opacity": 1.0 }
  Json::Value setBandComposite( const Json::Value &params );

  // Tool: raster:set_stretch
  // Parameters: { "layer": "...", "method": "percent_clip"|"minimum_maximum"|"stddev", "lower": 2, "upper": 98, "factor": 2.0, ... }
  Json::Value setStretch( const Json::Value &params );

  // Tool: raster:reset_display
  // Parameters: { "layer": "..." }
  Json::Value resetDisplay( const Json::Value &params = Json::Value() );

  // Helper method for resolving band role or band index on a raster layer:
  // Returns pair of <1-based band index, error message>. If successful, error message is empty.
  std::pair<int, QString> resolveBand( QgsRasterLayer *layer, const Json::Value &bandVal ) const;

  // Helper to find a raster layer by ID / name / active layer
  QgsRasterLayer *findRasterLayer( const QString &identifier, QString *errorOut = nullptr ) const;

signals:
  void displayChanged( quint64 revision );

private:
  template <typename Func>
  auto executeOnGuiThread( Func &&func ) const -> decltype( func() )
  {
    using ReturnType = decltype( func() );
    if ( QThread::currentThread() == this->thread() || !this->thread() )
    {
      return func();
    }
    ReturnType result;
    QMetaObject::invokeMethod(
      const_cast<RasterDisplayService *>( this ),
      [&]() {
        result = func();
      },
      Qt::BlockingQueuedConnection );
    return result;
  }

  void incrementRevision();

  // #2312 AG-03-F02: renderer creation no longer scans statistics
  // synchronously (GUI-thread GDAL read of up to 250k pixels per band).
  // This schedules a worker-thread re-open of the layer source that
  // computes approximate per-band min/max with GDAL and, back on the GUI
  // thread, applies a data-driven contrast enhancement to the live
  // renderer if the layer (and its renderer shape) is still the one the
  // statistics were computed for. Slots: 0 = gray, 1 = red, 2 = green,
  // 3 = blue — only slots the current renderer still carries are applied.
  void scheduleContrastEnhancementUpdate( QgsRasterLayer *layer,
                                          const QVector<QPair<int, int>> &slotBands );

  // #2074: the shell may close or replace these owners between tool
  // callbacks; observe them through guards rather than raw pointers.
  QPointer<sicnu::display::QgisDisplayManager> m_displayManager;
  QPointer<QgsMapCanvas> m_canvas;
  QPointer<sicnu::data::DataManager> m_dataManager;
  QString m_activeLayerName;
  quint64 m_displayRevision = 1;
};

} // namespace sicnu::agent
