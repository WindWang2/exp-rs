/***************************************************************************
 * layer_sections.cpp — general/metadata section implementation
 ***************************************************************************/
#include "layer_sections.h"

#include <QLabel>
#include <QVBoxLayout>

#include <qgsmaplayer.h>
#include <qgscoordinatereferencesystem.h>
#include <qgsrectangle.h>
#include <qgsrasterlayer.h>
#include <qgsvectorlayer.h>
#include <qgsfields.h>
#include <qgsfield.h>
#include <qgswkbtypes.h>

#include <algorithm>

#include <QStringList>
#include <QTextDocument>

namespace sicnu::app
{
namespace
{

QString escapeCell( const QString &text )
{
    return text.toHtmlEscaped();
}

} // namespace

// ── General ───────────────────────────────────────────────────────────────

LayerGeneralSection::LayerGeneralSection( QWidget *parent )
    : InspectorSection( parent )
{
    auto *layout = new QVBoxLayout( this );
    layout->setContentsMargins( 8, 8, 8, 8 );
    m_summary = new QLabel( this );
    m_summary->setObjectName( QStringLiteral( "rsInspectorGeneral" ) );
    m_summary->setTextFormat( Qt::RichText );
    m_summary->setAlignment( Qt::AlignTop | Qt::AlignLeft );
    m_summary->setWordWrap( true );
    layout->addWidget( m_summary );
    layout->addStretch( 1 );
}

bool LayerGeneralSection::supports( const SelectionContextSnapshot &snapshot ) const
{
    return snapshot.activeLayer != nullptr;
}

void LayerGeneralSection::populate( const SelectionContextSnapshot &snapshot )
{
    QgsMapLayer *layer = snapshot.activeLayer;
    if ( !layer )
    {
        m_summary->setText( tr( "No layer selected." ) );
        return;
    }

    const QString type = [&layer] {
        switch ( layer->type() )
        {
            case Qgis::LayerType::Raster:
                return tr( "Raster" );
            case Qgis::LayerType::Vector:
                return tr( "Vector" );
            case Qgis::LayerType::VectorTile:
                return tr( "Vector Tiles" );
            case Qgis::LayerType::Mesh:
                return tr( "Grid" );
            case Qgis::LayerType::PointCloud:
                return tr( "Point Cloud" );
            default:
                return tr( "Layer" );
        }
    }();
    const QString validity = layer->isValid() ? tr( "Valid" ) : tr( "Invalid / source missing" );
    const QString crs = layer->crs().isValid() ? layer->crs().authid() : tr( "Undefined" );
    const QgsRectangle extent = layer->extent();
    const QString extentText = extent.isEmpty()
                                   ? tr( "—" )
                                   : QStringLiteral( "%1, %2 — %3, %4" )
                                         .arg( extent.xMinimum(), 0, 'f', 2 )
                                         .arg( extent.yMinimum(), 0, 'f', 2 )
                                         .arg( extent.xMaximum(), 0, 'f', 2 )
                                         .arg( extent.yMaximum(), 0, 'f', 2 );

    QString extra;
    if ( auto *raster = qobject_cast<QgsRasterLayer *>( layer ) )
    {
        extra = tr( "<tr><td>Bands</td><td>%1</td></tr>"
                    "<tr><td>Pixel size</td><td>%2 × %3</td></tr>" )
                    .arg( raster->bandCount() )
                    .arg( raster->rasterUnitsPerPixelX(), 0, 'g', 6 )
                    .arg( raster->rasterUnitsPerPixelY(), 0, 'g', 6 );
    }
    else if ( auto *vector = qobject_cast<QgsVectorLayer *>( layer ) )
    {
        extra = tr( "<tr><td>Features</td><td>%1</td></tr>"
                    "<tr><td>Geometry type</td><td>%2</td></tr>" )
                    .arg( vector->featureCount() >= 0 ? QString::number( vector->featureCount() )
                                                        : tr( "unknown" ) )
                    .arg( escapeCell( QgsWkbTypes::displayString(
                        vector->wkbType() ) ) );
    }

    m_summary->setText(
        tr( "<b>%1</b><br>"
            "<table cellspacing='2'>"
            "<tr><td>Type</td><td>%2</td></tr>"
            "<tr><td>Status</td><td>%3</td></tr>"
            "<tr><td>CRS</td><td>%4</td></tr>"
            "<tr><td>Extent</td><td>%5</td></tr>"
            "%6"
            "</table>" )
            .arg( escapeCell( layer->name() ), type, validity, escapeCell( crs ),
                  extentText, extra ) );
}

// ── Metadata (lazy) ──────────────────────────────────────────────────────

LayerMetadataSection::LayerMetadataSection( QWidget *parent )
    : InspectorSection( parent )
{
    auto *layout = new QVBoxLayout( this );
    layout->setContentsMargins( 8, 8, 8, 8 );
    m_body = new QLabel( this );
    m_body->setObjectName( QStringLiteral( "rsInspectorMetadata" ) );
    m_body->setTextFormat( Qt::RichText );
    m_body->setAlignment( Qt::AlignTop | Qt::AlignLeft );
    m_body->setWordWrap( true );
    layout->addWidget( m_body );
    layout->addStretch( 1 );
}

bool LayerMetadataSection::supports( const SelectionContextSnapshot &snapshot ) const
{
    return snapshot.activeLayer != nullptr;
}

void LayerMetadataSection::populate( const SelectionContextSnapshot &snapshot )
{
    QgsMapLayer *layer = snapshot.activeLayer;
    if ( !layer )
    {
        m_body->setText( tr( "No layer selected." ) );
        return;
    }

    // Authoritative layer metadata (same source as the properties dialog).
    // Rendering through the shared rich-text label keeps this one bounded
    // page; a paged view arrives with the 100k work (Milestone O).
    m_body->setText( layer->htmlMetadata() );
}

void LayerMetadataSection::cancelPending()
{
    // Section is synchronous today; hook kept for the async metadata contract.
}

// ── Vector structure (Inspector 2.0, Milestone G) ─────────────────────────

VectorStructureSection::VectorStructureSection( QWidget *parent )
    : InspectorSection( parent )
{
    auto *layout = new QVBoxLayout( this );
    layout->setContentsMargins( 8, 8, 8, 8 );
    m_body = new QLabel( this );
    m_body->setObjectName( QStringLiteral( "rsInspectorVector" ) );
    m_body->setTextFormat( Qt::RichText );
    m_body->setAlignment( Qt::AlignTop | Qt::AlignLeft );
    m_body->setWordWrap( true );
    layout->addWidget( m_body );
    layout->addStretch( 1 );
}

bool VectorStructureSection::supports( const SelectionContextSnapshot &snapshot ) const
{
    return snapshot.firstVectorLayer() != nullptr;
}

void VectorStructureSection::populate( const SelectionContextSnapshot &snapshot )
{
    QgsVectorLayer *vector = snapshot.firstVectorLayer();
    if ( !vector )
    {
        m_body->setText( tr( "No vector layer selected." ) );
        return;
    }

    // Bounded field listing: first N fields, then a count of the remainder —
    // never an unbounded dump on the UI thread.
    constexpr int kMaxFields = 32;
    const QgsFields fields = vector->fields();
    QStringList fieldRows;
    const int listed = std::min( fields.count(), kMaxFields );
    for ( int i = 0; i < listed; ++i )
    {
        fieldRows += tr( "<tr><td>%1</td><td>%2</td></tr>" )
                         .arg( escapeCell( fields.at( i ).name() ),
                               escapeCell( fields.at( i ).typeName() ) );
    }
    const QString overflow =
        fields.count() > listed
            ? tr( "<tr><td colspan='2'>... and %1 more fields</td></tr>" ).arg( fields.count() - listed )
            : QString();

    const QString editState = vector->isEditable()
                                  ? ( vector->isModified() ? tr( "Editing (unsaved changes)" )
                                                           : tr( "Editing" ) )
                                  : ( vector->readOnly() ? tr( "Read-only" ) : tr( "Editable (not started)" ) );

    // Single-pass multi-arg substitution (review L #6): layer-provided text
    // may contain "%N" lookalikes — chained single-arg .arg() calls would let
    // them capture later values. One .arg(a1..a9) pass never re-scans
    // substituted content.
    m_body->setText(
        tr( "<b>%1</b><br>"
            "<table cellspacing='2'>"
            "<tr><td>Features</td><td>%2</td></tr>"
            "<tr><td>Selected features</td><td>%3</td></tr>"
            "<tr><td>Geometry type</td><td>%4</td></tr>"
            "<tr><td>CRS</td><td>%5</td></tr>"
            "<tr><td>Edit state</td><td>%6</td></tr>"
            "<tr><td>Fields</td><td>%7</td></tr>"
            "%8%9"
            "</table>" )
            .arg( escapeCell( vector->name() ),
                  vector->featureCount() >= 0 ? QString::number( vector->featureCount() )
                                              : tr( "unknown" ),
                  QString::number( vector->selectedFeatureCount() ),
                  escapeCell( QgsWkbTypes::displayString( vector->wkbType() ) ),
                  escapeCell( vector->crs().isValid() ? vector->crs().authid()
                                                      : tr( "Undefined" ) ),
                  editState,
                  QString::number( fields.count() ),
                  fieldRows.join( QString() ),
                  overflow ) );
}

// ── SAR context (Inspector 2.0, Milestone G) ──────────────────────────────

SarInfoSection::SarInfoSection( QWidget *parent )
    : InspectorSection( parent )
{
    auto *layout = new QVBoxLayout( this );
    layout->setContentsMargins( 8, 8, 8, 8 );
    m_body = new QLabel( this );
    m_body->setObjectName( QStringLiteral( "rsInspectorSar" ) );
    m_body->setTextFormat( Qt::RichText );
    m_body->setAlignment( Qt::AlignTop | Qt::AlignLeft );
    m_body->setWordWrap( true );
    layout->addWidget( m_body );
    layout->addStretch( 1 );
}

bool SarInfoSection::supports( const SelectionContextSnapshot &snapshot ) const
{
    // Conservative: the SAR tab exists only when the projection flagged SAR
    // (predicate override or the documented product-token heuristic).
    return snapshot.hasSar && snapshot.firstRasterLayer() != nullptr;
}

void SarInfoSection::populate( const SelectionContextSnapshot &snapshot )
{
    QgsRasterLayer *raster = snapshot.firstRasterLayer();
    if ( !raster )
    {
        m_body->setText( tr( "No SAR raster selected." ) );
        return;
    }

    // Standard SAR facts commonly present in product metadata. Extracted from
    // the authoritative provider metadata (in memory, one bounded pass).
    static const QStringList sarKeys = {
        QStringLiteral( "polarisation" ), QStringLiteral( "polarization" ),
        QStringLiteral( "orbit" ),        QStringLiteral( "incidence" ),
        QStringLiteral( "look" ),         QStringLiteral( "calibration" ),
        QStringLiteral( "pass" ),         QStringLiteral( "sensor" ),
        QStringLiteral( "beam" ),
    };

    // The provider's htmlMetadata() is an HTML document — render its TEXT in
    // the RichText label, not escaped markup soup (review L #7). Matching is
    // case-insensitive so title-case variants ("Polarisation") hit too.
    QTextDocument htmlText;
    htmlText.setHtml( raster->htmlMetadata() );
    const QStringList lines = htmlText.toPlainText().split( QLatin1Char( '\n' ) );
    QStringList facts;
    for ( const QString &line : lines )
    {
        const QString trimmed = line.trimmed();
        if ( trimmed.isEmpty() )
            continue;
        const QString lower = trimmed.toLower();
        for ( const QString &key : sarKeys )
        {
            if ( lower.contains( key ) )
            {
                facts += tr( "<tr><td>%1</td></tr>" ).arg( escapeCell( trimmed ) );
                break;
            }
        }
        if ( facts.size() >= 24 ) // bounded page
            break;
    }

    // Single-pass multi-arg (review L #6): metadata-derived text may contain
    // "%N" lookalikes that chained .arg() calls would substitute into.
    m_body->setText(
        tr( "<b>%1</b><br>"
            "Identified as a SAR product (heuristics from source / name; explicit detection can override)."
            "<table cellspacing='2'>"
            "<tr><td>Bands</td><td>%2</td></tr>"
            "<tr><td>CRS</td><td>%3</td></tr>"
            "%4"
            "</table>"
            "<br>%5" )
            .arg( escapeCell( raster->name() ),
                  QString::number( raster->bandCount() ),
                  escapeCell( raster->crs().isValid() ? raster->crs().authid()
                                                      : tr( "Undefined" ) ),
                  facts.join( QString() ),
                  facts.isEmpty()
                      ? tr( "No standard SAR fields (polarization / orbit / incidence angle) found in the provider metadata." )
                      : QString() ) );
}

} // namespace sicnu::app
