add_library(gx_audit_core STATIC audit.cpp probe.cpp)
target_include_directories(gx_audit_core PUBLIC include)
target_link_libraries(gx_audit_core PUBLIC gx)

add_library(gx_audit_scan STATIC dol.cpp resources.cpp)
target_link_libraries(gx_audit_scan PUBLIC gx_audit_core runtime)
add_executable(gx_audit main.cpp)
target_link_libraries(gx_audit PRIVATE gx_audit_scan)

if(BUILD_TESTING)
    add_executable(gx_audit_test test.cpp)
    target_link_libraries(gx_audit_test PRIVATE gx_audit_scan)
    add_test(NAME tools.gx_audit COMMAND gx_audit_test)
endif()
