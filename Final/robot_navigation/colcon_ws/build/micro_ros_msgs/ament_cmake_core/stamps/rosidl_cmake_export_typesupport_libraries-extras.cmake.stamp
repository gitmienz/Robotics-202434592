# generated from
# rosidl_cmake/cmake/template/rosidl_cmake_export_typesupport_libraries.cmake.in

set(_exported_typesupport_libraries
  "__rosidl_typesupport_fastrtps_c:micro_ros_msgs__rosidl_typesupport_fastrtps_c;__rosidl_typesupport_fastrtps_cpp:micro_ros_msgs__rosidl_typesupport_fastrtps_cpp")

# populate micro_ros_msgs_LIBRARIES_<suffix>
if(NOT _exported_typesupport_libraries STREQUAL "")
  # loop over typesupport libraries
  foreach(_tuple ${_exported_typesupport_libraries})
    string(REPLACE ":" ";" _tuple "${_tuple}")
    list(GET _tuple 0 _suffix)
    list(GET _tuple 1 _library)

    if(NOT IS_ABSOLUTE "${_library}")
      # search for library target relative to this CMake file
      unset(_micro_ros_msgs_exported_typesupport_library)
      unset(_micro_ros_msgs_exported_typesupport_library CACHE)
      find_library(
        _micro_ros_msgs_exported_typesupport_library NAMES "${_library}"
        PATHS "${micro_ros_msgs_DIR}/../../../lib"
        NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH
      )

      if(NOT _micro_ros_msgs_exported_typesupport_library)
        # the library wasn't found
        message(FATAL_ERROR
          "Package 'micro_ros_msgs' exports the typesupport library '${_library}' which couldn't be found")
      elseif(NOT IS_ABSOLUTE "${_micro_ros_msgs_exported_typesupport_library}")
        # the found library must be an absolute path
        message(FATAL_ERROR
          "Package 'micro_ros_msgs' found the typesupport library '${_library}' at '${_micro_ros_msgs_exported_typesupport_library}' "
          "which is not an absolute path")
      elseif(NOT EXISTS "${_micro_ros_msgs_exported_typesupport_library}")
        # the found library must exist
        message(FATAL_ERROR
          "Package 'micro_ros_msgs' found the typesupport library '${_micro_ros_msgs_exported_typesupport_library}' which doesn't exist")
      else()
        list(APPEND micro_ros_msgs_LIBRARIES${_suffix} ${_cfg} "${_micro_ros_msgs_exported_typesupport_library}")
      endif()

      unset(_micro_ros_msgs_exported_typesupport_library)
      unset(_micro_ros_msgs_exported_typesupport_library CACHE)

    else()
      if(NOT EXISTS "${_library}")
        # the found library must exist
        message(WARNING "Package 'micro_ros_msgs' exports the typesupport library '${_library}' which doesn't exist")
      else()
        list(APPEND micro_ros_msgs_LIBRARIES${_suffix} "${_library}")
      endif()
    endif()
  endforeach()
endif()
