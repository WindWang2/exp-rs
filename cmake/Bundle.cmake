# ANTIGRAVITY: this file is a wholesale local replacement of upstream QGIS
# cmake/Bundle.cmake (refs/qgis/cmake/Bundle.cmake). Upstream wires a `bundle`
# custom target, NSIS installer options, CREATE_ZIP cache knobs and
# InstallRequiredSystemLibraries; this fork deliberately ships only a plain
# archive configuration because runtime dependency deployment is owned by the
# platform packaging scripts. An upstream sync must not reintroduce the QGIS
# bundle-target/NSIS hunks — everything below is the local hunk.
# Archive the install tree of SICNU GEO RS. Runtime dependency deployment is
# handled by the platform packaging scripts; CPack owns this archive target.
include_guard(GLOBAL)

set(CPACK_PACKAGE_NAME "sicnu-geo-rs")
set(CPACK_PACKAGE_VENDOR "SICNU")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "SICNU GEO RS remote sensing platform")
set(CPACK_PACKAGE_DESCRIPTION_FILE "${CMAKE_SOURCE_DIR}/README.md")
set(CPACK_PACKAGE_VERSION "${COMPLETE_VERSION}")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "SICNU GEO RS ${COMPLETE_VERSION}")
if(NOT CPACK_GENERATOR)
  if(WIN32)
    set(CPACK_GENERATOR "ZIP")
  else()
    set(CPACK_GENERATOR "TGZ")
  endif()
endif()

include(CPack)
