# src/smd/kit/foundation/CMakeLists.txt                             -*-CMake-*-
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

add_library(kit.foundation INTERFACE)
target_sources(
    kit.foundation
    INTERFACE
        FILE_SET kit_foundation_headers
            TYPE HEADERS
            BASE_DIRS ${PROJECT_SOURCE_DIR}/src
            FILES
                alternative.hpp
                applicative.hpp
                arena_box.hpp
                constantly.hpp
                fold_left_short.hpp
                foldable.hpp
                functor.hpp
                identity.hpp
                induced_monoid.hpp
                monad.hpp
                monoid.hpp
                parse_error.hpp
                result.hpp
                result_instances.hpp
                segmented_vector.hpp
                source_pos.hpp
                source_span.hpp
                static_vector.hpp
                static_vector_instances.hpp
                trampoline.hpp
                traversable.hpp
                typeclass_base.hpp
)

if(SCHEMEPOC_ENABLE_TESTING)
    find_package(Catch2 REQUIRED)

    add_executable(kit_foundation_test)
    target_sources(
        kit_foundation_test
        PRIVATE
            alternative.test.cpp
            applicative.test.cpp
            arena_box.test.cpp
            constantly.test.cpp
            fold_left_short.test.cpp
            foldable.test.cpp
            functor.test.cpp
            identity.test.cpp
            induced_monoid.test.cpp
            monad.test.cpp
            monoid.test.cpp
            parse_error.test.cpp
            result.test.cpp
            result_instances.test.cpp
            segmented_vector.test.cpp
            source_pos.test.cpp
            source_span.test.cpp
            static_vector.test.cpp
            static_vector_instances.test.cpp
            trampoline.test.cpp
            traversable.test.cpp
            typeclass_base.test.cpp
    )
    target_link_libraries(
        kit_foundation_test
        PRIVATE kit.foundation Catch2::Catch2WithMain
    )

    include(Catch)
    catch_discover_tests(kit_foundation_test)
endif()
