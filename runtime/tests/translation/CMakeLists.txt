# WiiCompiled names shards by content. Emit its source manifest before CMake
# creates the build graph, then compile only the base profile and its tables.
find_program(DOTNET_EXECUTABLE dotnet HINTS "${PROJECT_SOURCE_DIR}/local/dotnet" REQUIRED)
set(core "${PROJECT_SOURCE_DIR}/third_party/wiicompiled/translator/src/Translator.Core")
file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${core}/*.cs")
list(FILTER sources EXCLUDE REGEX "/(bin|obj)/")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    ${sources} "${core}/Translator.Core.csproj"
    "${CMAKE_CURRENT_SOURCE_DIR}/Program.cs" "${CMAKE_CURRENT_SOURCE_DIR}/TranslateSample.csproj")

set(output "${CMAKE_CURRENT_BINARY_DIR}")
set(dotnet "${CMAKE_COMMAND}" -E env DOTNET_CLI_UI_LANGUAGE=en-US DOTNET_NOLOGO=1 "${DOTNET_EXECUTABLE}")
# Both projects use SDK references only. Restore from the local SDK offline.
execute_process(
    COMMAND ${dotnet} build "${CMAKE_CURRENT_SOURCE_DIR}/TranslateSample.csproj"
            --configuration Release --artifacts-path "${output}/sdk" --output "${output}/app"
            "-p:RestoreSources=${output}" --nologo --verbosity quiet
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(
    COMMAND ${dotnet} "${output}/app/TranslateSample.dll" "${output}"
    COMMAND_ERROR_IS_FATAL ANY)

include("${output}/shards/shards.cmake")
set(bodies ${MKW_BASE_COMMON_SHARDS} ${MKW_BASE_PORTABLE_SENSITIVE_SHARDS})
add_library(synthetic_ppc OBJECT ${bodies} ${MKW_BASE_REGISTRATION_SOURCES})
target_link_libraries(synthetic_ppc PRIVATE runtime)
# The emitter retains labels on fall-through blocks and unused CR temporaries.
set_property(SOURCE ${bodies} APPEND
    PROPERTY COMPILE_OPTIONS -Wno-unused-label -Wno-unused-variable)
