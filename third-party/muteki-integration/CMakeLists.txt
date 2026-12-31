if(NOT LLVM_INCLUDE_TESTS OR NOT TARGET clang OR NOT TARGET lld OR
   NOT "ARM" IN_LIST LLVM_TARGETS_TO_BUILD)
  message(FATAL_ERROR
    "LLVM_ENABLE_BESTA_TESTS requires LLVM_INCLUDE_TESTS, Clang, LLD and the ARM target")
endif()

set(BESTA_TEST_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
configure_lit_site_cfg(
  ${CMAKE_CURRENT_SOURCE_DIR}/lit.site.cfg.py.in
  ${CMAKE_CURRENT_BINARY_DIR}/lit.site.cfg.py
  MAIN_CONFIG ${CMAKE_CURRENT_SOURCE_DIR}/lit.cfg.py
  PATHS BESTA_TEST_SOURCE_DIR LLVM_TOOLS_DIR
  )

add_lit_testsuite(check-besta "Running Besta SDK integration tests"
  ${CMAKE_CURRENT_BINARY_DIR}
  EXCLUDE_FROM_CHECK_ALL
  DEPENDS clang lld FileCheck llvm-readelf
  )
