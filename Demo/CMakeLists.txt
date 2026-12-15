# resources.zip is generated from Demo/Resources at build time instead of
# being shipped by hand. Every demo mounts bin/resources.zip and resolves
# `:/shaders/...`, `:/textures/...`, `:/castle/...` etc. against it, so the
# archive is always in sync with the shaders and assets in the repo.
set(OMEGA_RESOURCES_DIR ${CMAKE_CURRENT_SOURCE_DIR}/Resources)
set(OMEGA_RESOURCES_ZIP ${CMAKE_SOURCE_DIR}/bin/resources.zip)
set(OMEGA_RESOURCES_LIST ${CMAKE_CURRENT_BINARY_DIR}/resources_files.txt)

file(GLOB_RECURSE OMEGA_RESOURCE_FILES CONFIGURE_DEPENDS
     RELATIVE ${OMEGA_RESOURCES_DIR}
     ${OMEGA_RESOURCES_DIR}/*)
list(FILTER OMEGA_RESOURCE_FILES EXCLUDE REGEX "(^|/)\\.DS_Store$")
list(FILTER OMEGA_RESOURCE_FILES EXCLUDE REGEX "\\.zip$")
list(SORT OMEGA_RESOURCE_FILES)

# One path per line for `cmake -E tar --files-from`. file(CONFIGURE) only
# rewrites the list when it changes, so unchanged trees don't re-zip.
string(REPLACE ";" "\n" OMEGA_RESOURCE_LINES "${OMEGA_RESOURCE_FILES}")
file(CONFIGURE OUTPUT ${OMEGA_RESOURCES_LIST}
     CONTENT "${OMEGA_RESOURCE_LINES}\n" @ONLY)

set(OMEGA_RESOURCE_DEPS ${OMEGA_RESOURCE_FILES})
list(TRANSFORM OMEGA_RESOURCE_DEPS PREPEND ${OMEGA_RESOURCES_DIR}/)

add_custom_command(
    OUTPUT ${OMEGA_RESOURCES_ZIP}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_SOURCE_DIR}/bin
    COMMAND ${CMAKE_COMMAND} -E rm -f ${OMEGA_RESOURCES_ZIP}
    COMMAND ${CMAKE_COMMAND} -E tar cf ${OMEGA_RESOURCES_ZIP} --format=zip
            --files-from=${OMEGA_RESOURCES_LIST}
    WORKING_DIRECTORY ${OMEGA_RESOURCES_DIR}
    DEPENDS ${OMEGA_RESOURCE_DEPS} ${OMEGA_RESOURCES_LIST}
    COMMENT "Packing Demo/Resources into bin/resources.zip"
    VERBATIM
)
add_custom_target(OmegaResources ALL DEPENDS ${OMEGA_RESOURCES_ZIP})

set(OMEGA_DEMOS Basic Scene Portal Rooms Outdoor Castle)
foreach(demo IN LISTS OMEGA_DEMOS)
    add_subdirectory(${demo})
    add_dependencies(${demo} OmegaResources)
endforeach()
