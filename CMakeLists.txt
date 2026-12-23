cmake_minimum_required(VERSION 3.24)
project(MediaDownloader VERSION 0.0.2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

option(MD_FETCH_WXWIDGETS "Download and statically build wxWidgets when it is not installed" ON)
option(MD_BUILD_TESTS "Build core tests" ON)

find_package(wxWidgets 3.2 QUIET COMPONENTS core base media)
if(wxWidgets_FOUND)
    include(${wxWidgets_USE_FILE})
    set(MD_WX_LIBRARIES ${wxWidgets_LIBRARIES})
elseif(MD_FETCH_WXWIDGETS)
    include(FetchContent)
    set(wxBUILD_SHARED OFF CACHE BOOL "" FORCE)
    set(wxBUILD_INSTALL OFF CACHE BOOL "" FORCE)
    set(wxBUILD_SAMPLES OFF CACHE BOOL "" FORCE)
    set(wxBUILD_DEMOS OFF CACHE BOOL "" FORCE)
    set(wxBUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(wxBUILD_BENCHMARKS OFF CACHE BOOL "" FORCE)
    set(wxBUILD_PRECOMP OFF CACHE BOOL "" FORCE)
    set(wxUSE_WEBVIEW OFF CACHE BOOL "" FORCE)
    set(MD_WXWIDGETS_URL "https://github.com/wxWidgets/wxWidgets/releases/download/v3.2.8/wxWidgets-3.2.8.zip")
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/wxWidgets-3.2.8.zip")
        set(MD_WXWIDGETS_URL "${CMAKE_CURRENT_SOURCE_DIR}/third_party/wxWidgets-3.2.8.zip")
    endif()
    FetchContent_Declare(
        wxWidgets
        URL "${MD_WXWIDGETS_URL}"
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(wxWidgets)
    set(MD_WX_LIBRARIES wx::core wx::base wx::media)
else()
    message(FATAL_ERROR "wxWidgets 3.2+ is required. Install it or configure with -DMD_FETCH_WXWIDGETS=ON.")
endif()

set(MD_CORE_SOURCES
    src/AppConfig.cpp
    src/AppLogger.cpp
    src/DownloadManager.cpp
    src/DownloadTask.cpp
    src/EditPlan.cpp
    src/I18n.cpp
    src/JsonValue.cpp
    src/MediaProbe.cpp
    src/NetworkOptions.cpp
    src/ProcessCapture.cpp
    src/ProcessUtils.cpp
    src/ProbeCache.cpp
    src/ProgressParser.cpp
    src/ToolLocator.cpp
    src/VideoProbe.cpp
    src/YtDlpRunner.cpp
)

add_library(md_core STATIC ${MD_CORE_SOURCES})
target_include_directories(md_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(md_core PUBLIC ${MD_WX_LIBRARIES})
target_compile_definitions(md_core PUBLIC UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)

if(MSVC)
    target_compile_options(md_core PUBLIC /W4 /permissive- /utf-8)
endif()

if(WIN32)
    target_link_libraries(md_core PUBLIC kernel32 advapi32)
endif()

add_executable(MediaDownloader WIN32
    src/main.cpp
    src/MainFrame.cpp
    src/ProbeDialog.cpp
    src/TimelinePanel.cpp
    src/UiTheme.cpp
    src/VideoEditorDialog.cpp
    resources/app.rc
)
# 资源脚本内的图标路径按相对于 resources 目录解析
set_source_files_properties(resources/app.rc PROPERTIES COMPILE_FLAGS "/I\"${CMAKE_CURRENT_SOURCE_DIR}/resources\"")
target_link_libraries(MediaDownloader PRIVATE md_core)
if(MSVC)
    target_compile_options(MediaDownloader PRIVATE /W4 /permissive- /utf-8)
endif()

foreach(MD_TOOL yt-dlp.exe ffmpeg.exe ffprobe.exe)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${MD_TOOL}")
        add_custom_command(TARGET MediaDownloader POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/${MD_TOOL}"
                "$<TARGET_FILE_DIR:MediaDownloader>/${MD_TOOL}"
            VERBATIM
        )
    endif()
endforeach()

if(MD_BUILD_TESTS)
    enable_testing()
    add_executable(md_tests
        tests/ProgressParserTests.cpp
        tests/DownloadManagerTests.cpp
        tests/ProbeTests.cpp
        tests/EditPlanTests.cpp
        tests/TestMain.cpp
    )
    target_link_libraries(md_tests PRIVATE md_core)
    if(MSVC)
        target_compile_options(md_tests PRIVATE /W4 /permissive- /utf-8)
    endif()
    add_test(NAME md_core_tests COMMAND md_tests)
endif()

install(TARGETS MediaDownloader RUNTIME DESTINATION .)
foreach(MD_TOOL yt-dlp.exe ffmpeg.exe ffprobe.exe)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${MD_TOOL}")
        install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/${MD_TOOL}" DESTINATION .)
    endif()
endforeach()
install(FILES README.md LICENSE THIRD_PARTY_NOTICES.md DESTINATION .)
install(FILES third_party/TOOL_VERSIONS.md DESTINATION third_party)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/licenses")
    install(DIRECTORY third_party/licenses DESTINATION third_party)
endif()

set(CPACK_GENERATOR ZIP)
set(CPACK_PACKAGE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/dist")
set(CPACK_PACKAGE_NAME "MediaDownloader")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_FILE_NAME "MediaDownloader-v${PROJECT_VERSION}-Windows-x64")
include(CPack)
