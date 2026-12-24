# GUI-free Python plugin hosting core (ADR 0023): out-of-process worker pool,
# IPC server, app-interface proxy/bridge, and the plugin adapter/host.
qt_add_library(sicnu_python_isolated STATIC
    app_interface_bridge.cpp
    python_ipc_server.cpp
    python_plugin_adapter.cpp
    python_plugin_host.cpp
    python_worker_process.cpp
    python_worker_process_pool.cpp
    shared_memory_segment.cpp
    ${CMAKE_SOURCE_DIR}/src/app/active_view_host.cpp
)

target_include_directories(sicnu_python_isolated PUBLIC
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/core
    ${CMAKE_SOURCE_DIR}/src/app
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_BINARY_DIR}
)

target_link_libraries(sicnu_python_isolated PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Network
    sicnu_processing
    Sicnu::data
    qgis_core
    qgis_gui
    # #2838: the worker spawn consumes the shared environment baseline
    # (exprs::baselineChildEnvironment) — the SDK leaf is Qt-free and static.
    sicnu_sdk
)

# Linkable into shared libs (sicnu_core's PluginHost under SICNU_EMBED_PYTHON).
set_target_properties(sicnu_python_isolated PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)

# Install Python worker daemon and helper scripts for deployment/packaging
install(DIRECTORY ${CMAKE_SOURCE_DIR}/src/python/scripts
    DESTINATION share/sicnu_geo_rs
    FILES_MATCHING PATTERN "*.py"
)
