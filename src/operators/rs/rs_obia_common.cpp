/***************************************************************************
 * rs_obia_common.cpp  —  see rs_obia_common.h
 ***************************************************************************/
#include "agent/harness/jsonio.h"
#include "rs_obia_common.h"

#include "geospatial/util/atomic_fs.h"
#include "operators/framework/rs_json_params.h"
#include "operators/framework/rs_operator_error.h"

#include <QFile>
#include <QSet>
#include <QTextStream>

#include <cerrno>
#include <cstdlib>
#include <limits>
#include <sstream>

namespace sicnu::operators::rs {
namespace obia {

Json::Value objectParam(const Json::Value& params, const std::string& key) {
    const Json::Value& v = params[key];
    if (v.isObject())
        return v;
    if (v.isString() && !v.asString().empty()) {
        Json::Value parsed;
        // #2759: bounded parse — an unbounded recursive parse of a hostile
        // string-encoded object SIGSEGVs past any catch.
        if (!sicnu::jsonio::parseBounded(v.asString(), parsed, nullptr, 128, 16 * 1024 * 1024) || !parsed.isObject())
            throw RSOperatorError(ErrorCode::InvalidParameter,
                                  "`" + key + "` must be a JSON object (optionally string-encoded)");
        return parsed;
    }
    return Json::Value(Json::objectValue); // absent / empty
}

bool hasObjectParam(const Json::Value& params, const std::string& key) {
    const Json::Value& v = params[key];
    if (v.isObject())
        return !v.empty();
    return v.isString() && !v.asString().empty();
}

int intKey(const std::string& key, const std::string& paramName) {
    errno = 0;
    char* end = nullptr;
    const long long v = std::strtoll(key.c_str(), &end, 10);
    if (errno != 0 || end == key.c_str() || *end != '\0')
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "`" + paramName + "` keys must be integers (got \"" + key + "\")");
    if (v < static_cast<long long>(std::numeric_limits<int>::min())
        || v > static_cast<long long>(std::numeric_limits<int>::max()))
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "`" + paramName + "` key is outside the representable class id range: \"" + key + "\"");
    return static_cast<int>(v);
}

namespace {

quint32 segmentKey(const std::string& key) {
    errno = 0;
    char* end = nullptr;
    const long long v = std::strtoll(key.c_str(), &end, 10);
    if (errno != 0 || end == key.c_str() || *end != '\0')
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "`segmentClasses` keys must be integers (got \"" + key + "\")");
    if (v < 0 || v > static_cast<long long>(std::numeric_limits<quint32>::max()))
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "`segmentClasses` key is outside the UInt32 segment id range: \"" + key + "\"");
    return static_cast<quint32>(v);
}

} // namespace

RsClassifierBackendParams classifierHyperParams(const Json::Value& params) {
    RsClassifierBackendParams p;
    p.rfNumTrees = params::getInt(params, "rfNumTrees", p.rfNumTrees);
    p.rfMaxDepth = params::getInt(params, "rfMaxDepth", p.rfMaxDepth);
    p.rfMinSampleCount = params::getInt(params, "rfMinSampleCount", p.rfMinSampleCount);
    p.mlpHiddenLayerSize = params::getInt(params, "mlpHiddenLayerSize", p.mlpHiddenLayerSize);
    p.mlpMaxIter = params::getInt(params, "mlpMaxIter", p.mlpMaxIter);
    if (p.rfNumTrees <= 0 || p.rfMaxDepth <= 0 || p.rfMinSampleCount <= 0
        || p.mlpHiddenLayerSize <= 0 || p.mlpMaxIter <= 0)
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "classifier hyperparameters must be > 0");
    return p;
}

QMap<quint32, int> parseInteractiveSegmentClasses(const Json::Value& segmentClasses,
                                                  const QSet<quint32>& knownSegIds,
                                                  const QSet<quint32>* eligible,
                                                  const std::string& unknownScope) {
    QMap<quint32, int> trainLabels;
    int unknownIds = 0;
    for (auto it = segmentClasses.begin(); it != segmentClasses.end(); ++it) {
        const quint32 segId = segmentKey(it.key().asString());
        // asInt() on strings/fractional numbers leaks Json::LogicError; keep
        // malformed mappings behind the operator error boundary.
        if (!it->isInt())
            throw RSOperatorError(ErrorCode::InvalidParameter,
                                  "segmentClasses values must be integer class ids");
        const int classId = it->asInt();
        if (classId <= 0)
            continue;
        if (!knownSegIds.contains(segId)) {
            ++unknownIds;
            continue;
        }
        if (!eligible || eligible->contains(segId))
            trainLabels.insert(segId, classId);
    }
    if (unknownIds > 0)
        throw RSOperatorError(ErrorCode::InvalidInputData,
                              "segmentClasses references " + std::to_string(unknownIds) +
                              " segment ids not present " + unknownScope);
    return trainLabels;
}

