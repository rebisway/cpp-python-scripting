cmake_minimum_required(VERSION 3.26)
project(cpp_python_scripting CXX)

if(WIN32 AND NOT MSVC)
	message(FATAL_ERROR "On Windows this example supports MSVC only")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(pyhost STATIC src/pyhost.cpp)
target_include_directories(pyhost PUBLIC src)
target_compile_features(pyhost PUBLIC cxx_std_17)

if(WIN32)
	# only used to build: the executable looks for Python when it runs
	find_package(Python3 3.12 REQUIRED COMPONENTS Development.SABIModule)
	target_compile_options(pyhost PUBLIC /utf-8 /W3)
	target_link_libraries(pyhost PRIVATE Python3::SABIModule)
	target_link_libraries(pyhost PUBLIC delayimp advapi32)
	target_link_options(pyhost PUBLIC /DELAYLOAD:python3.dll)
else()
	# linked to the Python of this system: linux/build.sh then makes the program accept the other versions
	find_package(Python3 3.12 REQUIRED COMPONENTS Interpreter Development.Embed)
	find_package(Threads REQUIRED)
	target_link_libraries(pyhost PUBLIC Python3::Python Threads::Threads ${CMAKE_DL_LIBS})
endif()

add_executable(example src/main.cpp src/logger.cpp)
target_link_libraries(example PRIVATE pyhost)
add_custom_command(TARGET example POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/scripts $<TARGET_FILE_DIR:example>/scripts)
