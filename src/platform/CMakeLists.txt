# sicnu_digest — the repository's single SHA-256 authority (ADR 0218;
# Qt-free, GDAL-free, std-only leaf). digest.cpp used to be compiled directly
# into nine registered targets (sicnu_platform, rs_processing_framework and
# seven leaf OBJECT sub-targets) — one implementation carried nine times, and
# the module-includes gate rightly reports that as duplicate compilation.
# Every consumer now links this target instead; sicnu_platform carries it as
# a PRIVATE link dependency ($<LINK_ONLY> keeps the symbols flowing to the
# sdk export set without growing its interface).
add_library(sicnu_digest STATIC digest.cpp)
target_include_directories(sicnu_digest PUBLIC
  $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/src>
  $<INSTALL_INTERFACE:include>
)
# Same placement discipline as sicnu_platform: digest symbols ride inside
# shared libraries (sicnu_processing), so the static archive needs PIC.
set_target_properties(sicnu_digest PROPERTIES POSITION_INDEPENDENT_CODE ON)
install( TARGETS sicnu_digest
  EXPORT ExpRSTargets
  ARCHIVE DESTINATION lib COMPONENT sdk
  LIBRARY DESTINATION lib COMPONENT sdk
  INCLUDES DESTINATION include
)

# sicnu_platform — the bottom-layer durability authority (Qt-free, GDAL-free,
# dependency-free beyond portable.h). Home of the single sidecar write
# authority (durable_sidecar.h) — every sidecar-class durable write converges
# here; dataset GROUP publishing stays in geo::atomic_fs. See
# durable_sidecar.h for the two-layer contract.
add_library(sicnu_platform STATIC durable_sidecar.cpp)
add_library(Sicnu::Platform ALIAS sicnu_platform)
target_include_directories(sicnu_platform PUBLIC
  $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/src>
  $<INSTALL_INTERFACE:include>
)
# The digest authority is carried, not re-exported: PRIVATE keeps
# sicnu::digest out of the platform interface while the archive keeps
# resolving its symbols.
target_link_libraries(sicnu_platform PRIVATE sicnu_digest)
# Consumers of the write authority include shared libraries (sicnu_runtime,
# qgis_analysis, sicnu_workflow, ...). Without PIC on this static archive the
# thread_local RNG in claimStagedPath() produces a TLS-offset relocation the
# linker refuses when placing it into a shared object.
set_target_properties(sicnu_platform PROPERTIES POSITION_INDEPENDENT_CODE ON)

# sicnu_sdk carries Sicnu::Platform in its installed export set; the
# authority must be exported alongside it or the SDK package config
# references a target that does not exist.
install( TARGETS sicnu_platform
  EXPORT ExpRSTargets
  ARCHIVE DESTINATION lib COMPONENT sdk
  LIBRARY DESTINATION lib COMPONENT sdk
  INCLUDES DESTINATION include
)


# The exported targets must ship their headers (the SDK package links
# ExpRS::sicnu_platform and ExpRS::sicnu_digest; without these the installed
# targets are unbuildable).
install( FILES durable_sidecar.h portable.h digest.h
  DESTINATION include/platform
  COMPONENT sdk
)
