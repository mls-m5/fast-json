
add_executable(
  json_tests
  mls-unit-test/test_main.cpp
  test1.cpp
  parser_test.cpp
  serialization_macro_test.cpp
  jsonout_test.cpp
)

target_link_libraries(json_tests json_parser_lib)
add_test(NAME json_tests COMMAND json_tests)

# Every header on its own, so a missing include fails the build. libc++ in
# C++23 mode drops most transitive includes and catches the most.
set(header_check_sources)
foreach(header json.h jsonnode.h jsonout.h serialize.h token.h utils.h)
  set(source ${CMAKE_CURRENT_BINARY_DIR}/header_check/${header}.cpp)
  file(WRITE ${source}.in "#include <fast-json/${header}>\n")
  configure_file(${source}.in ${source} COPYONLY)
  list(APPEND header_check_sources ${source})
endforeach()
add_library(json_header_check OBJECT ${header_check_sources})
target_link_libraries(json_header_check json_parser_lib)
set_target_properties(json_header_check PROPERTIES CXX_STANDARD 23)
