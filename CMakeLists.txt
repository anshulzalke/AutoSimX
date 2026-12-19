cmake_minimum_required(VERSION 3.20)

project(AutoSimX
    VERSION 1.0.0
    DESCRIPTION "Software-only 2D Autonomous Vehicle Simulator"
    LANGUAGES CXX
)

option(AUTOSIMX_BUILD_BENCHMARKS "Build AutoSimX performance benchmarks" ON)
option(AUTOSIMX_BUILD_QT_UI "Build optional Qt6 Desktop GUI" ON)
option(AUTOSIMX_BUILD_BACKEND "Build C++20 REST and WebSocket backend server" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Threads REQUIRED)

# Strict warning flags applied to project targets
add_library(autosimx_warnings INTERFACE)
target_compile_options(autosimx_warnings INTERFACE
    -Wall
    -Wextra
    -Wpedantic
)

find_package(nlohmann_json CONFIG REQUIRED)

# ------------------------------------------------------------------------------
# Core simulation library (strictly zero Qt dependency)
# ------------------------------------------------------------------------------
add_library(autosimx_core STATIC
    src/core/SimulationEngine.cpp
    src/core/MultithreadedRunner.cpp
    src/physics/KinematicBicycleModel.cpp
    src/world/RoadGraph.cpp
    src/world/TrafficLight.cpp
    src/planning/AStarPlanner.cpp
    src/planning/DijkstraPlanner.cpp
    src/planning/DWAPlanner.cpp
    src/control/PurePursuitController.cpp
    src/control/PIDController.cpp
    src/perception/VirtualSensor.cpp
    src/safety/CollisionDetector.cpp
    src/traffic/TrafficVehicle.cpp
    src/scenario/ScenarioLoader.cpp
    src/analytics/MetricsCollector.cpp
    src/analytics/AIStateExporter.cpp
    src/coordination/V2VCoordinator.cpp
)

target_include_directories(autosimx_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(autosimx_core
    PUBLIC
        nlohmann_json::nlohmann_json
        Threads::Threads
    PRIVATE
        autosimx_warnings
)

# Copy scenario JSON assets alongside the build directory
file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/assets/scenarios
     DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/assets)

# ------------------------------------------------------------------------------
# Standalone Headless CLI Simulation Runner (strictly zero Qt dependency)
# ------------------------------------------------------------------------------
add_executable(autosimx_runner
    src/runner_main.cpp
)

target_link_libraries(autosimx_runner
    PRIVATE
        autosimx_core
        autosimx_warnings
)

# ------------------------------------------------------------------------------
# Qt6 Desktop GUI executable (optional, enabled by default)
# ------------------------------------------------------------------------------
if(AUTOSIMX_BUILD_QT_UI)
    find_package(Qt6 REQUIRED COMPONENTS Widgets OpenGL OpenGLWidgets)

    set(CMAKE_AUTOMOC ON)

    add_executable(AutoSimX
        src/main.cpp
        src/ui/MainWindow.h
        src/ui/MainWindow.cpp
        src/ui/SimulationView.h
        src/ui/SimulationView.cpp
        src/ui/Simulation3DView.h
        src/ui/Simulation3DView.cpp
        src/ui/ControlPanel.h
        src/ui/ControlPanel.cpp
        src/ui/ScenarioPanel.h
        src/ui/ScenarioPanel.cpp
        src/ui/TelemetryPanel.h
        src/ui/TelemetryPanel.cpp
        src/ui/AnalyticsPanel.h
        src/ui/AnalyticsPanel.cpp
        src/ui/EventLogPanel.h
        src/ui/EventLogPanel.cpp
    )

    target_link_libraries(AutoSimX
        PRIVATE
            autosimx_core
            Qt6::Widgets
            Qt6::OpenGL
            Qt6::OpenGLWidgets
            autosimx_warnings
    )
endif()

# ------------------------------------------------------------------------------
# Unit & integration tests (GoogleTest)
# ------------------------------------------------------------------------------
include(CTest)
if(BUILD_TESTING)
    find_package(GTest CONFIG REQUIRED)
    include(GoogleTest)

    function(autosimx_add_test target_name source_file)
        add_executable(${target_name} ${source_file})
        target_link_libraries(${target_name}
            PRIVATE
                autosimx_core
                GTest::gtest_main
                autosimx_warnings
        )
        gtest_discover_tests(${target_name}
            DISCOVERY_TIMEOUT 20
        )
    endfunction()

    autosimx_add_test(test_simulation_engine tests/test_simulation_engine.cpp)
    autosimx_add_test(test_bicycle_model tests/test_bicycle_model.cpp)
    autosimx_add_test(test_astar_planner tests/test_astar_planner.cpp)
    autosimx_add_test(test_controllers tests/test_controllers.cpp)
    autosimx_add_test(test_autonomous_integration tests/test_autonomous_integration.cpp)
    autosimx_add_test(test_virtual_sensor tests/test_virtual_sensor.cpp)
    autosimx_add_test(test_collision_detector tests/test_collision_detector.cpp)
    autosimx_add_test(test_dwa_planner tests/test_dwa_planner.cpp)
    autosimx_add_test(test_safety_integration tests/test_safety_integration.cpp)
    autosimx_add_test(test_traffic_light tests/test_traffic_light.cpp)
    autosimx_add_test(test_traffic_vehicle tests/test_traffic_vehicle.cpp)
    autosimx_add_test(test_scenario_loader tests/test_scenario_loader.cpp)
    autosimx_add_test(test_traffic_integration tests/test_traffic_integration.cpp)
    autosimx_add_test(test_metrics_collector tests/test_metrics_collector.cpp)
    autosimx_add_test(test_multi_vehicle_monitor tests/test_multi_vehicle_monitor.cpp)
    autosimx_add_test(test_ai_exporter tests/test_ai_exporter.cpp)
    autosimx_add_test(test_v2v_coordinator tests/test_v2v_coordinator.cpp)
    autosimx_add_test(test_path_following tests/test_path_following.cpp)
    autosimx_add_test(test_dijkstra_and_env tests/test_dijkstra_and_env.cpp)
endif()

# ------------------------------------------------------------------------------
# Performance Benchmarks
# ------------------------------------------------------------------------------
if(AUTOSIMX_BUILD_BENCHMARKS)
    add_executable(autosimx_benchmarks
        benchmarks/autosimx_benchmarks.cpp
    )
    target_link_libraries(autosimx_benchmarks
        PRIVATE
            autosimx_core
            autosimx_warnings
    )
endif()

# ------------------------------------------------------------------------------
# C++20 REST + WebSocket Backend API Server (zero Qt dependency)
# ------------------------------------------------------------------------------
if(AUTOSIMX_BUILD_BACKEND)
    add_executable(autosimx_backend
        backend/src/main.cpp
    )
    target_include_directories(autosimx_backend
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/backend/include
    )
    target_link_libraries(autosimx_backend
        PRIVATE
            autosimx_core
            autosimx_warnings
    )
endif()
