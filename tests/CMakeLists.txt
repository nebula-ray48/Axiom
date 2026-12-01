include(FetchContent)
FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG v1.14.0
)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

file(GLOB_RECURSE AXIOM_TEST_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/unit/*.cpp
)

if(AXIOM_ENABLE_PRIVATE_CORE AND EXISTS "${CMAKE_SOURCE_DIR}/compiler/private/tests")
    file(GLOB_RECURSE AXIOM_PRIVATE_TEST_SOURCES CONFIGURE_DEPENDS
        ${CMAKE_SOURCE_DIR}/compiler/private/tests/*.cpp
    )
    list(APPEND AXIOM_TEST_SOURCES ${AXIOM_PRIVATE_TEST_SOURCES})
endif()

add_executable(axiom-test
    main.cpp
    ${AXIOM_TEST_SOURCES}
)

target_link_libraries(axiom-test PRIVATE
    axiom-core
    axiom-lsp-core
    GTest::gtest
)

set_axiom_warnings(axiom-test)

include(GoogleTest)
gtest_discover_tests(axiom-test
    DISCOVERY_MODE PRE_TEST
)