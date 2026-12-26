cmake_minimum_required(VERSION 3.22)

project(AznoraEngine
    VERSION 0.3.0
    DESCRIPTION "Aznora Engine - Deterministic C++20 Open-World & ARPG Core Runtime (Phase 3)"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(AZNORA_BUILD_TESTS "Build C++ unit and integration tests" ON)
option(AZNORA_ENABLE_SANITIZERS "Enable ASan/UBSan on GCC/Clang" OFF)
option(AZNORA_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(AZNORA_BUILD_STUDIO "Build the Qt 6 Studio desktop app when Qt is available" ON)

find_package(Threads REQUIRED)

add_library(aznora_compile_options INTERFACE)
if(MSVC)
    target_compile_options(aznora_compile_options INTERFACE
        /W4 /permissive- /utf-8 /EHsc
        $<$<BOOL:${AZNORA_WARNINGS_AS_ERRORS}>:/WX>
    )
    target_compile_definitions(aznora_compile_options INTERFACE NOMINMAX WIN32_LEAN_AND_MEAN)
else()
    target_compile_options(aznora_compile_options INTERFACE
        -Wall -Wextra -Wpedantic -Wconversion -Wshadow
        $<$<BOOL:${AZNORA_WARNINGS_AS_ERRORS}>:-Werror>
    )
    if(AZNORA_ENABLE_SANITIZERS)
        target_compile_options(aznora_compile_options INTERFACE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(aznora_compile_options INTERFACE -fsanitize=address,undefined)
    endif()
endif()

# ---- engine/core ----
add_library(aznora_core STATIC
    engine/core/src/json.cpp
    engine/core/src/hot_reloader.cpp
    engine/core/src/job_system.cpp
)
target_include_directories(aznora_core PUBLIC engine/core/include)
target_link_libraries(aznora_core PUBLIC aznora_compile_options Threads::Threads)

# ---- engine/ecs ----
add_library(aznora_ecs INTERFACE)
target_include_directories(aznora_ecs INTERFACE engine/ecs/include)
target_link_libraries(aznora_ecs INTERFACE aznora_core)

# ---- engine/world ----
add_library(aznora_world STATIC
    engine/world/src/world_partition.cpp
    engine/world/src/city_runtime.cpp
)
target_include_directories(aznora_world PUBLIC engine/world/include)
target_link_libraries(aznora_world PUBLIC aznora_core aznora_ecs)

# ---- engine/gacha ----
add_library(aznora_gacha STATIC
    engine/gacha/src/banner_engine.cpp
)
target_include_directories(aznora_gacha PUBLIC engine/gacha/include)
target_link_libraries(aznora_gacha PUBLIC aznora_core)

# ---- engine/quest ----
add_library(aznora_quest STATIC
    engine/quest/src/quest_runtime.cpp
)
target_include_directories(aznora_quest PUBLIC engine/quest/include)
target_link_libraries(aznora_quest PUBLIC aznora_core)

# ---- engine/sandbox ----
add_library(aznora_sandbox STATIC
    engine/sandbox/src/faction_law.cpp
)
target_include_directories(aznora_sandbox PUBLIC engine/sandbox/include)
target_link_libraries(aznora_sandbox PUBLIC aznora_core)

# ---- engine/combat ----
add_library(aznora_combat STATIC
    engine/combat/src/combat_engine.cpp
)
target_include_directories(aznora_combat PUBLIC engine/combat/include)
target_link_libraries(aznora_combat PUBLIC aznora_core)

# ---- engine/vehicles ----
add_library(aznora_vehicles STATIC
    engine/vehicles/src/vehicle_sim.cpp
)
target_include_directories(aznora_vehicles PUBLIC engine/vehicles/include)
target_link_libraries(aznora_vehicles PUBLIC aznora_core)

# ---- engine/physics ----
add_library(aznora_physics STATIC
    engine/physics/src/physics_world.cpp
)
target_include_directories(aznora_physics PUBLIC engine/physics/include)
target_link_libraries(aznora_physics PUBLIC aznora_core)

# ---- engine/render ----
add_library(aznora_render STATIC
    engine/render/src/async_hlod_streamer.cpp
    engine/render/src/world_hlod_streamer.cpp
)
target_include_directories(aznora_render PUBLIC engine/render/include)
target_link_libraries(aznora_render PUBLIC aznora_core aznora_world)

# ---- engine/net ----
add_library(aznora_net STATIC
    engine/net/src/interest_manager.cpp
)
target_include_directories(aznora_net PUBLIC engine/net/include)
target_link_libraries(aznora_net PUBLIC aznora_core)

# ---- Headless Runtime CLI ----
add_executable(aznora_runtime
    engine/runtime/main.cpp
)
target_link_libraries(aznora_runtime PRIVATE
    aznora_core
    aznora_ecs
    aznora_world
    aznora_gacha
    aznora_quest
    aznora_sandbox
    aznora_combat
    aznora_vehicles
    aznora_physics
    aznora_render
    aznora_net
)

# ---- Optional Qt 6 Studio desktop app ----
if(AZNORA_BUILD_STUDIO)
    find_package(Qt6 QUIET COMPONENTS Widgets)
    if(Qt6Widgets_FOUND)
        find_package(Python3 QUIET COMPONENTS Interpreter)
        add_executable(aznora_studio
            tools/studio/qt/main.cpp
        )
        target_link_libraries(aznora_studio PRIVATE aznora_compile_options Qt6::Widgets)
        if(Python3_Interpreter_FOUND)
            target_compile_definitions(aznora_studio PRIVATE
                AZNORA_PYTHON_EXECUTABLE="${Python3_EXECUTABLE}"
            )
        else()
            target_compile_definitions(aznora_studio PRIVATE AZNORA_PYTHON_EXECUTABLE="python3")
        endif()
    else()
        message(STATUS "Qt 6 Widgets not found; skipping optional aznora_studio target")
    endif()
endif()

# ---- Phase 6 QA Bots ----
add_executable(aznora_qa
    engine/qa/src/qa_main.cpp
)
target_link_libraries(aznora_qa PRIVATE
    aznora_core
    aznora_world
    aznora_quest
)

# Install rules for building standalone distributables on user PCs
include(GNUInstallDirs)
install(TARGETS aznora_runtime RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY samples/horizon_slice DESTINATION ${CMAKE_INSTALL_DATADIR}/aznora/samples)
install(DIRECTORY schemas DESTINATION ${CMAKE_INSTALL_DATADIR}/aznora)

set(CPACK_PACKAGE_NAME "AznoraEngine")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_VENDOR "Aznora Open Source")
set(CPACK_GENERATOR "ZIP")
include(CPack)

# ---- Tests ----
if(AZNORA_BUILD_TESTS)
    enable_testing()
    add_executable(aznora_cpp_tests
        tests/cpp/test_main.cpp
    )
    target_link_libraries(aznora_cpp_tests PRIVATE
        aznora_core
        aznora_ecs
        aznora_world
        aznora_gacha
        aznora_quest
        aznora_sandbox
        aznora_combat
        aznora_vehicles
        aznora_physics
        aznora_render
        aznora_net
    )
    target_compile_definitions(aznora_cpp_tests PRIVATE
        AZNORA_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    )
    add_test(NAME aznora_cpp_tests COMMAND aznora_cpp_tests)
    add_test(NAME aznora_qa_quest_soak
        COMMAND aznora_qa quest-soak "${CMAKE_SOURCE_DIR}/samples/horizon_slice" 100)
    add_test(NAME aznora_qa_traffic_stress
        COMMAND aznora_qa traffic-stress "${CMAKE_SOURCE_DIR}/samples/horizon_slice" 10000 60)
    add_test(NAME aznora_qa_economy_sim
        COMMAND aznora_qa economy-sim "${CMAKE_SOURCE_DIR}/samples/horizon_slice" 30 25000)
endif()
