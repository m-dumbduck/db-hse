option(TEST_SOLUTION "Build solution" OFF)

function(declare_task)
    set(HW_DIR ${CMAKE_CURRENT_SOURCE_DIR})

    file(GLOB_RECURSE DB_SOURCES ${HW_DIR}/db/*.cpp)
    file(GLOB_RECURSE DB_HEADERS ${HW_DIR}/db/*.h ${HW_DIR}/db/*.hpp)

    get_filename_component(HW_NAME ${HW_DIR} NAME)

    set(HW_DB db_${HW_NAME})
    set(HW_TESTS test_${HW_NAME})

    if (DB_SOURCES)
        add_library(${HW_DB} STATIC ${DB_SOURCES} ${DB_HEADERS})
        target_include_directories(${HW_DB} PUBLIC ${HW_DIR})
    else()
        add_library(${HW_DB} INTERFACE ${DB_HEADERS})
        target_include_directories(${HW_DB} INTERFACE ${HW_DIR})
    endif()

    file(GLOB_RECURSE TEST_SOURCES ${HW_DIR}/tests/*.cpp)
    
    add_executable(${HW_TESTS} ${TEST_SOURCES} ${CMAKE_SOURCE_DIR}/contrib/gmock_main.cc)
    target_link_libraries(${HW_TESTS} gmock ${HW_DB})
    target_include_directories(${HW_TESTS} PUBLIC ${HW_DIR})

    if (BUILD_BENCHMARKS)
        file(GLOB_RECURSE BENCHMARK_SOURCES ${HW_DIR}/benchmarks/*.cpp)

        if (BENCHMARK_SOURCES)
            list(LENGTH BENCHMARK_SOURCES BENCHMARK_SOURCE_COUNT)
            if (BENCHMARK_SOURCE_COUNT EQUAL 1)
                string(REGEX REPLACE "_bench$" "" BENCHMARK_PREFIX ${HW_NAME})
                set(HW_BENCHMARK ${BENCHMARK_PREFIX}_benchmark)
                add_executable(${HW_BENCHMARK} ${BENCHMARK_SOURCES})
                target_link_libraries(
                    ${HW_BENCHMARK}
                    benchmark::benchmark
                    absl::flags
                    absl::flags_parse
                    ${HW_DB}
                )
                target_include_directories(${HW_BENCHMARK} PUBLIC ${HW_DIR})
            else()
                foreach(BENCHMARK_SOURCE ${BENCHMARK_SOURCES})
                    get_filename_component(BENCHMARK_NAME ${BENCHMARK_SOURCE} NAME_WE)
                    set(HW_BENCHMARK ${HW_NAME}_${BENCHMARK_NAME})
                    add_executable(${HW_BENCHMARK} ${BENCHMARK_SOURCE})
                    target_link_libraries(
                        ${HW_BENCHMARK}
                        benchmark::benchmark
                        absl::flags
                        absl::flags_parse
                        ${HW_DB}
                    )
                    target_include_directories(${HW_BENCHMARK} PUBLIC ${HW_DIR})
                endforeach()
            endif()
        endif()
    endif()

    if (TEST_SOLUTION)
        add_custom_target(
                run_${HW_TESTS}
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                DEPENDS ${HW_TESTS}
                COMMAND ${CMAKE_BINARY_DIR}/${HW_TESTS})

        add_dependencies(test-all run_${HW_TESTS})
    endif()
endfunction()

add_custom_target(test-all)
