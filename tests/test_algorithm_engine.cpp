#include <catch2/catch_test_macros.hpp>

#include "processing/framework/algorithm_engine.h"
#include "processing/framework/python_processing_provider_adapter.h"
#include "processing/framework/atomic_algorithm_registry.h"
#include "operators/framework/tool_path_manager.h"

#include <QTemporaryDir>
#include <QSettings>
#include <QCoreApplication>
#include <QFile>

TEST_CASE("AlgorithmEngine - AlgorithmProviderAdapter registration seam", "[processing][algorithm_engine][provider]") {
    auto& engine = sicnu::AlgorithmEngine::instance();

    class StubProviderAdapter : public sicnu::AlgorithmProviderAdapter {
    public:
        QString providerId() const override { return QStringLiteral("stub_provider"); }
        QString providerName() const override { return QStringLiteral("Stub Provider"); }
        sicnu::ProviderResourceProfile resourceProfile() const override {
            return sicnu::ProviderResourceProfile::InProcessThread;
        }
        void initialize() override { m_initialized = true; }
        void discoverAlgorithms(sicnu::AlgorithmEngine &) override {}
        bool m_initialized = false;
    };

    auto provider = std::make_shared<StubProviderAdapter>();
    engine.registerProvider(provider);

    REQUIRE(provider->m_initialized);
    bool foundStub = false;
    for (const auto& p : engine.registeredProviders()) {
        if (p && p->providerId() == QStringLiteral("stub_provider")) {
            foundStub = true;
            break;
        }
    }
    REQUIRE(foundStub);
}

TEST_CASE("AlgorithmEngine - PythonProcessingProviderAdapter resource profile and discovery", "[processing][algorithm_engine][python_provider]") {
    auto& engine = sicnu::AlgorithmEngine::instance();
    engine.initialize();

    auto providers = engine.registeredProviders();
    sicnu::AlgorithmProviderAdapterPtr pythonProvider = nullptr;
    for (const auto& p : providers) {
        if (p && p->providerId() == QStringLiteral("python_plugins")) {
            pythonProvider = p;
            break;
        }
    }

    REQUIRE(pythonProvider != nullptr);
    CHECK(pythonProvider->providerName() == QStringLiteral("Python Plugins"));
    CHECK(pythonProvider->resourceProfile() == sicnu::ProviderResourceProfile::PythonWorkerProcess);

    auto adapterPtr = std::dynamic_pointer_cast<sicnu::PythonProcessingProviderAdapter>(pythonProvider);
    REQUIRE(adapterPtr != nullptr);

    sicnu::processing::AlgorithmDescriptor desc;
    desc.id = "py:test_algorithm_108";
    desc.displayName = "Test Python Algo 108";
    desc.group = "Python Test";
    desc.description = "Test algorithm for issue 108";

    auto pyAlgo = std::make_shared<sicnu::processing::PythonAlgorithmAdapter>(desc, [](const Json::Value&, sicnu::processing::ProgressCallback, std::function<bool()>) {
        return Json::Value(Json::objectValue);
    });

    adapterPtr->addAlgorithm(pyAlgo);

    auto found = sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter("py:test_algorithm_108");
    REQUIRE(found != nullptr);
    CHECK(found->descriptor().id == "py:test_algorithm_108");

    // Verify discoverAlgorithms re-populates stored algorithms into AtomicAlgorithmRegistry
    sicnu::processing::AtomicAlgorithmRegistry::instance().unregisterAdapter("py:test_algorithm_108");
    CHECK(sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter("py:test_algorithm_108") == nullptr);

    pythonProvider->discoverAlgorithms(engine);
    CHECK(sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter("py:test_algorithm_108") != nullptr);
}

TEST_CASE("AlgorithmEngine reads tool paths under the GUI settings identity (X-UI-06-F02)",
          "[processing][algorithm_engine][settings]") {
    // #2311 X-UI-06-F02: the preferences dialog writes tools/gdalPath under
    // the GUI identity ("SICNU"/"SICNU GEO RS"), but initialize() read a
    // plain QSettings — in a CLI/MCP process that is a DIFFERENT file, so the
    // user's configured tool paths silently never applied. The read must use
    // the explicit GUI identity, like outputs_commands.cpp already does.
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    QFile probe(tmp.filePath(QStringLiteral("gdalinfo")));
    REQUIRE(probe.open(QIODevice::WriteOnly));
    probe.close();

    QSettings guiSettings(QStringLiteral("SICNU"), QStringLiteral("SICNU GEO RS"));
    const QVariant prevGdal = guiSettings.value(QStringLiteral("tools/gdalPath"));
    const QVariant prevOtb = guiSettings.value(QStringLiteral("tools/otbPath"));
    guiSettings.setValue(QStringLiteral("tools/gdalPath"), tmp.path());
    guiSettings.sync();

    // Simulate a CLI-identity process: the default QSettings identity must
    // NOT match the GUI's, or the test proves nothing.
    const QString prevOrg = QCoreApplication::organizationName();
    const QString prevApp = QCoreApplication::applicationName();
    // TE-02-F03: restore user QSettings and process identity on every exit
    // path (an exception from initialize() used to strand them).
    struct EngineEnvRestore
    {
        QSettings &s;
        QVariant gdal, otb;
        QString org, app;
        ~EngineEnvRestore()
        {
            ToolPathManager::instance().setGdalPath(QString());
            QCoreApplication::setOrganizationName(org);
            QCoreApplication::setApplicationName(app);
            if ( gdal.isValid() )
                s.setValue(QStringLiteral("tools/gdalPath"), gdal);
            else
                s.remove(QStringLiteral("tools/gdalPath"));
            if ( otb.isValid() )
                s.setValue(QStringLiteral("tools/otbPath"), otb);
            s.sync();
        }
    } envRestore{ guiSettings, prevGdal, prevOtb, prevOrg, prevApp };

    QCoreApplication::setOrganizationName(QStringLiteral("x-cli-org"));
    QCoreApplication::setApplicationName(QStringLiteral("x-cli-app"));

    sicnu::AlgorithmEngine::instance().initialize();

    CHECK(ToolPathManager::instance().gdalToolPath(QStringLiteral("gdalinfo"))
          == tmp.filePath(QStringLiteral("gdalinfo")));

    // Process-global state restored by envRestore guard above.
}
