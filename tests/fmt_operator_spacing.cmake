# Regression test for `prox fmt` operator spacing (CTest script test).
# Invoked as:
#   cmake -DPROXPL=<prox> -DWORKDIR=<dir> -P fmt_operator_spacing.cmake

if(NOT PROXPL)
  message(FATAL_ERROR "PROXPL not set")
endif()
if(NOT WORKDIR)
  set(WORKDIR "${CMAKE_CURRENT_BINARY_DIR}")
endif()

set(f "${WORKDIR}/fmt_operator_spacing_case.prox")
file(WRITE "${f}"
  "let x=1+2*3;\n"
  "let ys=[1,2,3,4,5];\n"
  "let part=ys[1:3];\n"
  "let neg=ys[-1];\n"
  "x+=5;x-=2;\n"
  "let ok=x>=3&&x!=0;\n"
  "let p=2**3;\n"
  "let d={\"k\":1};\n"
  "print(to_string([x,ok,p,neg]));\n"
  "print(to_string(part));\n"
  "print(to_string(d));\n"
)

# --check on the messy file must report drift via exit 1 and not modify it.
execute_process(COMMAND "${PROXPL}" fmt --check "${f}"
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 1)
  message(FATAL_ERROR "fmt --check on messy file: expected exit 1, got ${rc} (out=${out} err=${err})")
endif()
file(READ "${f}" content)
if(NOT content MATCHES "let x=1\\+2")
  message(FATAL_ERROR "fmt --check modified the file")
endif()

# Format in place.
execute_process(COMMAND "${PROXPL}" fmt "${f}"
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "fmt failed: ${rc} (out=${out} err=${err})")
endif()
file(READ "${f}" content)
foreach(expected
    "let x = 1 + 2 * 3;"
    "let part = ys[1:3];"
    "let neg = ys[-1];"
    "x += 5; x -= 2;"
    "let ok = x >= 3 && x != 0;"
    "let p = 2 ** 3;"
    "{\"k\": 1}")
  string(FIND "${content}" "${expected}" pos)
  if(pos EQUAL -1)
    message(FATAL_ERROR "formatted output missing [${expected}]:\n${content}")
  endif()
endforeach()
foreach(forbidden "+ =" "- =" "* =" "&& =" "1: 3")
  string(FIND "${content}" "${forbidden}" pos)
  if(NOT pos EQUAL -1)
    message(FATAL_ERROR "formatted output contains broken operator [${forbidden}]:\n${content}")
  endif()
endforeach()

# Formatted output must still run, and be idempotent under --check.
execute_process(COMMAND "${PROXPL}" run "${f}"
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "formatted file does not run: ${rc} (out=${out} err=${err})")
endif()
execute_process(COMMAND "${PROXPL}" fmt --check "${f}"
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "fmt --check on formatted file: expected exit 0, got ${rc} (out=${out})")
endif()

message(STATUS "fmt operator spacing OK")
