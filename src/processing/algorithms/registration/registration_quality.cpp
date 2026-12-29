// registration_quality.cpp — F13 Package F implementation.
#include "operators/algorithms/registration/registration_quality.h"

#include <QJsonArray>
#include <QJsonDocument>
#include "platform/durable_sidecar.h"
#include "processing/algorithms/feature_matcher.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <utility>

namespace sicnu::registration {

namespace {
// Rayleigh 90% quantile factor for bivariate normal errors: sqrt(-2 ln 0.1).
constexpr double kCe90NormalFactor = 2.145966026289347;
constexpr double kHomographyEps = 1e-9;

/// Least-squares-ish homography over the INLIER correspondences. The matcher
/// already fitted H on the full set; re-fitting on its inliers yields the
/// signed residual vectors (H·src − dst) the mean-residual/vector-field
/// products need. There is no homography on fewer than four inliers.
std::optional<std::array<double, 9>>
fitInlierHomography( const std::vector<RegistrationPoint> &points )
{
    std::vector<std::pair<double, double>> src;
    std::vector<std::pair<double, double>> dst;
    for ( const auto &p : points )
    {
        if ( !p.inlier || !std::isfinite( p.srcX ) || !std::isfinite( p.srcY )
             || !std::isfinite( p.dstX ) || !std::isfinite( p.dstY ) )
            continue;
        src.emplace_back( p.srcX, p.srcY );
        dst.emplace_back( p.dstX, p.dstY );
    }
    if ( src.size() < 4 )
        return std::nullopt;
    const auto fit = rs::algorithms::FeatureMatcher::estimateHomographyRansac(
        src, dst, 3.0, 2000, 0.99 );
    // Degenerate geometry keeps the identity fallback with an all-false mask;
    // reporting (src − dst) as a "residual" would fabricate a huge vector.
    int supported = 0;
    for (const bool inlier : fit.second) {
        if (inlier)
            ++supported;
    }
    if (supported < 4)
        return std::nullopt;
    for (const double coefficient : fit.first) {
        if (!std::isfinite(coefficient))
            return std::nullopt;
    }
    return fit.first;
}

/// Signed post-fit residual for one inlier, in destination pixels. False when
/// the projection is degenerate or non-finite (no vector may be claimed).
bool signedResidual( const std::array<double, 9> &h, const RegistrationPoint &p, double &ex,
                     double &ey )
{
    const double w = h[6] * p.srcX + h[7] * p.srcY + h[8];
    if ( std::abs( w ) < kHomographyEps )
        return false;
    const double hx = ( h[0] * p.srcX + h[1] * p.srcY + h[2] ) / w;
    const double hy = ( h[3] * p.srcX + h[4] * p.srcY + h[5] ) / w;
    ex = hx - p.dstX;
    ey = hy - p.dstY;
    return std::isfinite( ex ) && std::isfinite( ey );
}
} // namespace

RegistrationQualityReport RegistrationQuality::evaluate(const std::vector<RegistrationPoint>& points,
                                                        double imageWidth, double imageHeight,
                                                        double coverageRatio,
                                                        const RegistrationQualityOptions& options)
{
    RegistrationQualityReport rep;
    rep.coverageRatio = coverageRatio;

    std::vector<double> radial;
    double sqAcc = 0.0;
    for (const auto& p : points) {
        if (!p.inlier || !std::isfinite(p.residual))
            continue;
        const double r = p.residual; // callers fill residual from the consensus fit
        radial.push_back(r);
        sqAcc += r * r;
        ++rep.inlierCount;
    }
    rep.candidateCount = static_cast<int>(points.size());
    if (rep.inlierCount == 0) {
        rep.rmse = std::numeric_limits<double>::quiet_NaN();
        rep.ce90 = std::numeric_limits<double>::quiet_NaN();
        rep.ce90NormalReference = std::numeric_limits<double>::quiet_NaN();
        rep.ce90Degraded = true;
        rep.localConfidence.assign(points.size(), 0.0);
        return rep;
    }
    rep.rmse = std::sqrt(sqAcc / static_cast<double>(rep.inlierCount));

    // Mean residual vector is the mean of the SIGNED post-fit residuals
    // (H·src − dst), from a homography re-fitted on the inliers. The old
    // displacement-minus-median-shift proxy reported the rotation/scale trend
    // itself as a "regional bias" even for a perfect fit.
    {
        const auto h = fitInlierHomography(points);
        double sx = 0.0, sy = 0.0;
        int counted = 0;
        if (h) {
            for (const auto& p : points) {
                if (!p.inlier)
                    continue;
                double ex = 0.0, ey = 0.0;
                if (!signedResidual(*h, p, ex, ey))
                    continue;
                sx += ex;
                sy += ey;
                ++counted;
            }
        }
        rep.meanResidualX = counted > 0 ? sx / counted : 0.0;
        rep.meanResidualY = counted > 0 ? sy / counted : 0.0;
    }

    std::sort(radial.begin(), radial.end());
    if (rep.inlierCount >= options.ce90MinSamples) {
        // Nearest-rank empirical quantile: smallest radius containing 90% of
        // the inliers (the standard CE definition — no distribution
        // assumption, no interpolation across order statistics).
        const auto rank =
            static_cast<std::size_t>(std::ceil(0.90 * static_cast<double>(rep.inlierCount)));
        rep.ce90 = radial[std::min(rank, radial.size()) - 1];
    } else {
        rep.ce90Degraded = true;
        rep.ce90 = radial.back(); // honest: worst observed error
    }
    // Rayleigh reference: sigma is the per-axis normal sigma (MLE).
    const double sigma = std::sqrt(rep.rmse * rep.rmse / 2.0);
    rep.ce90NormalReference = kCe90NormalFactor * sigma;

    // ---- Local confidence ------------------------------------------------
    const double diag = std::hypot(std::max(1e-9, imageWidth), std::max(1e-9, imageHeight));
    const double supportRadius = std::max(1e-9, options.supportRadiusFraction * diag);
    const double residualScale = std::max(rep.rmse, 1e-6);
    rep.localConfidence.resize(points.size(), 0.0);
    // Bucket the inliers into supportRadius-sized cells: a neighbour can only
    // fall inside the radius from one of the 3x3 cells around the query cell,
    // so support is O(n) instead of O(n²) at the 4000-match cap.
    const auto cellFor = [supportRadius](double x, double y) {
        return std::make_pair(
            static_cast<std::int64_t>(std::floor(x / supportRadius)),
            static_cast<std::int64_t>(std::floor(y / supportRadius)));
    };
    std::map<std::pair<std::int64_t, std::int64_t>, std::vector<std::size_t>> supportCells;
    for (std::size_t i = 0; i < points.size(); ++i) {
        if (points[i].inlier)
            supportCells[cellFor(points[i].srcX, points[i].srcY)].push_back(i);
    }
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto& p = points[i];
        if (!p.inlier) {
            rep.localConfidence[i] = 0.0;
            continue;
        }
        int support = 0;
        const auto cell = cellFor(p.srcX, p.srcY);
        for (std::int64_t dx = -1; dx <= 1; ++dx) {
            for (std::int64_t dy = -1; dy <= 1; ++dy) {
                const auto it = supportCells.find({cell.first + dx, cell.second + dy});
                if (it == supportCells.end())
                    continue;
                for (const std::size_t index : it->second) {
                    const auto& q = points[index];
                    if (std::hypot(q.srcX - p.srcX, q.srcY - p.srcY) <= supportRadius)
                        ++support;
                }
            }
        }
        support = std::max(0, support - 1); // exclude self
        const double supportFactor =
            std::min(1.0, static_cast<double>(support)
                              / static_cast<double>(std::max(1, options.supportTargetCount)));
        const double residualFactor = std::exp(-p.residual / residualScale);
        const double scoreFactor = std::max(0.0, std::min(1.0, p.score));
        const double coverageFactor = std::max(0.0, std::min(1.0, coverageRatio));
        rep.localConfidence[i] =
            std::max(0.0, std::min(1.0, scoreFactor * residualFactor * supportFactor
                                         * coverageFactor));
    }
    std::vector<double> conf = rep.localConfidence;
    conf.erase(std::remove_if(conf.begin(), conf.end(),
                              [](double v) { return !(v > 0.0); }),
               conf.end());
    if (!conf.empty()) {
        const std::size_t mid = conf.size() / 2;
        std::nth_element(conf.begin(), conf.begin() + static_cast<std::ptrdiff_t>(mid),
                         conf.end());
        rep.medianConfidence = conf[mid];
    }
    return rep;
}

