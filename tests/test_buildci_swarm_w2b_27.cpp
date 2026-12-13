/* Cluster W2b-27 regression case. */
#include <catch2/catch_test_macros.hpp>
#include <QDir>
#include <QFile>
#include <QString>
TEST_CASE("CSV golden generator parity is wired into ctest", "[buildci][w2b_27][ci]") {
  QFile file(QDir(QString::fromUtf8(CMAKE_SOURCE_DIR)).filePath(QStringLiteral("tests/CMakeLists.txt")));
  REQUIRE(file.open(QIODevice::ReadOnly));
  const QString text=QString::fromUtf8(file.readAll());
  CHECK(text.contains(QStringLiteral("test_csv_golden_parity")));
  CHECK(text.contains(QStringLiteral("gen_csv_golden.py --check")));
}