QHash<int, QColor> parseClassColors(const Json::Value& colors) {
    QHash<int, QColor> out;
    for (auto it = colors.begin(); it != colors.end(); ++it) {
        const int classId = intKey(it.key().asString(), "classColors");
        const QColor color(QString::fromStdString(it->asString()));
        if (classId <= 0 || !color.isValid())
            throw RSOperatorError(ErrorCode::InvalidParameter,
                                  "classColors entries must be {positive classId: \"#rrggbb\"}");
        out.insert(classId, color);
    }
    return out;
}

Json::Value accuracyToJson(const RsAccuracyAssessment::Result& acc) {
    Json::Value json(Json::objectValue);
    json["overallAccuracy"] = acc.overallAccuracy;
    json["kappa"] = acc.kappa;
    Json::Value classes(Json::arrayValue);
    for (int id : acc.classIds)
        classes.append(id);
    json["classes"] = classes;
    Json::Value confusion(Json::arrayValue);
    if (!acc.confusion.empty()) {
        for (int r = 0; r < acc.confusion.rows; ++r) {
            Json::Value row(Json::arrayValue);
            for (int c = 0; c < acc.confusion.cols; ++c)
                row.append(acc.confusion.at<int>(r, c));
            confusion.append(row);
        }
    }
    json["confusion"] = confusion;
    auto hashToJson = [](const QHash<int, double>& h) {
        Json::Value obj(Json::objectValue);
        for (auto it = h.constBegin(); it != h.constEnd(); ++it)
            obj[std::to_string(it.key())] = it.value();
        return obj;
    };
    json["producer"] = hashToJson(acc.producerAcc);
    json["user"] = hashToJson(acc.userAcc);
    json["f1"] = hashToJson(acc.f1);
    return json;
}

RsAccuracyAssessment::Result trainingAccuracy(const QMap<quint32, int>& trainLabels,
                                              const QMap<quint32, int>& segmentClasses) {
    QVector<int> yTrue;
    QVector<int> yPred;
    yTrue.reserve(trainLabels.size());
    yPred.reserve(trainLabels.size());
    for (auto it = trainLabels.constBegin(); it != trainLabels.constEnd(); ++it) {
        const auto predIt = segmentClasses.constFind(it.key());
        if (predIt == segmentClasses.constEnd())
            continue;
        yTrue.append(it.value());
        yPred.append(predIt.value());
    }
    if (yTrue.isEmpty())
        return {};
    return RsAccuracyAssessment::compute(yTrue, yPred);
}

void writeUncertaintyCsv(const std::string& path,
                         const QMap<quint32, double>& uncertainties,
                         const QMap<quint32, int>& segmentClasses) {
    // Stage-then-publish: a mid-write failure keeps the previous CSV intact
    // (r14-A; same discipline as the pipeline's raster writers).
    try {
        sicnu::geo::atomic_fs::writeFileAtomic(
            path, [&]( const std::string& stagedPath ) {
            QFile csv(QString::fromStdString(stagedPath));
            if (!csv.open(QIODevice::WriteOnly | QIODevice::Text))
                throw RSOperatorError(ErrorCode::FileNotWritable, "Cannot write " + path);
            QTextStream out(&csv);
            out << "segment_id,entropy,class_id\n";
            for (auto it = uncertainties.constBegin(); it != uncertainties.constEnd(); ++it)
                out << it.key() << ',' << QString::number(it.value(), 'g', 17)
                    << ',' << segmentClasses.value(it.key(), 0) << '\n';
            out.flush();
            if (csv.error() != QFile::NoError)
                throw RSOperatorError(ErrorCode::FileNotWritable,
                                      "Failed writing " + path + ": " + csv.errorString().toStdString());
            csv.close();
        });
    }
    catch (const sicnu::geo::GeoError& ex) {
        throw RSOperatorError(ErrorCode::FileNotWritable,
                              std::string("Cannot finalize output: ") + ex.what());
    }
}

} // namespace obia
} // namespace sicnu::operators::rs
