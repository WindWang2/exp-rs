// src/processing/providers/qgis_algorithms/algorithms/raster/raster_statistics.cpp
#include "raster_statistics.h"

#include <processing/qgsprocessingparameters.h>
#include <processing/qgsprocessingoutputs.h>
#include <processing/qgsprocessingcontext.h>
#include <processing/qgsprocessingfeedback.h>
#include <qgsrasterlayer.h>
#include <qgsrasterdataprovider.h>
#include <qgsrasterinterface.h>
#include <qgsrectangle.h>

#include <QFile>
#include <QSaveFile>
#include <QTextStream>

#include <cmath>
#include <limits>

void RasterStatisticsAlgorithm::initAlgorithm( const QVariantMap & )
{
    addParameter( new QgsProcessingParameterRasterLayer( QStringLiteral( "INPUT" ), QObject::tr( "Input layer" ) ) );
    addParameter( new QgsProcessingParameterFileDestination( QStringLiteral( "OUTPUT" ), QObject::tr( "Statistics" ),
        QObject::tr( "Text files (*.txt)" ), QVariant(), true ) );
    addOutput( new QgsProcessingOutputString( QStringLiteral( "STATISTICS" ), QObject::tr( "Statistics text" ) ) );
}

QVariantMap RasterStatisticsAlgorithm::processAlgorithm( const QVariantMap &parameters, QgsProcessingContext &context, QgsProcessingFeedback *feedback )
{
    QgsRasterLayer *layer = parameterAsRasterLayer( parameters, QStringLiteral( "INPUT" ), context );
    if ( !layer || !layer->dataProvider() )
        throw QgsProcessingException( invalidRasterError( parameters, QStringLiteral( "INPUT" ) ) );

    feedback->setProgressText( QObject::tr( "Calculating statistics..." ) );

    QgsRasterDataProvider *provider = layer->dataProvider();
    int bandCount = provider->bandCount();

    QString output;
    QVariantMap results;

    QStringList lines;
    lines << QStringLiteral( "Raster Statistics: %1" ).arg( layer->name() );
    lines << QStringLiteral( "Bands: %1" ).arg( bandCount );
    lines << QStringLiteral( "" );

    for ( int band = 1; band <= bandCount; ++band )
    {
        if ( feedback->isCanceled() )
            break;

        feedback->setProgress( 100.0 * ( band - 1 ) / bandCount );

        QgsRasterBandStats stats = provider->bandStatistics( band,
            Qgis::RasterBandStatistic::Min | Qgis::RasterBandStatistic::Max |
            Qgis::RasterBandStatistic::Mean | Qgis::RasterBandStatistic::StdDev );

        const bool gathered = stats.statsGathered.testFlag( Qgis::RasterBandStatistic::Min )
                              && stats.statsGathered.testFlag( Qgis::RasterBandStatistic::Max )
                              && stats.statsGathered.testFlag( Qgis::RasterBandStatistic::Mean )
                              && stats.statsGathered.testFlag( Qgis::RasterBandStatistic::StdDev );
        const bool usable = gathered
                            && std::isfinite( stats.minimumValue )
                            && std::isfinite( stats.maximumValue )
                            && std::isfinite( stats.mean )
                            && std::isfinite( stats.stdDev )
                            && stats.minimumValue <= stats.maximumValue
                            && !( stats.minimumValue == std::numeric_limits<double>::max()
                                  && stats.maximumValue == std::numeric_limits<double>::lowest() );
        lines << QStringLiteral( "Band %1:" ).arg( band );
        if ( !usable )
        {
            lines << QStringLiteral( "  (no valid pixel statistics)" );
        }
        else
        {
            lines << QStringLiteral( "  Minimum: %1" ).arg( stats.minimumValue );
            lines << QStringLiteral( "  Maximum: %1" ).arg( stats.maximumValue );
            lines << QStringLiteral( "  Mean: %1" ).arg( stats.mean );
            lines << QStringLiteral( "  Std Dev: %1" ).arg( stats.stdDev );
        }
        lines << QStringLiteral( "" );
    }

    feedback->setProgress( 100 );
    results[QStringLiteral( "STATISTICS" )] = lines.join( QLatin1Char( '\n' ) );

    if ( parameters.contains( QStringLiteral( "OUTPUT" ) ) &&
         !parameterAsFileOutput( parameters, QStringLiteral( "OUTPUT" ), context ).isEmpty() )
    {
        output = parameterAsFileOutput( parameters, QStringLiteral( "OUTPUT" ), context );
        // EN-08-F14: atomic write with the commit gate — the QFile + close()
        // flow silently reported success through short writes and disk-full
        // flush failures.
        QSaveFile file( output );
        if ( !file.open( QIODevice::WriteOnly | QIODevice::Text ) )
        {
            throw QgsProcessingException( QObject::tr( "Cannot write output file: %1" ).arg( output ) );
        }
        QTextStream ts( &file );
        for ( const QString &line : lines )
            ts << line << "\n";
        ts.flush();
        if ( !file.commit() )
        {
            throw QgsProcessingException( QObject::tr( "Cannot write output file: %1 (%2)" )
                                              .arg( output, file.errorString() ) );
        }
        results[QStringLiteral( "OUTPUT" )] = output;
    }

    return results;
}

QString RasterStatisticsAlgorithm::shortHelpString() const
{
    return QObject::tr( "Computes per-band minimum, maximum, mean, and standard deviation for a raster layer. "
                        "Results can be written to a text file or returned as processing output." );
}

QVariantMap RasterStatisticsAlgorithm::metadata() const
{
    return QVariantMap{
        { QStringLiteral( "purpose" ), QObject::tr( "Summarizes raster band value distributions for quality checks and preprocessing." ) },
        { QStringLiteral( "useCases" ), QStringList{
              QObject::tr( "Inspect band ranges before classification or enhancement" ),
              QObject::tr( "Document dataset statistics for lab reports" ),
              QObject::tr( "Validate imported imagery" )
          } },
        { QStringLiteral( "prerequisites" ), QStringList{ QObject::tr( "Input must be a readable raster layer." ) } },
        { QStringLiteral( "limitations" ), QStringList{ QObject::tr( "Statistics depend on the raster provider's cached or computed band stats." ) } },
        { QStringLiteral( "workflowHints" ), QStringList{ QObject::tr( "Run before contrast stretch or classification to choose sensible thresholds." ) } }
    };
}
