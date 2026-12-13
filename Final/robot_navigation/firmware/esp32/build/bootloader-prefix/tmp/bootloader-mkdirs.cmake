# Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
# file Copyright.txt or https://cmake.org/licensing for details.

cmake_minimum_required(VERSION 3.5)

file(MAKE_DIRECTORY
  "/home/edu43/.espressif/v5.5.5/esp-idf/components/bootloader/subproject"
  "/home/edu43/robot_navigation/firmware/esp32/build/bootloader"
  "/home/edu43/robot_navigation/firmware/esp32/build/bootloader-prefix"
  "/home/edu43/robot_navigation/firmware/esp32/build/bootloader-prefix/tmp"
  "/home/edu43/robot_navigation/firmware/esp32/build/bootloader-prefix/src/bootloader-stamp"
  "/home/edu43/robot_navigation/firmware/esp32/build/bootloader-prefix/src"
  "/home/edu43/robot_navigation/firmware/esp32/build/bootloader-prefix/src/bootloader-stamp"
)

set(configSubDirs )
foreach(subDir IN LISTS configSubDirs)
    file(MAKE_DIRECTORY "/home/edu43/robot_navigation/firmware/esp32/build/bootloader-prefix/src/bootloader-stamp/${subDir}")
endforeach()
if(cfgdir)
  file(MAKE_DIRECTORY "/home/edu43/robot_navigation/firmware/esp32/build/bootloader-prefix/src/bootloader-stamp${cfgdir}") # cfgdir has leading slash
endif()
