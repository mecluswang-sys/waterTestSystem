cmake_minimum_required(VERSION 3.15)
project(WaterTestSystem VERSION 0.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Qt配置
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# 设置输出目录
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

# 查找Qt6
find_package(Qt6 COMPONENTS Core Widgets Svg Sql REQUIRED)

# 查找Snap7库
find_package(snap7 CONFIG)
set(SNAP7_AVAILABLE FALSE)
if(snap7_FOUND)
    message(STATUS "Found Snap7 via vcpkg")
    set(SNAP7_LIBRARY snap7::snap7)
    set(SNAP7_AVAILABLE TRUE)
else()
    # 手动安装的Snap7
    message(STATUS "Snap7 not found via vcpkg, trying manual installation...")
    set(SNAP7_ROOT "C:/snap7" CACHE PATH "Snap7 installation directory")
    find_path(SNAP7_INCLUDE_DIR snap7.h HINTS ${SNAP7_ROOT}/include)
    find_library(SNAP7_LIBRARY NAMES snap7 HINTS ${SNAP7_ROOT}/lib)
    
    if(SNAP7_INCLUDE_DIR AND SNAP7_LIBRARY)
        message(STATUS "Found Snap7: ${SNAP7_LIBRARY}")
        set(SNAP7_AVAILABLE TRUE)
    else()
        message(WARNING "Snap7 not found. Please install via vcpkg or manually.")
    endif()
endif()

# 如果是手动安装的Snap7，添加include目录
if(SNAP7_INCLUDE_DIR)
    include_directories(${SNAP7_INCLUDE_DIR})
endif()

# 包含目录
include_directories(
    ${PROJECT_SOURCE_DIR}/include
)

# 源文件
set(SOURCES
    src/main.cpp
    src/ConfigManager.cpp
    src/DatabaseManager.cpp
    src/TestRunStore.cpp
    include/TestRunStore.h
    resources/styles.qrc
    src/gui/PipelineOverview.cpp
    src/gui/OverviewWorker.cpp
    include/gui/OverviewWorker.h
    include/gui/PipelineOverview.h
)

# Snap7可用时使用真实PLC实现，否则回退到stub实现
if(SNAP7_AVAILABLE)
    list(APPEND SOURCES src/S7PLCClient.cpp)
else()
    list(APPEND SOURCES src/S7PLCClient_stub.cpp)
endif()

# 头文件
set(HEADERS
    include/S7PLCClient.h
    include/ConfigManager.h
    include/DatabaseManager.h
    include/DeviceTypes.h
    include/OverviewData.h
)

# 创建可执行文件
add_executable(${PROJECT_NAME} ${SOURCES} ${HEADERS})
target_compile_definitions(${PROJECT_NAME} PRIVATE WATERTEST_VERSION="V${PROJECT_VERSION}")

include(CTest)
if(BUILD_TESTING)
    add_executable(test_overview tests/test_overview_contract.cpp)
    set_target_properties(test_overview PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    add_test(NAME overview_contract COMMAND test_overview)

    add_executable(test_database tests/test_database.cpp src/DatabaseManager.cpp src/TestRunStore.cpp)
    target_sources(test_database PRIVATE include/TestRunStore.h)
    set_target_properties(test_database PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_link_libraries(test_database PRIVATE Qt6::Core Qt6::Sql)
    add_test(NAME database_test_runs COMMAND test_database)

    add_executable(test_overview_ui tests/test_overview_ui.cpp src/gui/PipelineOverview.cpp
        src/gui/OverviewWorker.cpp include/gui/OverviewWorker.h include/gui/PipelineOverview.h
        src/S7PLCClient_stub.cpp src/ConfigManager.cpp
        src/DatabaseManager.cpp src/TestRunStore.cpp include/TestRunStore.h resources/styles.qrc)
    target_link_libraries(test_overview_ui PRIVATE Qt6::Core Qt6::Widgets Qt6::Svg Qt6::Sql)
    target_compile_definitions(test_overview_ui PRIVATE WATERTEST_OVERVIEW_TEST)
    if(MSVC)
        target_compile_options(test_overview_ui PRIVATE /utf-8)
    endif()
    add_test(NAME overview_ui COMMAND test_overview_ui)
    set_tests_properties(overview_ui PROPERTIES TIMEOUT 20)
    if(WIN32 AND EXISTS "${CMAKE_SOURCE_DIR}/build/vcpkg_installed/x64-windows/debug/bin")
        set_tests_properties(database_test_runs overview_ui PROPERTIES ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${CMAKE_SOURCE_DIR}/build/vcpkg_installed/x64-windows/debug/bin;PATH=path_list_prepend:${CMAKE_SOURCE_DIR}/build/vcpkg_installed/x64-windows/bin")
        set_tests_properties(database_test_runs overview_ui PROPERTIES ENVIRONMENT
            "QT_PLUGIN_PATH=${CMAKE_SOURCE_DIR}/build/vcpkg_installed/x64-windows/debug/Qt6/plugins")
    endif()
endif()

# 真实Snap7实现需要启用头文件分支
if(SNAP7_AVAILABLE)
    target_compile_definitions(${PROJECT_NAME} PRIVATE SNAP7_FOUND)
endif()

# 设置源文件编码为UTF-8
if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE /utf-8)
endif()

# 链接Qt库
target_link_libraries(${PROJECT_NAME} PRIVATE 
    Qt6::Core
    Qt6::Widgets
    Qt6::Svg
    Qt6::Sql
)

# 链接Snap7库
if(snap7_FOUND)
    target_link_libraries(${PROJECT_NAME} PRIVATE snap7::snap7)
elseif(SNAP7_LIBRARY)
    target_link_libraries(${PROJECT_NAME} PRIVATE ${SNAP7_LIBRARY})
else()
    message(WARNING "Snap7 library not found, linking may fail!")
endif()

# Windows特定设置
if(WIN32)
    # GUI应用程序（不显示控制台）
    set_target_properties(${PROJECT_NAME} PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

# 安装规则
install(TARGETS ${PROJECT_NAME} DESTINATION bin)
install(FILES ${CMAKE_SOURCE_DIR}/gpl.txt ${CMAKE_SOURCE_DIR}/lgpl.txt DESTINATION bin)
install(DIRECTORY config/ DESTINATION bin/config)

# 打印配置信息
message(STATUS "Project: ${PROJECT_NAME}")
message(STATUS "C++ Standard: ${CMAKE_CXX_STANDARD}")
message(STATUS "Build Type: ${CMAKE_BUILD_TYPE}")
