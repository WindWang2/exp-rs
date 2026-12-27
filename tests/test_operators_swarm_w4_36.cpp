/***************************************************************************
 * test_operators_swarm_w4_36.cpp — regression tests for issue-sweep cluster W4-36
 ***************************************************************************/
#include <catch2/catch_test_macros.hpp>

#include "operators/otb/otb_bundle_to_perfect_sensor_operator.h"
#include "operators/otb/otb_svm_classification_operator.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/framework/tool_path_manager.h"

#include <json/json.h>

#include <QFile>
#include <QIODevice>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>

#include <algorithm>
#include <limits>
#include <string>
#include <vector>

using namespace sicnu::operators::otb;

namespace {

bool requiredContains(const Json::Value& schema, const std::string& name) {
    if (!schema["required"].isArray())
        return false;
    for (const Json::Value& required : schema["required"]) {
        if (required.isString() && required.asString() == name)
            return true;
    }
    return false;
}

class TimeoutProbeOperator : public OtbOperatorBase {
public:
    std::string name() const override { return "otb:timeout_probe"; }

protected:
    QString otbApplicationName() const override { return QStringLiteral("TimeoutProbe"); }

    QStringList buildOtbArgs(const Json::Value& params,
                             sicnu::operators::RSOperatorContext& context) const override {
        Q_UNUSED(context);
        QStringList args{QStringLiteral("-out"), QString::fromStdString(params["output"].asString())};
        if (params.isMember("input") && params["input"].isString())
            args << QStringLiteral("-in") << QString::fromStdString(params["input"].asString());
        return args;
    }
};

class OtbPathOverride {
public:
    explicit OtbPathOverride(const QString& path) { ToolPathManager::instance().setOtbPath(path); }
    ~OtbPathOverride() { ToolPathManager::instance().setOtbPath(QString()); }
};

void writeFakeOtbCli(const QTemporaryDir& tempDir) {
    const QString program = tempDir.filePath(QStringLiteral("otbcli_TimeoutProbe"));
    QFile script(program);
    REQUIRE(script.open(QIODevice::WriteOnly | QIODevice::Text));
    // Real OTB writes its declared -out target on success; the staged
    // publish contract (#2768) fails a run whose output file is missing.
    const char* scriptText =
        "#!/bin/sh\n"
        "prev=\n"
        "for arg in \"$@\"; do\n"
        "  if [ \"$prev\" = \"-out\" ]; then : > \"$arg\"; fi\n"
        "  prev=$arg\n"
        "done\n"
        "exit 0\n";
    REQUIRE(script.write(scriptText) != -1);
    script.close();
    REQUIRE(QFile::setPermissions(program,
                                  QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
}

} // anonymous namespace

TEST_CASE("otb bundle_to_perfect_sensor: schema declares inputs and output [F-S-operators-otb-01-04]", "[operators][otb]") {
    OtbBundleToPerfectSensorOperator op;

    const Json::Value schema = op.schema();
    REQUIRE(schema["properties"]["ms"]["format"].asString() == "raster");
    REQUIRE(schema["properties"]["pan"]["format"].asString() == "raster");
    REQUIRE(schema["properties"]["output"]["SicnuFileRole"].asString() == "output");
    REQUIRE(requiredContains(schema, "ms"));
    REQUIRE(requiredContains(schema, "pan"));
    REQUIRE(requiredContains(schema, "output"));

    const Json::Value metadata = op.metadata();
    REQUIRE(metadata["group"].asString() == "fusion");
    REQUIRE(!metadata["purpose"].asString().empty());
    REQUIRE(metadata["tags"].size() >= 2);
}

TEST_CASE("otb base: timeout aliases are declared and safely parsed [F-S-operators-otb-01-02]", "[operators][otb]") {
    SECTION("schema declares the optional aliases") {
        OtbBundleToPerfectSensorOperator op;
        const Json::Value schema = op.schema();
        for (const char* name : {"max_runtime_s", "timeout_s", "timeout"}) {
            REQUIRE(schema["properties"].isMember(name));
            REQUIRE(schema["properties"][name]["type"].asString() == "number");
            REQUIRE(schema["properties"][name]["required"].asBool() == false);
            REQUIRE(!requiredContains(schema, name));
        }
    }

#if defined(Q_OS_UNIX)
    SECTION("non-finite timeout is a typed parameter error") {
        QTemporaryDir tempDir;
        REQUIRE(tempDir.isValid());
        OtbPathOverride pathOverride(tempDir.path());

        writeFakeOtbCli(tempDir);

        TimeoutProbeOperator op;
        sicnu::operators::RSOperatorContext context;
        Json::Value params(Json::objectValue);
        params["output"] = tempDir.filePath(QStringLiteral("out.tif")).toStdString();
        params["timeout_s"] = std::numeric_limits<double>::infinity();

        try {
            op.run(params, context);
            FAIL("Expected RSOperatorError");
        } catch (const sicnu::operators::RSOperatorError& e) {
            REQUIRE(e.code() == sicnu::operators::ErrorCode::InvalidParameter);
        }
    }
#endif
}

TEST_CASE("otb base: command log redacts URI credentials [R1-operators-P3-19]", "[operators][otb]") {
#if defined(Q_OS_UNIX)
    QTemporaryDir tempDir;
    REQUIRE(tempDir.isValid());
    writeFakeOtbCli(tempDir);
    OtbPathOverride pathOverride(tempDir.path());

    std::vector<std::string> logs;
    sicnu::operators::RSOperatorContext context;
    context.setLogCallback([&logs](const std::string& message, const std::string&) {
        logs.push_back(message);
    });

    TimeoutProbeOperator op;
    Json::Value params(Json::objectValue);
    params["output"] = tempDir.filePath(QStringLiteral("out.tif")).toStdString();
    params["input"] = "/vsicurl/https://user:secret@example.com/data.tif?token=abc123&format=tif";
    op.run(params, context);

    std::string commandLog;
    for (const std::string& message : logs) {
        if (message.rfind("Command:", 0) == 0)
            commandLog = message;
    }
    REQUIRE(!commandLog.empty());
    REQUIRE(commandLog.find("secret") == std::string::npos);
    REQUIRE(commandLog.find("abc123") == std::string::npos);
    REQUIRE(commandLog.find("user:***@example.com") != std::string::npos);
    REQUIRE(commandLog.find("token=***") != std::string::npos);
#else
    SKIP("fake otbcli shell probe is Unix-specific");
#endif
}

TEST_CASE("otb svm_classification: small positive C survives argument formatting [F-S-operators-otb-01-03]", "[operators][otb]") {
    class Probe : public OtbSvmClassificationOperator {
    public:
        using OtbSvmClassificationOperator::buildOtbArgs;
    } op;

    QTemporaryDir tempDir;
    REQUIRE(tempDir.isValid());
    const auto touch = [&tempDir](const QString& name) {
        const QString path = tempDir.filePath(name);
        QFile file(path);
        REQUIRE(file.open(QIODevice::WriteOnly));
        file.close();
        return path;
    };

    sicnu::operators::RSOperatorContext context;
    Json::Value params(Json::objectValue);
    params["input"] = touch(QStringLiteral("input.tif")).toStdString();
    params["vector"] = touch(QStringLiteral("training.shp")).toStdString();
    params["output"] = tempDir.filePath(QStringLiteral("model.txt")).toStdString();
    params["C"] = 4.9e-5;

    const QStringList args = op.buildOtbArgs(params, context);
    const int cIndex = args.indexOf(QStringLiteral("-classifier.libsvm.c"));
    REQUIRE(cIndex >= 0);
    REQUIRE(cIndex + 1 < args.size());
    const QString formatted = args.at(cIndex + 1);
    REQUIRE(formatted != QStringLiteral("0.0000"));
    bool numeric = false;
    const double roundTrip = formatted.toDouble(&numeric);
    REQUIRE(numeric);
    REQUIRE(roundTrip > 4.8e-5);
    REQUIRE(roundTrip < 5.0e-5);

    const Json::Value cSchema = op.schema()["properties"]["C"];
    REQUIRE(cSchema["exclusiveMinimum"].asDouble() == 0.0);
}

TEST_CASE("otb svm_classification: invalid C is a typed parameter error [R1-operators-P3-20]", "[operators][otb]") {
    class Probe : public OtbSvmClassificationOperator {
    public:
        using OtbSvmClassificationOperator::buildOtbArgs;
    } op;

    QTemporaryDir tempDir;
    REQUIRE(tempDir.isValid());
    const auto touch = [&tempDir](const QString& name) {
        const QString path = tempDir.filePath(name);
        QFile file(path);
        REQUIRE(file.open(QIODevice::WriteOnly));
        file.close();
        return path;
    };

    sicnu::operators::RSOperatorContext context;
    Json::Value params(Json::objectValue);
    params["input"] = touch(QStringLiteral("input.tif")).toStdString();
    params["vector"] = touch(QStringLiteral("training.shp")).toStdString();
    params["output"] = tempDir.filePath(QStringLiteral("model.txt")).toStdString();

    for (double badC : {-1.0, 0.0,
                        std::numeric_limits<double>::infinity(),
                        std::numeric_limits<double>::quiet_NaN()}) {
        params["C"] = badC;
        try {
            op.buildOtbArgs(params, context);
            FAIL("Expected RSOperatorError");
        } catch (const sicnu::operators::RSOperatorError& e) {
            REQUIRE(e.code() == sicnu::operators::ErrorCode::InvalidParameter);
        }
    }
}
