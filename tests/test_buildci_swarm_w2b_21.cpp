/* Cluster W2b-21 regression case. */
#include <catch2/catch_test_macros.hpp>
#include <QDir>
#include <QFile>
#include <QString>
TEST_CASE("repository script gates are wired into ctest", "[buildci][w2b_21][ci]") {
  QFile file(QDir(QString::fromUtf8(CMAKE_SOURCE_DIR)).filePath(QStringLiteral("tests/CMakeLists.txt")));
  REQUIRE(file.open(QIODevice::ReadOnly));
  const QString text=QString::fromUtf8(file.readAll());
  CHECK(text.contains(QStringLiteral("test_curriculum_integrity")));
  CHECK(text.contains(QStringLiteral("test_lab_registry_integrity")));
  CHECK(text.contains(QStringLiteral("test_mcp_stdio_contract")));
}
