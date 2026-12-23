# cmake/PiRecipe.cmake — Pi vendor recipe digest binding.
#
# Relocated from src/agent/CMakeLists.txt: the freshness list lived next to
# the agent target and drifted — it still named `vendor/pi/runtime.lock.json`
# after upstream renamed it to `pi-1.8.0-runtime.lock.json` (dead configure
# dependency, so a pi-recipe change silently stopped re-running configure).
# The node lock IS a live digest input (`runtime.load_locks()` reads both
# locks) and stays on the list here, next to the Pi authority.
#
# Call from any directory scope after find_package(Python):
#   sicnu_pi_recipe_digest(<out-var>)
function(sicnu_pi_recipe_digest out_var)
  execute_process(
    COMMAND "${Python_EXECUTABLE}" -I -B
      "${CMAKE_SOURCE_DIR}/scripts/prepare_pi_product.py" --print-recipe-digest
    RESULT_VARIABLE _pi_recipe_result OUTPUT_VARIABLE _pi_recipe_digest
    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_VARIABLE _pi_recipe_error)
  string(LENGTH "${_pi_recipe_digest}" _pi_recipe_length)
  if(NOT _pi_recipe_result EQUAL 0 OR NOT _pi_recipe_length EQUAL 64
      OR NOT _pi_recipe_digest MATCHES "^[0-9a-f]+$")
    message(FATAL_ERROR "Cannot bind Pi vendor recipe: ${_pi_recipe_error}")
  endif()
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/vendor/pi/pi-1.11.0-runtime.lock.json"
    "${CMAKE_SOURCE_DIR}/vendor/pi/package.json"
    "${CMAKE_SOURCE_DIR}/vendor/pi/package-lock.json"
    "${CMAKE_SOURCE_DIR}/vendor/pi/patches/manifest.json"
    "${CMAKE_SOURCE_DIR}/vendor/pi/patches/0001-model-runtime-auth-context.source.patch"
    "${CMAKE_SOURCE_DIR}/vendor/pi/patches/0001-model-runtime-auth-context.dist.patch"
    "${CMAKE_SOURCE_DIR}/vendor/node/runtime.lock.json")
  set(${out_var} "${_pi_recipe_digest}" PARENT_SCOPE)
endfunction()
