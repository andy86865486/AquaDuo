# Writes build_info.h for the settings window's 「關於」: AquaDuo's version (windows/VERSION), the day of the build, and
# the commit it was built from, with a + if tracked files had changes not in that commit; no commit where there is no
# git, or where the source lies unpacked inside another repository.  Run at every build; the file is rewritten only when what it says changes.
#   cmake -DSOURCE=<windows> -DOUT=<build_info.h> -P build_info.cmake
file(STRINGS "${SOURCE}/VERSION" version LIMIT_COUNT 1)
string(STRIP "${version}" version)
string(TIMESTAMP date "%Y-%m-%d")
set(commit "")
find_package(Git QUIET)
if(GIT_FOUND)
  execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${SOURCE}" rev-parse --short=7 HEAD
                  RESULT_VARIABLE failed OUTPUT_VARIABLE head OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${SOURCE}" rev-parse --show-prefix
                  OUTPUT_VARIABLE prefix OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  if(failed EQUAL 0 AND prefix STREQUAL "windows/")
    set(commit "${head}")
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${SOURCE}" status --porcelain --untracked-files=no
                    OUTPUT_VARIABLE changed ERROR_QUIET)
    if(NOT changed STREQUAL "")
      string(APPEND commit "+")
    endif()
  endif()
endif()
file(CONFIGURE OUTPUT "${OUT}" CONTENT "#define AQUADUO_VERSION L\"@version@\"
#define AQUADUO_BUILD_DATE L\"@date@\"
#define AQUADUO_COMMIT L\"@commit@\"
" @ONLY)
