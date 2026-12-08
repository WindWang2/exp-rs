/* Cluster W2b-22 regression case. */
#include <catch2/catch_test_macros.hpp>
#include <QDir>
#include <QFile>
#include <QString>
TEST_CASE("static launcher parity gate is wired and --check is honored", "[buildci][w2b_22][ci]") {
  QFile cmake(QDir(QString::fromUtf8(CMAKE_SOURCE_DIR)).filePath(QStringLiteral("tests/CMakeLists.txt")));
  REQUIRE(cmake.open(QIODevice::ReadOnly));
  CHECK(QString::fromUtf8(cmake.readAll()).contains(QStringLiteral("check_launcher_parity.py --check")));
  QFile script(QDir(QString::fromUtf8(CMAKE_SOURCE_DIR)).filePath(QStringLiteral("scripts/check_launcher_parity.py")));
  REQUIRE(script.open(QIODevice::ReadOnly));
  const QString text=QString::fromUtf8(script.readAll());
  CHECK(text.contains(QStringLiteral("return 1 if args.check else 0")));
}
