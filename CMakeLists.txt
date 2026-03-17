cmake_minimum_required(VERSION 3.14)
project(WorkflowEnginePlugin LANGUAGES CXX)

if(DEFINED ENV{LOGOS_MODULE_BUILDER_ROOT})
    include($ENV{LOGOS_MODULE_BUILDER_ROOT}/cmake/LogosModule.cmake)
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/LogosModule.cmake")
    include(cmake/LogosModule.cmake)
else()
    message(FATAL_ERROR "LogosModule.cmake not found")
endif()

# QJSEngine lives in Qt6::Qml — find it before logos_module()
find_package(Qt6 COMPONENTS Qml QUIET)

logos_module(
    NAME workflow_engine
    SOURCES
        src/workflow_engine_interface.h
        src/workflow_engine_plugin.h
        src/workflow_engine_plugin.cpp
        src/dag_executor.h
        src/dag_executor.cpp
        src/workflow_graph.h
        src/workflow_graph.cpp
        src/expression_evaluator.h
        src/expression_evaluator.cpp
        src/handlers/control_flow_handler.h
        src/handlers/control_flow_handler.cpp
        src/handlers/transform_handler.h
        src/handlers/transform_handler.cpp
    LINK_LIBRARIES
        Qt6::Qml
)
