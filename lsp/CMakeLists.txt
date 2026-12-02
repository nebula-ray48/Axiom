# -------------------------------------------------------------
# Axiom Language Server Protocol (LSP) Core & Binary
# -------------------------------------------------------------
add_library(axiom-lsp-core STATIC
    src/json.cpp
    src/transport.cpp
    src/language_service.cpp
    src/server.cpp
)

target_include_directories(axiom-lsp-core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(axiom-lsp-core PUBLIC
    axiom-core
)

set_axiom_warnings(axiom-lsp-core)

add_executable(axiom-lsp
    src/main.cpp
)

target_link_libraries(axiom-lsp PRIVATE
    axiom-lsp-core
)

set_axiom_warnings(axiom-lsp)
