# Writes version.h with PADSHELL_VERSION, run at every build so it follows
# the checkout: "0.0.2" on a release tag, "0.0.2-16-g944837c" past it (with
# "-dirty" for uncommitted changes), or PROJECT_VERSION when git or the tags
# are missing. Called with -DSRC=<source dir> -DOUT=<file> -DFALLBACK=<version>.
execute_process(COMMAND git describe --tags --dirty --match "v[0-9]*"
                WORKING_DIRECTORY ${SRC} OUTPUT_VARIABLE v RESULT_VARIABLE rc
                OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(rc EQUAL 0 AND v)
  string(REGEX REPLACE "^v" "" v "${v}")
else()
  set(v "${FALLBACK}")
endif()
set(text "#pragma once\n#define PADSHELL_VERSION \"${v}\"\n")
if(EXISTS ${OUT})
  file(READ ${OUT} old)
endif()
if(NOT "${old}" STREQUAL "${text}")  # untouched when unchanged: no rebuild
  file(WRITE ${OUT} "${text}")
endif()
