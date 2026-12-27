// src/core/radiometric_state.h — radiometric unit FSM contract (D13 / ADR 0158)
#pragma once

#include "platform/radiometric_vocabulary.h"

#include <QString>
#include <stdexcept>

class QgsRasterLayer;

namespace exp_radiometric
{

    /// Local-path classification for radiometric metadata persistence
    /// (#1467 / #1469 review): decides whether a QgsRasterLayer source
    /// string is a plain local filesystem path — one whose GDAL DEFAULT-
    /// domain metadata the FSM may read and write through GDALOpenEx — or a
    /// scheme-prefixed non-local source (provider URI, remote URL, GDAL
    /// subdataset descriptor, Qt resource) that must skip that round-trip.
    /// Header-only and QtCore-only, like the vocabulary above, so the
    /// production preflight consumes the same classification as the FSM
    /// without a qgis_core link edge.
    namespace local_source
    {
        /// True for plain local paths: POSIX/UNC/relative paths — including
        /// POSIX paths whose filename component legally contains ':' (e.g.
        /// "/data/acq:2026.tif"; ':' is only special to QGIS/GDAL as a
        /// scheme separator, never inside a POSIX component) — Windows
        /// drive paths ("C:/…", "C:\\…") and the local GDAL VSI filesystems
        /// "/vsimem/…", "/vsisubfile/…" and local-file "/vsizip/…". False
        /// for remote/object-store VSI sources ("/vsicurl/…", "/vsis3/…",
        /// "/vsigs/…", "/vsiaz/…", "/vsioss/…" and their streaming forms),
        /// for every other /vsi filesystem (conservative non-local), for
        /// "scheme:"-prefixed sources ("https://…", "WMS:…",
        /// "HDF5:"…"://ds", "GTIFF_DIR:1:…"), Qt resources (":/…") and
        /// drive-relative Windows spellings ("c:name.tif" — no separator
        /// follows the drive colon).
        inline bool isPlainLocalPath( const QString &source )
        {
            if ( source.isEmpty() )
                return false;

            // /vsi paths never fall through to the generic POSIX rule: their
            // embedded URL/object-store colon appears after a separator,
            // which used to make remote sources look like ordinary local
            // filenames. Only the in-memory/subfile and local-archive forms
            // are writable local filesystem surfaces. Zip nesting is checked
            // one level down because GDAL spells it /vsizip//vsicurl/… .
            const QString lower = source.toLower();
            if ( lower.startsWith( QLatin1String( "/vsi" ) ) )
            {
                if ( lower.startsWith( QLatin1String( "/vsimem/" ) )
                     || lower.startsWith( QLatin1String( "/vsisubfile/" ) ) )
                    return true;
                if ( lower.startsWith( QLatin1String( "/vsizip/" ) ) )
                {
                    // Peel nested zip wrappers conservatively. A zip member
                    // naming an ordinary local file stays local; any nested
                    // /vsi filesystem other than the explicitly local memory/
                    // subfile forms is non-local even when it is a future or
                    // misspelled object-store driver not enumerated here.
                    constexpr int zipPrefixLen = 8; // "/vsizip/"
                    QString nested = lower.mid( zipPrefixLen );
                    while ( nested.startsWith( QLatin1String( "/vsizip/" ) ) )
                        nested = nested.mid( zipPrefixLen );
                    if ( nested.startsWith( QLatin1String( "/vsi" ) ) )
                        return nested.startsWith( QLatin1String( "/vsimem/" ) )
                               || nested.startsWith( QLatin1String( "/vsisubfile/" ) );
                    return true;
                }
                return false;
            }
            const int colon = source.indexOf( QLatin1Char( ':' ) );
            if ( colon < 0 )
                return true; // POSIX / UNC / relative path — no scheme anywhere
            if ( colon == 1 )
            {
                // Windows drive path: "C:/…", "C:\…" (or the bare "C:" root).
                if ( !source.at( 0 ).isLetter() )
                    return false;
                return source.size() == 2 || source.at( 2 ) == QLatin1Char( '/' )
                       || source.at( 2 ) == QLatin1Char( '\\' );
            }
            if ( colon == 0 )
                return false; // Qt resource ":/…" / ":…" — never a local path
            // Every remaining colon is local exactly when it lives INSIDE a
            // path component — after a separator — because ':' is a legal
            // POSIX filename character there. A colon before any separator
            // terminates a scheme-like leading token (provider URI, remote
            // URL, subdataset driver prefix); a colon with no separator at
            // all (relative "weird:name.tif") is inherently ambiguous and
            // fails closed to non-local.
            const int slash = source.indexOf( QLatin1Char( '/' ) );
            const int backslash = source.indexOf( QLatin1Char( '\\' ) );
            const int firstSep = slash < 0 ? backslash
                              : ( backslash < 0 ? slash : qMin( slash, backslash ) );
            return firstSep >= 0 && firstSep < colon;
        }
    } // namespace local_source

    /// Thrown by validateBandPreflight when a layer's radiometric state does
    /// not lawfully transition to the required unit (ADR 0158 — fail closed).
    class RadiometricStateMismatchException : public std::runtime_error
    {
      public:
        explicit RadiometricStateMismatchException( const QString &message )
            : std::runtime_error( message.toStdString() ) {}
    };

    /// Directed-acyclic radiometric state machine (see
    /// docs/adr/0158-radiometric-physics-state-system.md). Identity is always
    /// lawful; backwards inversions (e.g. BOA→DN) and unit-jumping shortcuts
    /// (DN→BOA, DN→BT, TOA→BT) are unlawful.
    class RadiometricState
    {
      public:
        /// Metadata key carrying the unit marker (QgsMapLayer custom property,
        /// persisted as GDAL DEFAULT-domain metadata item).
        static QString metadataKey();

        /// Validates whether a direct transition from unit 'from' to 'to' is
        /// physically lawful.
        static bool canTransition( RadiometricUnit from, RadiometricUnit to ) noexcept;

        /// Converts RadiometricUnit to the canonical production metadata token.
        static QString unitToString( RadiometricUnit unit );

        /// Parses a metadata string (case-insensitive) to RadiometricUnit.
        /// Unrecognized strings degrade to DigitalNumber (rawest fail-safe).
        static RadiometricUnit stringToUnit( const QString &str );

        /// Reads the layer's radiometric unit: custom property, then GDAL
        /// file metadata; missing marker ⇒ DigitalNumber.
        static RadiometricUnit layerUnit( const QgsRasterLayer *layer );

        /// Preflight check on a raster layer: reads SICNU_RADIOMETRIC_STATE
        /// metadata and throws RadiometricStateMismatchException when the
        /// layer's state cannot lawfully reach @p required (equal states and
        /// lawful forward transitions pass).
        static void validateBandPreflight( const QgsRasterLayer *layer, RadiometricUnit required );

        /// Writes the radiometric state marker into the layer (custom
        /// property, plus best-effort GDAL file metadata). Returns false only
        /// for a null layer.
        static bool setLayerRadiometricState( QgsRasterLayer *layer, RadiometricUnit unit );
    };

} // namespace exp_radiometric
