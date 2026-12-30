cmake_minimum_required(VERSION 3.10)

project(I2sFaultlineLv2 VERSION 0.1.0 LANGUAGES CXX)

set(LIB_INSTALL_DIR ${CMAKE_INSTALL_PREFIX}/lib CACHE PATH "The library install dir (default: lib)")

if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
	set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

# Please don't add -ffast-math: it removes the check that keeps NaN out of the filters.
add_compile_options(-Wall -Wextra -Wpedantic -Wshadow -Wconversion)

# Saved pedalboards refer to this ID, so it can't change after a release.
set(PLUGIN_ID https://github.com/sastraxi/i2s-faultline-lv2)

add_library(i2s_faultline MODULE src/i2s_faultline_lv2.cpp src/i2s_faultline.h src/flush_denormals.h)
target_compile_definitions(i2s_faultline PRIVATE PLUGIN_URI="${PLUGIN_ID}")
target_include_directories(i2s_faultline SYSTEM PRIVATE deps/lv2/include)
set_target_properties(i2s_faultline PROPERTIES PREFIX "")

# create i2s_faultline.lv2
add_custom_target(copy_binaries ALL
	${CMAKE_COMMAND} -E copy "$<TARGET_FILE:i2s_faultline>" ${CMAKE_BINARY_DIR}/i2s_faultline.lv2/
	DEPENDS i2s_faultline
)

file(COPY resources/modgui DESTINATION ${CMAKE_BINARY_DIR}/i2s_faultline.lv2)

foreach (ttl manifest modgui presets i2s_faultline)
	configure_file(resources/${ttl}.ttl.in ${CMAKE_BINARY_DIR}/i2s_faultline.lv2/${ttl}.ttl @ONLY)
endforeach()

install(DIRECTORY ${CMAKE_BINARY_DIR}/i2s_faultline.lv2 DESTINATION ${LIB_INSTALL_DIR}/lv2)

include(CTest)

if (BUILD_TESTING)
	add_executable(i2s_faultline_test tests/i2s_faultline_test.cpp)
	target_include_directories(i2s_faultline_test PRIVATE src)
	target_include_directories(i2s_faultline_test SYSTEM PRIVATE deps/lv2/include)
	target_link_libraries(i2s_faultline_test PRIVATE ${CMAKE_DL_LIBS})
	add_test(NAME i2s_faultline COMMAND i2s_faultline_test $<TARGET_FILE:i2s_faultline>)

	add_executable(bench tests/bench.cpp)
	target_include_directories(bench PRIVATE src)
endif()
