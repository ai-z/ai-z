function(check_command expected_status expected_text)
  execute_process(COMMAND "${CLI}" ${ARGN} RESULT_VARIABLE status
    OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 10)
  if (NOT "${status}" STREQUAL "${expected_status}" OR
      NOT "${output}${error}" MATCHES "${expected_text}")
    message(FATAL_ERROR "ai-z ${ARGN} returned ${status}\n${output}${error}")
  endif()
endfunction()

check_command(0 "Usage: ai-z dmon" dmon --help)
check_command(0 "Usage: ai-z benchmark" benchmark --help)
check_command(1 "Usage: ai-z benchmark" benchmark --unknown)
if (WIN32)
  foreach(command --snapshot --hardware --tui --benchmark --version --help unknown)
    check_command(1 "Open the experimental Windows 11 GUI" "${command}")
  endforeach()
else()
  check_command(0 "AI-Z" --version)
endif()
