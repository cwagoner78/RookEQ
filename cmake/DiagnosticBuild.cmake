file(GLOB_RECURSE inputs CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/plugin/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/plugin/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/dsp/*.h")
list(APPEND inputs "${CMAKE_CURRENT_SOURCE_DIR}/CMakeLists.txt"
    "${CMAKE_CURRENT_LIST_FILE}" "${CMAKE_CURRENT_LIST_DIR}/DiagnosticBuild.h.in")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${inputs})

set(fingerprint "${PROJECT_VERSION};${CMAKE_CXX_COMPILER_ID};${CMAKE_CXX_COMPILER_VERSION};${CMAKE_CXX_FLAGS};${CMAKE_CXX_FLAGS_RELEASE};${CMAKE_CXX_FLAGS_DEBUG}")
string(APPEND fingerprint ";${ROOKEQ_REPORT_URL};${ROOKEQ_UPLOAD_URL}")
foreach(input IN LISTS inputs)
    file(SHA256 "${input}" digest)
    file(RELATIVE_PATH name "${CMAKE_CURRENT_SOURCE_DIR}" "${input}")
    string(APPEND fingerprint ";${name}:${digest}")
endforeach()
string(SHA256 ROOKEQ_BUILD_ID "${fingerprint}")
configure_file(cmake/DiagnosticBuild.h.in generated/DiagnosticBuild.h @ONLY)
target_include_directories(RookEQ PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
