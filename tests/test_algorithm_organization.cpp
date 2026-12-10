// Algorithm organization tests — verify metadata quality for search and categorization
#include <catch2/catch_test_macros.hpp>

#include <processing/qgsprocessingalgorithm.h>
#include <processing/qgsprocessingprovider.h>
#include <processing/providers/qgis_algorithms/provider.h>
#include <processing/providers/gdal_tools/provider.h>
#include <processing/providers/otb_tools/provider.h>

#include <QHash>
#include <QSet>

#include <utility>

namespace
{
struct LoadedProviders
{
    LoadedProviders()
    {
        qgisProvider.load();
        gdalProvider.load();
        otbProvider.load();
    }

    QgisAlgorithmsProvider qgisProvider;
    GdalToolsProvider gdalProvider;
    OtbToolsProvider otbProvider;
};

template <typename Fn>
void forEachAlgorithm( LoadedProviders &providers, Fn &&fn )
{
    const std::pair<QgsProcessingProvider *, const char *> entries[] = {
        { &providers.qgisProvider, "qgis" },
        { &providers.gdalProvider, "gdal" },
        { &providers.otbProvider, "otb" },
    };
    for ( const auto &[provider, name] : entries )
        for ( const auto *alg : provider->algorithms() )
            fn( provider, QString::fromLatin1( name ), alg );
}
} // namespace

TEST_CASE("All algorithms have non-empty group", "[processing][organization]") {
    LoadedProviders providers;

    forEachAlgorithm(providers, [](QgsProcessingProvider *, const QString &providerName, const QgsProcessingAlgorithm *alg) {
        INFO("Algorithm: " << providerName.toStdString() << ":" << alg->id().toStdString());
        CHECK_FALSE(alg->group().isEmpty());
    });
}

TEST_CASE("All algorithms have non-empty groupId", "[processing][organization]") {
    LoadedProviders providers;

    forEachAlgorithm(providers, [](QgsProcessingProvider *, const QString &providerName, const QgsProcessingAlgorithm *alg) {
        INFO("Algorithm: " << providerName.toStdString() << ":" << alg->id().toStdString());
        CHECK_FALSE(alg->groupId().isEmpty());
    });
}

TEST_CASE("All algorithms have tags for search", "[processing][organization]") {
    LoadedProviders providers;

    forEachAlgorithm(providers, [](QgsProcessingProvider *, const QString &providerName, const QgsProcessingAlgorithm *alg) {
        INFO("Algorithm: " << providerName.toStdString() << ":" << alg->id().toStdString());
        CHECK_FALSE(alg->tags().isEmpty());
    });
}

TEST_CASE("Algorithm groups are consistent within provider", "[processing][organization]") {
    QgisAlgorithmsProvider qgisProvider;
    qgisProvider.load();

    QSet<QString> groups;
    for (const auto *alg : qgisProvider.algorithms()) {
        groups.insert(alg->group());
    }

    // Should have a reasonable number of groups (not too many, not too few)
    CHECK(groups.size() >= 3);
    CHECK(groups.size() <= 20);
}

// --- Smoke tests: verify algorithm instantiation and basic properties ---

TEST_CASE("QGIS native algorithms have valid displayName", "[processing][smoke]") {
    QgisAlgorithmsProvider provider;
    provider.load();

    int count = 0;
    for (const auto *alg : provider.algorithms()) {
        INFO("Algorithm: " << alg->id().toStdString());
        CHECK_FALSE(alg->displayName().isEmpty());
        count++;
    }
    CHECK(count > 0);
}

TEST_CASE("GDAL algorithms have valid displayName", "[processing][smoke]") {
    GdalToolsProvider provider;
    provider.load();

    int count = 0;
    for (const auto *alg : provider.algorithms()) {
        INFO("Algorithm: " << alg->id().toStdString());
        CHECK_FALSE(alg->displayName().isEmpty());
        count++;
    }
    CHECK(count > 0);
}

TEST_CASE("OTB algorithms have valid displayName", "[processing][smoke]") {
    OtbToolsProvider provider;
    provider.load();

    int count = 0;
    for (const auto *alg : provider.algorithms()) {
        INFO("Algorithm: " << alg->id().toStdString());
        CHECK_FALSE(alg->displayName().isEmpty());
        count++;
    }
    CHECK(count > 0);
}

TEST_CASE("All algorithms have unique IDs within provider", "[processing][smoke]") {
    LoadedProviders providers;

    QHash<QgsProcessingProvider *, QSet<QString>> idsByProvider;
    forEachAlgorithm(providers, [&idsByProvider](QgsProcessingProvider *provider, const QString &providerName, const QgsProcessingAlgorithm *alg) {
        INFO("Algorithm: " << providerName.toStdString() << ":" << alg->id().toStdString());
        CHECK_FALSE(idsByProvider[provider].contains(alg->id()));
        idsByProvider[provider].insert(alg->id());
    });
    CHECK(idsByProvider.size() == 3);
}

TEST_CASE("All algorithms have valid flags", "[processing][smoke]") {
    LoadedProviders providers;

    int count = 0;
    forEachAlgorithm(providers, [&count](QgsProcessingProvider *, const QString &providerName, const QgsProcessingAlgorithm *alg) {
        INFO("Algorithm: " << providerName.toStdString() << ":" << alg->id().toStdString());
        const auto flags = alg->flags();
        constexpr int validMask = ( 1 << 1 ) | ( 1 << 2 ) | ( 1 << 3 ) | ( 1 << 4 )
                                | ( 1 << 5 ) | ( 1 << 6 ) | ( 1 << 7 ) | ( 1 << 8 )
                                | ( 1 << 9 ) | ( 1 << 10 ) | ( 1 << 11 ) | ( 1 << 12 )
                                | ( 1 << 13 ) | ( 1 << 14 ) | ( 1 << 15 );
        const int bits = static_cast<int>( flags );
        INFO( "flags: " << bits );
        CHECK( ( bits & ~validMask ) == 0 );
        CHECK( ( bits & validMask ) != 0 );
        count++;
    });
    CHECK(count > 0);
}
