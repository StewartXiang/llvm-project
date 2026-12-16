cmake_minimum_required(VERSION 3.20)
project(PTOFrontend VERSION 0.4.0 LANGUAGES CXX)
include(CTest)
find_program(LLVM_CONFIG NAMES llvm-config-18 llvm-config REQUIRED)
execute_process(COMMAND ${LLVM_CONFIG} --includedir OUTPUT_VARIABLE LLVM_INCLUDE OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND ${LLVM_CONFIG} --bindir OUTPUT_VARIABLE LLVM_BIN OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND ${LLVM_CONFIG} --version OUTPUT_VARIABLE LLVM_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
if(NOT LLVM_VERSION MATCHES "^([0-9]+)\\.([0-9]+)\\.([0-9]+)")
  message(FATAL_ERROR "Cannot determine LLVM version from ${LLVM_CONFIG}: ${LLVM_VERSION}")
endif()
set(PTO_VERSION_TRIPLE "${CMAKE_MATCH_0}")
set(PTO_LLVM_MAJOR "${CMAKE_MATCH_1}")
set(PTO_LLVM_MINOR "${CMAKE_MATCH_2}")
set(PTO_LLVM_PATCH "${CMAKE_MATCH_3}")
find_path(CLANG_INCLUDE clang/AST/AST.h HINTS ${LLVM_INCLUDE} REQUIRED)
if(NOT EXISTS "${CLANG_INCLUDE}/clang/AST/AST.h" OR
   NOT EXISTS "${CLANG_INCLUDE}/clang/Basic/Version.inc" OR
   NOT EXISTS "${LLVM_INCLUDE}/llvm/Config/llvm-config.h")
  message(FATAL_ERROR "Missing development headers; check CLANG_INCLUDE=${CLANG_INCLUDE} and LLVM_CONFIG=${LLVM_CONFIG} (${LLVM_INCLUDE})")
endif()
find_program(PTO_CLANG NAMES clang++-${PTO_LLVM_MAJOR} clang++ NAMES_PER_DIR HINTS ${LLVM_BIN} REQUIRED)
if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR
   NOT CMAKE_CXX_COMPILER_VERSION STREQUAL PTO_VERSION_TRIPLE)
  message(FATAL_ERROR "Plugin C++ compiler ${CMAKE_CXX_COMPILER} reports "
    "${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}; expected Clang "
    "${PTO_VERSION_TRIPLE}. Reconfigure with -DCMAKE_CXX_COMPILER=${PTO_CLANG}")
endif()
execute_process(COMMAND "${PTO_CLANG}" --version OUTPUT_VARIABLE host_version COMMAND_ERROR_IS_FATAL ANY)
string(REGEX MATCH "clang version ([0-9]+\\.[0-9]+\\.[0-9]+)" host_match "${host_version}")
if(NOT host_match OR NOT CMAKE_MATCH_1 STREQUAL PTO_VERSION_TRIPLE)
  message(FATAL_ERROR "PTO_CLANG=${PTO_CLANG} must match LLVM ${PTO_VERSION_TRIPLE}; got: ${host_version}")
endif()

# Check the headers in the module's include order, including separately unpacked
# Clang headers. Recheck on reconfigure when a toolchain changes in place.
include(CheckCXXSourceCompiles)
include(CMakePushCheckState)
cmake_push_check_state(RESET)
set(CMAKE_REQUIRED_INCLUDES "${CLANG_INCLUDE}" "${LLVM_INCLUDE}")
unset(PTO_HEADERS_MATCH CACHE)
check_cxx_source_compiles("
  #include <llvm/Config/llvm-config.h>
  #include <clang/Basic/Version.inc>
  static_assert(LLVM_VERSION_MAJOR == ${PTO_LLVM_MAJOR} &&
                LLVM_VERSION_MINOR == ${PTO_LLVM_MINOR} &&
                LLVM_VERSION_PATCH == ${PTO_LLVM_PATCH}, \"LLVM header mismatch\");
  static_assert(CLANG_VERSION_MAJOR == ${PTO_LLVM_MAJOR} &&
                CLANG_VERSION_MINOR == ${PTO_LLVM_MINOR} &&
                CLANG_VERSION_PATCHLEVEL == ${PTO_LLVM_PATCH}, \"Clang header mismatch\");
  int main() { return 0; }
" PTO_HEADERS_MATCH)
cmake_pop_check_state()
if(NOT PTO_HEADERS_MATCH)
  message(FATAL_ERROR "LLVM/Clang headers must match ${PTO_VERSION_TRIPLE}; check LLVM_CONFIG=${LLVM_CONFIG} (${LLVM_INCLUDE}) and CLANG_INCLUDE=${CLANG_INCLUDE}")
endif()
configure_file(ptoc bin/ptoc @ONLY)
add_library(PTO MODULE lib/PTOFrontendAction.cpp lib/Kernel.cpp lib/StmtLowering.cpp
            lib/ExprLowering.cpp lib/CallLowering.cpp lib/PTOIRBuilder.cpp)
target_include_directories(PTO SYSTEM PRIVATE ${CLANG_INCLUDE} ${LLVM_INCLUDE})
target_compile_features(PTO PRIVATE cxx_std_17)
target_compile_options(PTO PRIVATE -fno-exceptions)
set_target_properties(PTO PROPERTIES PREFIX ""
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/lib")
add_custom_target(PTO_headers ALL
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/include"
          "${CMAKE_CURRENT_BINARY_DIR}/include")
add_dependencies(PTO PTO_headers)
if(BUILD_TESTING)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  add_test(NAME frontend COMMAND ${CMAKE_COMMAND} -E env
    CLANG=${PTO_CLANG} PTO_PLUGIN=$<TARGET_FILE:PTO> PYTHONDONTWRITEBYTECODE=1
    ${Python3_EXECUTABLE} -m unittest discover -s ${CMAKE_CURRENT_SOURCE_DIR}/tests -v)
  add_test(NAME driver COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/verify_driver.sh
    "${CMAKE_COMMAND}" "${CMAKE_CURRENT_BINARY_DIR}" "${PTO_CLANG}" "${PTO_VERSION_TRIPLE}"
    "$<CONFIG>" "${CMAKE_CPACK_COMMAND}")
endif()
install(TARGETS PTO LIBRARY DESTINATION lib)
install(DIRECTORY include/ DESTINATION include)
install(FILES README.md vector.cpp expected.pto DESTINATION share/pto)
install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/bin/ptoc" DESTINATION bin)
set(CPACK_GENERATOR TGZ)
set(CPACK_PACKAGE_FILE_NAME "pto-frontend-${PROJECT_VERSION}-llvm${LLVM_VERSION}-${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}")
set(CPACK_PACKAGING_INSTALL_PREFIX "/")
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY OFF)
include(CPack)
