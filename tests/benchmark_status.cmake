# Exercise both entry points with a failed measurement and a skipped runtime.
set(ENV{AI_Z_LANG} en)
# Keep the test independent of installed GPU drivers, including Level Zero.
set(drivers "${CMAKE_CURRENT_BINARY_DIR}/benchmark-status-drivers")
file(MAKE_DIRECTORY "${drivers}/lib")
foreach(name libcuda.so.1 libvulkan.so.1 libze_loader.so.1 libamdhip64.so.7 libOpenCL.so.1)
  file(CREATE_LINK "${NO_ORT}" "${drivers}/lib/${name}" SYMBOLIC)
endforeach()
set(ENV{LD_LIBRARY_PATH} "${drivers}/lib:$ENV{LD_LIBRARY_PATH}")
set(ENV{ROCM_PATH} "${drivers}")
set(ENV{OCL_ICD_VENDORS} "${CMAKE_CURRENT_BINARY_DIR}/no-opencl-icds")
foreach(command benchmark --benchmark)
  set(ENV{AI_Z_ONNXRUNTIME_PATH} "${ORT}")
  execute_process(COMMAND "${CLI}" "${command}" RESULT_VARIABLE status
    OUTPUT_VARIABLE table ERROR_VARIABLE progress TIMEOUT 120)
  if (NOT "${status}" STREQUAL "1" OR NOT table MATCHES "Memory" OR
      NOT progress MATCHES "CPU ONNX FP32 MatMul: [^\n]*fixture session error")
    message(FATAL_ERROR "${command} returned ${status}\n${table}\n${progress}")
  endif()
endforeach()
set(ENV{AI_Z_ONNXRUNTIME_PATH} "${NO_ORT}")
execute_process(COMMAND "${CLI}" benchmark RESULT_VARIABLE status
  OUTPUT_VARIABLE table ERROR_VARIABLE progress TIMEOUT 120)
if (NOT "${status}" STREQUAL "0" OR NOT table MATCHES "Memory")
  message(FATAL_ERROR "Skipped ORT returned ${status}\n${table}\n${progress}")
endif()
set(ENV{AI_Z_ONNXRUNTIME_PATH} "${ORT}")
execute_process(COMMAND "${CLI}" benchmark --category=memory RESULT_VARIABLE status
  OUTPUT_VARIABLE table ERROR_VARIABLE progress TIMEOUT 120)
if (NOT "${status}" STREQUAL "0" OR NOT table MATCHES "Copy 32 KiB" OR NOT table MATCHES "Copy 32 MiB"
    OR table MATCHES "FP16" OR progress MATCHES "ONNX")
  message(FATAL_ERROR "Memory category ran the wrong workloads or failed\n${table}\n${progress}")
endif()
execute_process(COMMAND "${CLI}" benchmark --category inference RESULT_VARIABLE status
  OUTPUT_VARIABLE table ERROR_VARIABLE progress TIMEOUT 120)
if (NOT "${status}" STREQUAL "1" OR NOT table MATCHES "Decode 100% kept" OR NOT table MATCHES "Prefill 100% kept"
    OR table MATCHES "streamed|layers|FP16" OR NOT progress MATCHES "CPU ONNX Prefill 100% kept: [^\n]*fixture session error")
  message(FATAL_ERROR "Inference category did not isolate CPU projections\n${table}\n${progress}")
endif()
foreach(category projections streaming attention blocks)
  execute_process(COMMAND "${CLI}" benchmark --category "${category}" RESULT_VARIABLE status
    OUTPUT_VARIABLE table ERROR_VARIABLE progress TIMEOUT 120)
  if (NOT "${status}" STREQUAL "0" OR table MATCHES "CPU|Host to GPU" OR progress MATCHES "ONNX")
    message(FATAL_ERROR "${category} failed to isolate GPU tests\n${table}\n${progress}")
  endif()
endforeach()