ResidualVectorField RegistrationQuality::residualField(const std::vector<RegistrationPoint>& points,
                                                       double imageWidth, double imageHeight,
                                                       int grid)
{
    ResidualVectorField field;
    field.grid = std::max(1, grid);
    field.extentMinX = 0.0;
    field.extentMinY = 0.0;
    field.cellWidth = std::max(1e-9, imageWidth / field.grid);
    field.cellHeight = std::max(1e-9, imageHeight / field.grid);
    field.cells.assign(static_cast<std::size_t>(field.grid) * field.grid, {});

    // Per-cell means of the SIGNED post-fit residuals (H·src − dst) from a
    // homography re-fitted on the inliers. The old displacement-minus-median
    // shift field showed the rotation/scale trend as a regional bias.
    const auto h = fitInlierHomography(points);
    if (!h)
        return field; // fewer than four inliers: no vector claim exists

    std::vector<double> sumX(field.cells.size(), 0.0), sumY(field.cells.size(), 0.0);
    std::vector<int> counts(field.cells.size(), 0);
    for (const auto& p : points) {
        if (!p.inlier || !std::isfinite(p.srcX) || !std::isfinite(p.srcY))
            continue;
        double ex = 0.0, ey = 0.0;
        if (!signedResidual(*h, p, ex, ey))
            continue;
        int gx = static_cast<int>(p.srcX / field.cellWidth);
        int gy = static_cast<int>(p.srcY / field.cellHeight);
        gx = std::max(0, std::min(field.grid - 1, gx));
        gy = std::max(0, std::min(field.grid - 1, gy));
        const auto idx = static_cast<std::size_t>(gy) * field.grid + gx;
        sumX[idx] += ex;
        sumY[idx] += ey;
        ++counts[idx];
    }
    for (std::size_t i = 0; i < field.cells.size(); ++i) {
        if (counts[i] == 0)
            continue;
        field.cells[i].meanDx = sumX[i] / counts[i];
        field.cells[i].meanDy = sumY[i] / counts[i];
        field.cells[i].count = counts[i];
    }
    return field;
}

