/* Cluster W2b-33 regression case. */
#include <catch2/catch_test_macros.hpp>
#include <QDir>
#include <QFile>
#include <QString>
TEST_CASE("scripts/dev oracle and mutation tests run in CI", "[buildci][w2b_33][ci]") {
  QFile file(QDir(QString::fromUtf8(CMAKE_SOURCE_DIR)).filePath(QStringLiteral(".github/workflows/ci.yml")));
  REQUIRE(file.open(QIODevice::ReadOnly));
  const QString text=QString::fromUtf8(file.readAll());
  CHECK(text.contains(QStringLiteral("scripts-dev-oracles:")));
  CHECK(text.contains(QStringLiteral("python3 -m unittest discover -s scripts/dev/tests -t scripts/dev")));
  CHECK(text.contains(QStringLiteral("python3 scripts/dev/tests/mutation_checks.py")));
  CHECK(text.contains(QStringLiteral("timeout-minutes: 10")));
}
