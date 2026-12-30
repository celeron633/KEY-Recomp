# Opt-in only. Generate shards and registration tables from the same native index.
set(dol "${PROJECT_SOURCE_DIR}/disc/DATA/sys/main.dol")
set(mapping "${PROJECT_SOURCE_DIR}/prebuilt/RK5E01-functions.txt")
if(NOT EXISTS "${dol}" OR NOT EXISTS "${mapping}")
    message(FATAL_ERROR "Missing RK5E01 DOL or prebuilt function map. See docs/build/README.md")
endif()
file(SHA256 "${dol}" digest)
if(NOT digest STREQUAL "a73cd2f5b1768268451aa28efa649bcf95461b25a481fc4b6cd053c941cf9079")
    message(FATAL_ERROR "Expected RK5E01 Rev 0 main.dol")
endif()

set(native "${PROJECT_SOURCE_DIR}/runtime/native")
set(src "${PROJECT_SOURCE_DIR}/third_party/wiicompiled/translator/src")
file(GLOB_RECURSE inputs CONFIGURE_DEPENDS "${src}/*.cs" "${src}/*.csproj" "${native}/*.cpp" "${native}/*.h")
list(FILTER inputs EXCLUDE REGEX "/(bin|obj)/")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${inputs} "${dol}" "${mapping}")

set(config "${gen}/RK5E01.yml")
configure_file(rk5e01.yml.in "${config}" @ONLY)
set(output "${CMAKE_CURRENT_BINARY_DIR}")
if(DEFINED ENV{KEY_TRANSLATOR})
    # The Windows installer supplies a self-contained build from the same checkout.
    set(cli "$ENV{KEY_TRANSLATOR}")
else()
    find_program(DOTNET_EXECUTABLE dotnet HINTS "${PROJECT_SOURCE_DIR}/local/dotnet" REQUIRED)
    set(dotnet "${CMAKE_COMMAND}" -E env DOTNET_CLI_UI_LANGUAGE=en-US DOTNET_NOLOGO=1 "${DOTNET_EXECUTABLE}")
    execute_process(COMMAND ${dotnet} build "${src}/Translator.Cli/Translator.Cli.csproj"
        --configuration Release --artifacts-path "${output}/sdk" --output "${output}/cli"
        --nologo --verbosity quiet COMMAND_ERROR_IS_FATAL ANY)
    set(cli ${dotnet} "${output}/cli/Translator.Cli.dll")
endif()
set(index "${gen}/native-index.json")
execute_process(COMMAND ${cli} emit-native-index --project "${config}" --native-source-dir "${native}"
    --out "${index}" COMMAND_ERROR_IS_FATAL ANY)
# Passing a dereferenced CpuContext to an opaque helper can fool effect analysis
# into reporting no GPR reads. In particular WPAD requires the full context.
file(READ "${index}" metadata)
string(JSON count LENGTH "${metadata}" effects)
if(NOT count EQUAL 38)
    message(FATAL_ERROR "Unexpected RK5E01 native profile")
endif()
foreach(i RANGE 0 37)
    string(JSON address GET "${metadata}" effects ${i} address)
    string(JSON precise GET "${metadata}" effects ${i} isPrecise)
    if(precise AND NOT address STREQUAL "0x80664450")
        message(FATAL_ERROR "Review register synchronization for ${address}")
    endif()
endforeach()
execute_process(COMMAND ${cli} translate-recursive 0x80004050 --project "${config}"
    --outdir "${gen}/functions" --output-metadata "${gen}/base_translation_output.json"
    --threads 8 --native-source-dir "${native}" --native-index "${index}"
    --emit-build-shards "${gen}/build_shards" OUTPUT_FILE "${output}/translate.log"
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND ${cli} generate-data-init --project "${config}" COMMAND_ERROR_IS_FATAL ANY)
