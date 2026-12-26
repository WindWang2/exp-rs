/***************************************************************************
  tests/test_longtail_swarm_w4_03.cpp — Cluster W4-03 regression cases.

  Pins the demo data provider's overflow-safe pagination and the demo Python
  operator plugin's visible publication feedback.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QString>

#include <string>
#include "support/host_python_process.h"

static QString readRepoText( const QString &relativePath )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( relativePath ) );
  if ( !file.open( QIODevice::ReadOnly ) )
  {
    // X-TE-01-F01: fail closed — an unreadable repo file used to yield an
    // empty string, which passes every negative-assertion pin
    // (REQUIRE(!contains)) and fails every positive one in confusing ways.
    FAIL( "readRepoText cannot open repo file: " + relativePath.toStdString() );
    return {};
  }
  return QString::fromUtf8( file.readAll() );
}

TEST_CASE( "data provider demo: pagination clamps external pages before multiplication [R1-_longtail-P3-46]", "[longtail][w4_03][plugins]" )
{
  const QString source = readRepoText( QStringLiteral( "examples/plugins/data-provider-demo/plugin.cpp" ) );
  REQUIRE_FALSE( source.isEmpty() );

  CHECK( source.contains( QStringLiteral( "std::uint64_t page = 0" ) ) );
  CHECK( source.contains( QStringLiteral( "const Json::Int64 rawPage = pageValue.asInt64()" ) ) );
  CHECK( source.contains( QStringLiteral( "pageValue.isUInt64()" ) ) );
  CHECK( source.contains( QStringLiteral( "const std::uint64_t lastPage = ( size - 1 ) / kPageSize" ) ) );
  CHECK( source.contains( QStringLiteral( "if ( page > lastPage )" ) ) );
  CHECK( source.contains( QStringLiteral( "const std::uint64_t begin = page * kPageSize" ) ) );
  CHECK( source.contains( QStringLiteral( "count = std::min( kPageSize, size - begin )" ) ) );
  CHECK_FALSE( source.contains( QStringLiteral( "const int begin = page * kPageSize" ) ) );
}

TEST_CASE( "python operator demo: publication count reaches the message bar [R1-_longtail-P3-45]", "[longtail][w4_03][plugins]" )
{
  const QString pluginPath = QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "examples/plugins/python-operator-demo/python/demo_python_plugin.py" ) );
  const QString probe = QString::fromUtf8( R"py(import importlib.util, sys, types
fake = types.ModuleType('exprs')
def operator(**_kwargs):
    def decorate(fn):
        return fn
    return decorate
fake.operator = operator
fake.publish_to_iface = lambda iface: 1
sys.modules['exprs'] = fake
spec = importlib.util.spec_from_file_location('demo_python_plugin', sys.argv[1])
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)
class Bar:
    def __init__(self):
        self.messages = []
    def pushMessage(self, *args, **kwargs):
        self.messages.append((args, kwargs))
class Iface:
    def __init__(self):
        self.bar = Bar()
    def messageBar(self):
        return self.bar
iface = Iface()
plugin = mod.classFactory(iface)
plugin.initGui()
if not iface.bar.messages:
    raise SystemExit('message bar was not used')
args, kwargs = iface.bar.messages[0]
if len(args) < 2 or args[1] != 'Published 1 operator(s)':
    raise SystemExit('unexpected publication message: ' + repr(iface.bar.messages))
print('published-message-ok')
)py" );

  QProcess process;
  process.setProcessEnvironment( sicnu::test::hostPythonEnvironment() );
  // TE-07-F09: SICNU_PYTHON_EXECUTABLE is harness-injected (also on Windows
  // where a `python3` alias often does not exist); fallback only outside CTest.
  process.start( qEnvironmentVariable( "SICNU_PYTHON_EXECUTABLE", "python3" ),
                 { QStringLiteral( "-c" ), probe, pluginPath } );
  REQUIRE( process.waitForFinished( 60000 ) );
  const std::string stderrText = process.readAllStandardError().toStdString();
  INFO( "stderr: " << stderrText );
  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( process.exitCode() == 0 );
  CHECK( QString::fromUtf8( process.readAllStandardOutput() ).contains( QStringLiteral( "published-message-ok" ) ) );
}
