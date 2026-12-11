// thematic_map_template.cpp — Scientific thematic map layout factory.
#include "thematic_map_template.h"

#include "qgslayoutitemlabel.h"
#include "qgslayoutitemlegend.h"
#include "qgslayoutitemmap.h"
#include "qgslayoutitemmapgrid.h"
#include "qgslayoutitempage.h"
#include "qgslayoutitempicture.h"
#include "qgslayoutitemscalebar.h"
#include "qgslayoutmeasurementconverter.h"
#include "qgslayoutpagecollection.h"
#include "qgslayoutpoint.h"
#include "qgslayoutsize.h"
#include "qgsprintlayout.h"
#include "qgsproject.h"
#include "qgslayoutmanager.h"

#include <QFont>

namespace sicnu::app
{

QgsPrintLayout *createThematicMapLayout( const ThematicMapTemplateOptions &options,
                                         QString *errorMessage )
{
    QgsProject *project = QgsProject::instance();
    if ( !project )
    {
        if ( errorMessage )
            *errorMessage = QStringLiteral( "No active QgsProject" );
        return nullptr;
    }

    auto *layout = new QgsPrintLayout( project );
    layout->setName( options.layoutName.isEmpty() ? QStringLiteral( "Thematic Map" ) : options.layoutName );
    layout->initializeDefaults();

    // Configure page size & orientation.
    QgsLayoutItemPage *page = layout->pageCollection()->page( 0 );
    double pageW = 297.0;
    double pageH = 210.0;
    if ( page )
    {
        QgsLayoutSize size( 297.0, 210.0, Qgis::LayoutUnit::Millimeters );
        if ( options.pageSize.compare( QStringLiteral( "A3" ), Qt::CaseInsensitive ) == 0 )
            size = QgsLayoutSize( 420.0, 297.0, Qgis::LayoutUnit::Millimeters );
        if ( !options.landscape )
            size = QgsLayoutSize( size.height(), size.width(), Qgis::LayoutUnit::Millimeters );
        page->setPageSize( size );
        pageW = size.width();
        pageH = size.height();
    }

    // Title label.
    auto *title = new QgsLayoutItemLabel( layout );
    title->setText( options.title );
    QFont titleFont( QStringLiteral( "Sans Serif" ), 18, QFont::Bold );
    title->setFont( titleFont );
    title->setHAlign( Qt::AlignCenter );
    title->adjustSizeToText();
    title->attemptMove( QgsLayoutPoint( ( pageW - title->rect().width() ) / 2.0, 5.0, Qgis::LayoutUnit::Millimeters ) );
    layout->addLayoutItem( title );

    // Main map frame (occupies left-center ~70% of the page).
    auto *map = new QgsLayoutItemMap( layout );
    const double mapX = 10.0;
    const double mapY = 20.0;
    const double mapW = pageW * 0.68;
    const double mapH = pageH - 30.0;
    map->setRect( mapX, mapY, mapW, mapH );
    map->setCrs( QgsCoordinateReferenceSystem( options.mapCrsAuthId ) );
    layout->addLayoutItem( map );

    // Coordinate grid.
    if ( options.addGrid )
    {
        QgsLayoutItemMapGrid *grid = map->grid();
        grid->setEnabled( true );
        grid->setIntervalX( 1.0 );
        grid->setIntervalY( 1.0 );
        grid->setUnits( Qgis::MapGridUnit::MapUnits );
        grid->setStyle( Qgis::MapGridStyle::LineCrosses );
        grid->setCrossLength( 2.0 );
        grid->setAnnotationEnabled( true );
    }

    // Right sidebar column.
    const double sideX = mapX + mapW + 4.0;
    const double sideW = pageW - sideX - 10.0;

    // Legend.
    if ( options.addLegend )
    {
        auto *legend = new QgsLayoutItemLegend( layout );
        legend->setTitle( QStringLiteral( "Legend" ) );
        legend->setRect( sideX, mapY, sideW, 40.0 );
        legend->setLinkedMap( map );
        layout->addLayoutItem( legend );
    }

    // North arrow.
    if ( options.addNorthArrow )
    {
        auto *north = new QgsLayoutItemPicture( layout );
        north->setMode( Qgis::PictureFormat::SVG );
        north->setPicturePath( QStringLiteral( ":/images/north_arrows/default.svg" ) );
        north->setRect( sideX, mapY + 45.0, 20.0, 20.0 );
        north->setLinkedMap( map );
        north->setResizeMode( QgsLayoutItemPicture::Zoom );
        layout->addLayoutItem( north );
    }

    // Scale bar.
    if ( options.addScaleBar )
    {
        auto *scaleBar = new QgsLayoutItemScaleBar( layout );
        scaleBar->setStyle( QStringLiteral( "Single Box" ) );
        scaleBar->setLinkedMap( map );
        scaleBar->setUnits( Qgis::DistanceUnit::Kilometers );
        scaleBar->setNumberOfSegments( 4 );
        scaleBar->setNumberOfSegmentsLeft( 2 );
        scaleBar->setUnitsPerSegment( 10.0 );
        scaleBar->setHeight( 4.0 );
        scaleBar->setRect( sideX, pageH - 15.0, sideW, 12.0 );
        layout->addLayoutItem( scaleBar );
    }

    if ( !project->layoutManager()->addLayout( layout ) )
    {
        delete layout;
        if ( errorMessage )
            *errorMessage = QStringLiteral( "Failed to register layout in project layout manager" );
        return nullptr;
    }

    return layout;
}

} // namespace sicnu::app
