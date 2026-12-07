add_library(microtcp STATIC microtcp.c)
target_include_directories(microtcp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
