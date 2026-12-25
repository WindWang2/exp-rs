#pragma once

#include <QProcessEnvironment>
#include <QString>

namespace sicnu::test
{

// Environment for spawning an external host python3 from a C++ test.
// CTest's harness (cmake/SicnuTestEnv.cmake) pins PYTHONHOME/PYTHONPATH to the
// CMake-linked embedded Python runtime so in-process embedding finds stdlib.
// An external host python3 on PATH can be a different minor version (e.g.
// 3.14 vs 3.12); inheriting those pins loads the other runtime's stdlib and
// aborts in re/_compiler.py with `assert _sre.MAGIC == MAGIC, "SRE module
// mismatch"` (and hides host-only site-packages such as osgeo). External
// interpreters must resolve their own stdlib and sys.path.
inline QProcessEnvironment hostPythonEnvironment()
{
  QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
  env.remove( QStringLiteral( "PYTHONHOME" ) );
  env.remove( QStringLiteral( "PYTHONPATH" ) );
  return env;
}

} // namespace sicnu::test
