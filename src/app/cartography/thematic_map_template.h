// thematic_map_template.h — Scientific thematic map layout factory.
//
// Builds production-grade QGIS print layouts (A4/A3, portrait/landscape) with
// the standard remote-sensing thematic elements pre-wired: main map frame,
// continuous legend, scale bar, coordinate grid, north arrow, and title.
#pragma once

#include <QString>

class QgsPrintLayout;
class QgsLayoutItemMap;
class QgsLayoutItemLegend;
class QgsLayoutItemScaleBar;
class QgsLayoutItemMapGrid;
class QgsLayoutItemPicture;
class QgsLayoutItemLabel;

namespace sicnu::app
{

struct ThematicMapTemplateOptions
{
    QString layoutName;
    QString pageSize = QStringLiteral( "A4" ); // "A4" or "A3"
    bool landscape = true;
    QString title = QStringLiteral( "Thematic Map" );
    QString mapCrsAuthId = QStringLiteral( "EPSG:4326" );
    bool addLegend = true;
    bool addScaleBar = true;
    bool addGrid = true;
    bool addNorthArrow = true;
};

/// Creates and populates a print layout inside the current QgsProject
/// using the scientific thematic template. Returns the layout on success,
/// nullptr otherwise (error is reported via errorMessage).
QgsPrintLayout *createThematicMapLayout( const ThematicMapTemplateOptions &options,
                                         QString *errorMessage = nullptr );

} // namespace sicnu::app