QJsonObject RegistrationQuality::toJson(const RegistrationQualityReport& report,
                                        const ResidualVectorField& field, const QString& status,
                                        const QString& reason)
{
    QJsonObject doc;
    doc.insert(QStringLiteral("schema"), QStringLiteral("exp_rs_registration_quality/1"));
    doc.insert(QStringLiteral("status"), status);
    doc.insert(QStringLiteral("reason"), reason);
    QJsonObject acc;
    acc.insert(QStringLiteral("rmsePx"), report.rmse);
    acc.insert(QStringLiteral("ce90Px"), report.ce90);
    acc.insert(QStringLiteral("ce90Degraded"), report.ce90Degraded);
    acc.insert(QStringLiteral("ce90NormalReferencePx"), report.ce90NormalReference);
    acc.insert(QStringLiteral("inlierCount"), report.inlierCount);
    acc.insert(QStringLiteral("candidateCount"), report.candidateCount);
    acc.insert(QStringLiteral("coverageRatio"), report.coverageRatio);
    acc.insert(QStringLiteral("medianConfidence"), report.medianConfidence);
    doc.insert(QStringLiteral("accuracy"), acc);

    QJsonObject vf;
    vf.insert(QStringLiteral("grid"), field.grid);
    vf.insert(QStringLiteral("cellWidth"), field.cellWidth);
    vf.insert(QStringLiteral("cellHeight"), field.cellHeight);
    QJsonArray cells;
    for (const auto& c : field.cells) {
        QJsonObject cell;
        cell.insert(QStringLiteral("dx"), c.meanDx);
        cell.insert(QStringLiteral("dy"), c.meanDy);
        cell.insert(QStringLiteral("count"), c.count);
        cells.append(cell);
    }
    vf.insert(QStringLiteral("cells"), cells);
    doc.insert(QStringLiteral("residualField"), vf);
    return doc;
}

bool RegistrationQuality::writeReportAtomic(const QString& filePath, const QJsonObject& doc)
{
    if (filePath.isEmpty())
        return false;
    const QJsonDocument json(doc);
    const QByteArray payload = json.toJson(QJsonDocument::Indented);
    // R6: the single sidecar write authority — temp + fsync + atomic publish;
    // the QSaveFile lane committed bytes that were never fsynced.
    const sicnu::platform::sidecar::WriteResult result = sicnu::platform::sidecar::write(
      { filePath.toUtf8().constData(),
        std::string( payload.constData(), static_cast<std::size_t>( payload.size() ) ), "" } );
    return static_cast<bool>( result );
}
} // namespace sicnu::registration
