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

# Universal module: the impl class IS the API. The *Plugin / *Interface glue
# is generated from src/workflow_engine_impl.h into generated_code/ by the
# Nix preConfigure and compiled in automatically.
logos_module(
    NAME workflow_engine
    SOURCES
        src/workflow_engine_impl.h
        src/workflow_engine_impl.cpp
        src/module_invoker.h
        src/module_invoker_lp.h
        src/module_invoker_lp.cpp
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
    INCLUDE_DIRS
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    LINK_LIBRARIES
        Qt6::Qml
)
