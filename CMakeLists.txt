cmake_minimum_required(VERSION 3.16)

project(prediction LANGUAGES CXX)

add_library(prediction_headers INTERFACE)
target_include_directories(prediction_headers
	INTERFACE
		include
)
target_compile_features(prediction_headers INTERFACE cxx_std_17)

include(CTest)

if(BUILD_TESTING)
	add_executable(prediction_contract_tests
		tests/test_contracts.cpp
	)

	target_link_libraries(prediction_contract_tests
		PRIVATE
			prediction_headers
	)

	add_test(
		NAME prediction_contract_tests
		COMMAND prediction_contract_tests
	)
endif()
