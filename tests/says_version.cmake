# Every program says the version: cmake -DVERSION=x.y.z "-DPROGRAMS=a;b" -P says_version.cmake
foreach(p IN LISTS PROGRAMS)
  execute_process(COMMAND "${CMAKE_COMMAND}" -E env QT_QPA_PLATFORM=offscreen "${p}" --version OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE code TIMEOUT 20)
  string(FIND "${out}" " ${VERSION}" at)
  if(NOT code EQUAL 0 OR at LESS 0)
    message(SEND_ERROR "${p} --version: ended with ${code}, said \"${out}${err}\"")
  endif()
endforeach()
