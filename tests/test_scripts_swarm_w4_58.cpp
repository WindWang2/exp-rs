/***************************************************************************
  tests/test_scripts_swarm_w4_58.cpp — Cluster W4-58 regression case.

  check_lab_registry.py must report a corrupt lab document as a named
  violation through the --json envelope (exit 1, parseable JSON), not die on
  a JSONDecodeError traceback that leaves machine consumers with nothing.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QProcess>
#include <QString>

#include <string>

TEST_CASE( "lab registry gate: corrupt lab JSON is a typed violation, not a traceback [R1-scripts-P3-13]",
           "[scripts][w4_58][labs]" )
{
  const QString probe = QString::fromUtf8( R"py(import sys, os, json, io, tempfile, contextlib
sys.path.insert(0, 'scripts')
import check_lab_registry as m
with tempfile.TemporaryDirectory() as td:
    labs = os.path.join(td, 'data', 'labs')
    os.makedirs(os.path.join(labs, 'packs'))
    with open(os.path.join(labs, 'corrupt.lab.json'), 'w') as f:
        f.write('{ not json')
    with open(os.path.join(labs, 'lab-registry.json'), 'w') as f:
        json.dump({'canonical': {}, 'alias_packs': {}}, f)
    m.LABS = labs
    m.PACKS = os.path.join(labs, 'packs')
    m.REGISTRY = os.path.join(labs, 'lab-registry.json')
    sys.argv = ['check_lab_registry.py', '--json']
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        rc = m.main()
    if rc != 1:
        raise SystemExit('expected rc 1, got %d' % rc)
    payload = json.loads(buf.getvalue())
    if payload.get('ok') is not False:
        raise SystemExit('expected ok:false envelope, got %r' % payload)
    reasons = [x['reason'] for x in payload['violations']]
    if not any('not valid JSON' in r for r in reasons):
        raise SystemExit('corruption not reported as a violation: %r' % reasons)
print('corruption-gate-ok')
)py" );

  QProcess process;
  process.setWorkingDirectory( QStringLiteral( CMAKE_SOURCE_DIR ) );
  process.start( QStringLiteral( "python3" ), { QStringLiteral( "-c" ), probe } );
  REQUIRE( process.waitForFinished( 60000 ) );
  const std::string stderrText = process.readAllStandardError().toStdString();

  INFO( "stderr: " << stderrText );
  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( process.exitCode() == 0 );
  CHECK( stderrText.find( "Traceback" ) == std::string::npos );
  CHECK( stderrText.find( "JSONDecodeError" ) == std::string::npos );
  CHECK( QString::fromUtf8( process.readAllStandardOutput() ).contains( QStringLiteral( "corruption-gate-ok" ) ) );
}
