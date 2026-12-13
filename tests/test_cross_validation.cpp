#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <QSet>
#include <cmath>
#include <opencv2/core.hpp>
#include "rs_cross_validation.h"
#include "rs_classifier_normalbayes.h"

using Catch::Approx;

namespace {
class ReflectiveBackend : public RsClassifierBackend {
public:
    struct Log {
        QVector<QSet<int>> trainLabels;
        QVector<QSet<int>> testLabels;
    };

    explicit ReflectiveBackend(Log *log) : mLog(log) {}

    bool fit(const cv::Mat &, const cv::Mat &y) override {
        QSet<int> labels;
        for (int i = 0; i < y.rows; ++i)
            labels.insert(y.at<int>(i, 0));
        mLog->trainLabels.append(labels);
        return true;
    }

    cv::Mat predict(const cv::Mat &X) const override {
        cv::Mat out(X.rows, 1, CV_32S);
        QSet<int> labels;
        for (int i = 0; i < X.rows; ++i) {
            const int label = static_cast<int>(X.at<float>(i, 0));
            labels.insert(label);
            out.at<int>(i, 0) = label;
        }
        mLog->testLabels.append(labels);
        return out;
    }

    QString name() const override { return QStringLiteral("reflective"); }

private:
    Log *mLog;
};

void makeGaussianData(cv::Mat &X, cv::Mat &y, int perClass = 200, int seed = 42) {
    cv::RNG rng(seed);
    const int total = perClass * 3;
    X.create(total, 2, CV_32F);
    y.create(total, 1, CV_32S);
    for (int i = 0; i < perClass; ++i) {
        X.at<float>(i, 0) = float(rng.gaussian(2.0)) + 5.0f;
        X.at<float>(i, 1) = float(rng.gaussian(2.0)) + 5.0f;
        y.at<int>(i, 0) = 1;
    }
    for (int i = 0; i < perClass; ++i) {
        X.at<float>(perClass + i, 0) = float(rng.gaussian(2.0)) + 20.0f;
        X.at<float>(perClass + i, 1) = float(rng.gaussian(2.0)) + 20.0f;
        y.at<int>(perClass + i, 0) = 2;
    }
    for (int i = 0; i < perClass; ++i) {
        X.at<float>(2*perClass + i, 0) = float(rng.gaussian(2.0)) + 5.0f;
        X.at<float>(2*perClass + i, 1) = float(rng.gaussian(2.0)) + 20.0f;
        y.at<int>(2*perClass + i, 0) = 3;
    }
}
}

TEST_CASE("CV: NormalBayes 5-fold on 3 Gaussians yields mean > 0.85", "[classify][cv]") {
    cv::Mat X, y;
    makeGaussianData(X, y);
    auto factory = []() -> std::unique_ptr<RsClassifierBackend> {
        return std::make_unique<RsClassifierNormalBayes>();
    };
    auto r = RsCrossValidation::kFold(X, y, factory, 5);
    REQUIRE(r.ok());
    REQUIRE(r.foldAccuracies.size() == 5);
    REQUIRE(r.meanAccuracy > 0.85);
}

TEST_CASE("CV: mean/std accuracy agree with an independent fold recomputation", "[classify][cv]") {
    cv::Mat X, y;
    makeGaussianData(X, y);
    auto factory = []() -> std::unique_ptr<RsClassifierBackend> {
        return std::make_unique<RsClassifierNormalBayes>();
    };
    auto r = RsCrossValidation::kFold(X, y, factory, 5);
    REQUIRE(r.foldAccuracies.size() == 5);

    double sum = 0.0;
    for (const double accuracy : r.foldAccuracies)
        sum += accuracy;
    const double expectedMean = sum / static_cast<double>(r.foldAccuracies.size());
    double squaredDeviations = 0.0;
    for (const double accuracy : r.foldAccuracies) {
        const double deviation = accuracy - expectedMean;
        squaredDeviations += deviation * deviation;
    }
    const double expectedStd = std::sqrt(
        squaredDeviations / static_cast<double>(r.foldAccuracies.size()));

    CHECK(r.meanAccuracy == Approx(expectedMean).epsilon(1e-12));
    CHECK(r.stdAccuracy == Approx(expectedStd).epsilon(1e-12));
}

TEST_CASE("CV: empty data returns error", "[classify][cv]") {
    cv::Mat X, y;
    auto factory = []() -> std::unique_ptr<RsClassifierBackend> {
        return std::make_unique<RsClassifierNormalBayes>();
    };
    auto r = RsCrossValidation::kFold(X, y, factory, 5);
    REQUIRE_FALSE(r.ok());
}

TEST_CASE("CV: class with < k samples folded to train only", "[classify][cv]") {
    cv::Mat X(13, 2, CV_32F);
    cv::Mat y(13, 1, CV_32S);
    cv::RNG rng(7);
    for (int i = 0; i < 10; ++i) {
        X.at<float>(i, 0) = 1.0f;
        X.at<float>(i, 1) = float(rng.gaussian(1.0));
        y.at<int>(i, 0) = 1;
    }
    for (int i = 10; i < 13; ++i) {
        X.at<float>(i, 0) = 2.0f;
        X.at<float>(i, 1) = float(rng.gaussian(1.0)) + 10.0f;
        y.at<int>(i, 0) = 2;
    }
    ReflectiveBackend::Log log;
    auto factory = [&log]() -> std::unique_ptr<RsClassifierBackend> {
        return std::make_unique<ReflectiveBackend>(&log);
    };
    auto r = RsCrossValidation::kFold(X, y, factory, 5, false);
    REQUIRE(r.ok());
    REQUIRE(r.foldAccuracies.size() == 5);
    REQUIRE(log.trainLabels.size() == 5);
    REQUIRE(log.testLabels.size() == 5);
    for (int fold = 0; fold < 5; ++fold) {
        INFO("fold: " << fold);
        CHECK(log.trainLabels[fold].contains(2));
        CHECK_FALSE(log.testLabels[fold].contains(2));
    }
}
