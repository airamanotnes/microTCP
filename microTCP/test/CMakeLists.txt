#
# microtcp, a lightweight implementation of TCP for teaching,
# and academic purposes.
#
# Copyright (C) 2015-2017  Manolis Surligas <surligas@gmail.com>
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program.  If not, see <http://www.gnu.org/licenses/>.
#


foreach(target test_microtcp_client test_microtcp_server bandwidth_test traffic_generator traffic_generator_client protocol_test window_test)
  if(target STREQUAL "traffic_generator")
    add_executable(${target} traffic_generator.cpp)
  elseif(target STREQUAL "test_microtcp_client" OR target STREQUAL "test_microtcp_server")
    add_executable(${target} chat_demo.c)
    if(target STREQUAL "test_microtcp_server")
      target_compile_definitions(${target} PRIVATE DEMO_SERVER=1)
    endif()
  else()
    add_executable(${target} ${target}.c)
  endif()
  target_link_libraries(${target} PRIVATE microtcp)
endforeach()
add_test(NAME protocol_loopback COMMAND protocol_test)
set_tests_properties(protocol_loopback PROPERTIES TIMEOUT 20)
add_test(NAME protocol_window COMMAND window_test)
set_tests_properties(protocol_window PROPERTIES TIMEOUT 15)
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
  add_test(NAME protocol_faults COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/fault_test.py $<TARGET_FILE:bandwidth_test>)
  set_tests_properties(protocol_faults PROPERTIES TIMEOUT 45)
endif()
