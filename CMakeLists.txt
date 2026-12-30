cmake_minimum_required(VERSION 3.10)

project(StaleSignLv2 VERSION 0.1.0 LANGUAGES CXX)

set(LIB_INSTALL_DIR ${CMAKE_INSTALL_PREFIX}/lib CACHE PATH "The library install dir (default: lib)")

if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
	set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

# Never add -ffast-math: it removes the check that keeps NaN out of the filters.
add_compile_options(-Wall -Wextra -Wpedantic -Wshadow -Wconversion)

# Saved pedalboards refer to this ID: never change it after a release.
set(PLUGIN_ID https://github.com/TreeFallSound/stale-sign-lv2)

add_library(stale_sign MODULE src/stale_sign_lv2.cpp src/stale_sign.h src/flush_denormals.h)
target_compile_definitions(stale_sign PRIVATE PLUGIN_URI="${PLUGIN_ID}")
target_include_directories(stale_sign SYSTEM PRIVATE deps/lv2/include)
set_target_properties(stale_sign PROPERTIES PREFIX "")

# create stale_sign.lv2
add_custom_target(copy_binaries ALL
	${CMAKE_COMMAND} -E copy "$<TARGET_FILE:stale_sign>" ${CMAKE_BINARY_DIR}/stale_sign.lv2/
	DEPENDS stale_sign
)

file(COPY resources/modgui DESTINATION ${CMAKE_BINARY_DIR}/stale_sign.lv2)

foreach (ttl manifest modgui presets stale_sign)
	configure_file(resources/${ttl}.ttl.in ${CMAKE_BINARY_DIR}/stale_sign.lv2/${ttl}.ttl @ONLY)
endforeach()

install(DIRECTORY ${CMAKE_BINARY_DIR}/stale_sign.lv2 DESTINATION ${LIB_INSTALL_DIR}/lv2)

include(CTest)

if (BUILD_TESTING)
	add_executable(stale_sign_test tests/stale_sign_test.cpp)
	target_include_directories(stale_sign_test PRIVATE src)
	target_include_directories(stale_sign_test SYSTEM PRIVATE deps/lv2/include)
	target_link_libraries(stale_sign_test PRIVATE ${CMAKE_DL_LIBS})
	add_test(NAME stale_sign COMMAND stale_sign_test $<TARGET_FILE:stale_sign>)

	add_executable(bench tests/bench.cpp)
	target_include_directories(bench PRIVATE src)
endif()
