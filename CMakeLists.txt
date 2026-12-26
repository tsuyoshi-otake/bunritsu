cmake_minimum_required(VERSION 3.22)
project(bunritsu VERSION 0.2.0 LANGUAGES CXX RC)
if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Windows x64 / Visual C++ が必要です。")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:/utf-8;/W4;/permissive-;/EHsc>")
add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
set(BUNRITSU_CORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../bunritsu-core" CACHE PATH "文律 Core の場所")
find_program(CARGO_EXE cargo REQUIRED)
set(CORE_LIB "${CMAKE_CURRENT_BINARY_DIR}/rust/release/bunritsu_core.lib")
add_custom_target(core
  COMMAND "${CARGO_EXE}" build --lib --release --locked --manifest-path "${BUNRITSU_CORE_DIR}/Cargo.toml"
          --target-dir "${CMAKE_CURRENT_BINARY_DIR}/rust"
  BYPRODUCTS "${CORE_LIB}"
  VERBATIM)
add_executable(bunritsu WIN32 src/main.cpp src/proof.cpp src/worker.cpp src/document_io.cpp src/window.cpp src/ui.cpp src/app.rc tests/smoke.cpp)
add_dependencies(bunritsu core)
target_include_directories(bunritsu PRIVATE "${BUNRITSU_CORE_DIR}/include" src assets)
target_link_libraries(bunritsu PRIVATE "${CORE_LIB}" comctl32 comdlg32 ole32 oleaut32 uuid
  gdi32 user32 shell32 advapi32 bcrypt ntdll userenv ws2_32 dbghelp windowscodecs)
target_link_options(bunritsu PRIVATE /MANIFEST:EMBED
  "/MANIFESTINPUT:${CMAKE_CURRENT_SOURCE_DIR}/src/app.manifest")
include(CTest)
if(BUILD_TESTING)
  add_executable(document_io_test tests/document_io_test.cpp src/document_io.cpp)
  target_include_directories(document_io_test PRIVATE src)
  add_test(NAME utf8_files COMMAND document_io_test)
  add_test(NAME proofreader_window COMMAND bunritsu --self-test)
  set_tests_properties(utf8_files proofreader_window PROPERTIES TIMEOUT 90)
  set_tests_properties(proofreader_window PROPERTIES ENVIRONMENT "BUNRITSU_ASSETS=${CMAKE_CURRENT_BINARY_DIR}/assets")
endif()
