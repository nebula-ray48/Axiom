# -------------------------------------------------------------
# Axiom Benchmark & Differential Verification CLI (axbench)
# -------------------------------------------------------------
add_library(axbench-core STATIC
    include/axbench/types.h
    include/axbench/runner.h
    include/axbench/stats.h
    include/axbench/baseline.h
    include/axbench/reporter.h
    src/runner.cpp
    src/stats.cpp
    src/baseline.cpp
    src/reporter.cpp
)

target_include_directories(axbench-core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

set_axiom_warnings(axbench-core)

add_executable(axbench
    src/main.cpp
)

target_link_libraries(axbench PRIVATE
    axbench-core
)

set_axiom_warnings(axbench)
