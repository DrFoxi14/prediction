cmake_minimum_required(VERSION 3.16)

project(prediction LANGUAGES CXX)

add_library(prediction_core
	src/rhythm.cpp
	src/candidate_generator.cpp
	src/engine.cpp
)

add_library(prediction::core ALIAS prediction_core)

target_include_directories(prediction_core
	PUBLIC
		\${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_features(prediction_core PUBLIC cxx_std_17)
set_target_properties(prediction_core PROPERTIES CXX_EXTENSIONS OFF)

include(CTest)

if(BUILD_TESTING)
	add_executable(prediction_contract_tests
		tests/test_contracts.cpp
	)
	target_link_libraries(prediction_contract_tests
		PRIVATE
			prediction::core
	)
	add_test(
		NAME prediction_contract_tests
		COMMAND prediction_contract_tests
	)

	add_executable(prediction_engine_tests
		tests/test_engine.cpp
	)
	target_link_libraries(prediction_engine_tests
		PRIVATE
			prediction::core
	)
	add_test(
		NAME prediction_engine_tests
		COMMAND prediction_engine_tests
	)
endif()

option(PREDICTION_BUILD_BENCHMARKS
	"Build optional external symbolic-music benchmark tools"
	OFF
)

if(PREDICTION_BUILD_BENCHMARKS)
	add_executable(jsmel_benchmark
		benchmarks/jsmel_benchmark.cpp
	)
	target_link_libraries(jsmel_benchmark
		PRIVATE
			prediction::core
	)
	target_compile_features(jsmel_benchmark PRIVATE cxx_std_17)
	set_target_properties(jsmel_benchmark PROPERTIES CXX_EXTENSIONS OFF)
endif()
