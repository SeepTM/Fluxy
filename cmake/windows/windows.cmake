
file(GLOB_RECURSE PLATFORM_SOURCES_GLOB
    ${GHARQAD}/sys/windows/*.cpp
    ${NYXARIA}/sys/windows/*.hpp
    ${NYXARIA}/sys/windows/*.h
)
set(PLATFORM_SOURCES ${PLATFORM_SOURCES_GLOB})

set(PLATFORM_LIBRARIES wininet wsock32 ws2_32 user32 rasapi32 iphlpapi ntdll wbemuuid)
include(cmake/windows/generate_product_version.cmake)
generate_product_version(
        QV2RAY_RC
        ICON "${CMAKE_SOURCE_DIR}/res/fluxy.ico"
        NAME "Fluxy"
        ORIGINAL_FILENAME "Fluxy.exe"
        BUNDLE "Fluxy"
        COMPANY_NAME "Fluxy contributors"
        COMPANY_COPYRIGHT "Fluxy and upstream contributors"
        FILE_DESCRIPTION "Fluxy proxy client"
        VERSION_MAJOR ${PROJECT_VERSION_MAJOR}
        VERSION_MINOR ${PROJECT_VERSION_MINOR}
        VERSION_PATCH ${PROJECT_VERSION_PATCH}
        VERSION_REVISION ${PROJECT_VERSION_TWEAK}
)
set(GUI_TYPE WIN32)
if (MINGW)
    embeed_resources()
#    add_compile_options("-static")
#    set(CMAKE_EXE_LINKER_FLAGS "-static")
    if (NOT DEFINED MinGW_ROOT)
        set(MinGW_ROOT "C:/msys64/mingw64")
    endif ()
elseif (MSVC)
    add_compile_options(/permissive-)
    add_compile_options("/utf-8")
    add_compile_options("/wd4702")
endif ()
