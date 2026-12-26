// Path tests — verify AppPaths uses dynamic path resolution, not hardcoded paths
// Custom main required: AppPaths uses QCoreApplication::applicationDirPath()
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_session.hpp>

#include "app/app_paths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QString>

int main(int argc, char *argv[]) {
  QCoreApplication app(argc, argv);
  const int result = Catch::Session().run(argc, argv);
  return result;
}

TEST_CASE("AppPaths::prefixPath returns valid path", "[paths]") {
  QString path = AppPaths::prefixPath();
  REQUIRE_FALSE(path.isEmpty());
  REQUIRE(QFileInfo(path).isAbsolute());
}

TEST_CASE("AppPaths::resolveDataPath produces correct paths", "[paths]") {
  SECTION("returns absolute path") {
    QString path = AppPaths::resolveDataPath("data/sample_crops.tif");
    REQUIRE(QFileInfo(path).isAbsolute());
  }

  SECTION("ends with expected relative suffix") {
    QString path = AppPaths::resolveDataPath("data/sample_crops.tif");
    REQUIRE(path.endsWith("data/sample_crops.tif"));
  }

  SECTION("handles nested relative paths") {
    QString path = AppPaths::resolveDataPath("data/subdir/file.tif");
    REQUIRE(path.endsWith("data/subdir/file.tif"));
  }
}

TEST_CASE("AppPaths::dataDir returns data directory", "[paths]") {
  QString path = AppPaths::dataDir();
  REQUIRE_FALSE(path.isEmpty());
  REQUIRE(path.endsWith("data"));
  REQUIRE(QFileInfo(path).isAbsolute());
}

TEST_CASE("AppPaths::samplesDataDir resolves bundled lab datasets", "[paths][samples]") {
  // samplesDataDir() walks candidate directories and returns the first that
  // exists on disk; it returns an empty string when none are present. Sample
  // rasters are no longer committed to VCS (tests synthesise fixtures at
  // runtime), so the directory may legitimately be absent — the contract under
  // test is "resolve-or-empty", not "always present". When a directory is
  // resolved it must be absolute.
  // TE-09-F06: the checkout ships data/samples/ (manifest.template.json is
  // committed there), so a healthy resolver must NOT return empty. An
  // empty-SUCCEED branch masked an always-returns-empty regression.
  QString path = AppPaths::samplesDataDir();
  REQUIRE_FALSE( path.isEmpty() );
  REQUIRE( QFileInfo( path ).isAbsolute() );
  const QDir samples( path );
  REQUIRE( samples.exists() );
  REQUIRE_FALSE( samples.entryList( QDir::NoDotAndDotDot | QDir::AllEntries ).isEmpty() );
}

TEST_CASE("main.cpp does not use hardcoded paths", "[paths]") {
  QFile file(QString::fromUtf8(CMAKE_SOURCE_DIR "/src/app/main.cpp"));
  REQUIRE(file.open(QIODevice::ReadOnly | QIODevice::Text));
  const QString content = QString::fromUtf8(file.readAll());
  REQUIRE_FALSE(content.isEmpty());
  REQUIRE_FALSE(content.contains("/home/kevin/projects/exp-rs"));
  REQUIRE(content.contains("AppPaths::"));
}
