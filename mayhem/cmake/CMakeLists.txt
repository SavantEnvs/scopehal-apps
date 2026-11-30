# Fuzz build of libscopehal + libscopeprotocols (the `lib` submodule) and the mayhem/ harnesses.
# Mirrors the dependency setup of the top-level CMakeLists.txt, minus the GUI (ngscopeclient, imgui,
# file dialogs, docs) — none of which the harnesses link. Upstream's -Werror/-mtune=native warning set
# is intentionally not applied (clang + sanitizers; reproducible codegen).
cmake_minimum_required(VERSION 3.20)
project(scopehal_fuzz CXX C)

set(SCOPEHAL_SRC "" CACHE PATH "checkout of ngscopeclient/scopehal (the lib submodule)")
set(SCOPEHAL_PACKAGE_VERSION "fuzz")
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_DISABLE_PRECOMPILE_HEADERS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
add_compile_definitions(VK_ENABLE_BETA_EXTENSIONS=1)
find_package(Git)

find_package(PkgConfig MODULE REQUIRED)
find_package(ZLIB REQUIRED)
find_package(yaml-cpp REQUIRED)
pkg_check_modules(SIGCXX REQUIRED IMPORTED_TARGET sigc++-3.0)
find_package(Threads MODULE REQUIRED)
find_package(OpenMP MODULE REQUIRED)
find_package(glfw3 3.2 REQUIRED)
find_package(SPIRV-Tools-opt REQUIRED)
find_package(glslang REQUIRED)
find_package(VulkanHeaders REQUIRED)
find_package(VulkanLoader QUIET)
if(NOT VulkanLoader_FOUND)
	find_library(VulkanLoader_LIB libvulkan.so REQUIRED)
	add_library(Vulkan::Loader SHARED IMPORTED)
	set_property(TARGET Vulkan::Loader PROPERTY IMPORTED_LOCATION ${VulkanLoader_LIB})
endif()
find_program(Vulkan_GLSLC_EXECUTABLE glslc REQUIRED)
get_target_property(glslang_INCLUDE_DIR glslang::glslang INTERFACE_INCLUDE_DIRECTORIES)
include(GNUInstallDirs)

add_subdirectory("${SCOPEHAL_SRC}/scopehal" scopehal)
add_subdirectory("${SCOPEHAL_SRC}/scopeprotocols" scopeprotocols)
add_subdirectory("${SCOPEHAL_SRC}/xptools" xptools)
add_subdirectory("${SCOPEHAL_SRC}/log" log)

# UBSan `alignment` is relaxed for this ONE file: TRCImportFilter::OnFileNameChanged() reads the LeCroy
# WAVEDESC fields with reinterpret_cast<float*/double*> into a uint8_t stack buffer (offsets 156..180),
# so every well-formed .trc file is a misaligned load on its first field and the target could never
# fuzz past the header. ASan and every other UBSan check stay on and halting.
set_source_files_properties("${SCOPEHAL_SRC}/scopeprotocols/TRCImportFilter.cpp"
	TARGET_DIRECTORY scopeprotocols PROPERTIES COMPILE_OPTIONS "-fno-sanitize=alignment")

# Functional oracle (mayhem/test.sh runs it): known inputs -> asserted parse results.
add_executable(scopehal_oracle ${CMAKE_CURRENT_SOURCE_DIR}/../test/oracle.cpp)
target_link_libraries(scopehal_oracle scopeprotocols scopehal)

option(FUZZ_HARNESSES "build the fuzz harnesses" ON)
if(NOT FUZZ_HARNESSES)
	return()
endif()

# Harnesses: one libFuzzer binary + one run-once standalone reproducer per target.
set(FUZZ_ENGINE "-fsanitize=fuzzer" CACHE STRING "libFuzzer link flag")
set(STANDALONE_MAIN_OBJ "" CACHE FILEPATH "C object of the standalone run-once driver")
set(HARNESS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../harnesses")
set(LSAN_OFF_OBJ "" CACHE FILEPATH "object of mayhem/lsan_off.cc (LeakSanitizer off)")

function(add_fuzz_target name ext)
	foreach(kind fuzz standalone)
		if(kind STREQUAL "fuzz")
			set(exe ${name})
		else()
			set(exe ${name}-standalone)
		endif()
		add_executable(${exe} ${HARNESS_DIR}/fuzz_import.cpp ${LSAN_OFF_OBJ})
		target_compile_definitions(${exe} PRIVATE FUZZ_EXT="${ext}" ${ARGN})
		target_link_libraries(${exe} scopeprotocols scopehal)
		if(kind STREQUAL "fuzz")
			target_link_options(${exe} PRIVATE ${FUZZ_ENGINE})
		else()
			target_sources(${exe} PRIVATE ${STANDALONE_MAIN_OBJ})
		endif()
	endforeach()
endfunction()

add_fuzz_target(fuzz_csv_import       .csv  FUZZ_FILTER=CSVImportFilter)
add_fuzz_target(fuzz_vcd_import       .vcd  FUZZ_FILTER=VCDImportFilter)
add_fuzz_target(fuzz_pcapng_import    .pcapng FUZZ_FILTER=PcapngImportFilter)
add_fuzz_target(fuzz_trc_import       .trc  FUZZ_FILTER=TRCImportFilter)
add_fuzz_target(fuzz_wfm_import       .wfm  FUZZ_FILTER=WFMImportFilter)
add_fuzz_target(fuzz_bin_import       .bin  FUZZ_FILTER=BINImportFilter)
add_fuzz_target(fuzz_wav_import       .wav  FUZZ_FILTER=WAVImportFilter)
add_fuzz_target(fuzz_touchstone_import .s2p FUZZ_FILTER=TouchstoneImportFilter)
add_fuzz_target(fuzz_candump_import   .log  FUZZ_FILTER=CandumpImportFilter)
add_fuzz_target(fuzz_complex_import   .complex FUZZ_FILTER=ComplexImportFilter)
add_fuzz_target(fuzz_touchstone_parser .s2p FUZZ_TOUCHSTONE_PARSER=1)
add_fuzz_target(fuzz_ibis_parser      .ibs  FUZZ_IBIS=1)
add_fuzz_target(fuzz_eyemask          .yml  FUZZ_EYEMASK=1)
