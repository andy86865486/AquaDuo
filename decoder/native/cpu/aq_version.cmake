# Writes the decoder's version, what aq_version() returns, into OUT as DECODER_NATIVE_VERSION: "<commit>-cpu+<date>",
# with "-dirty" after the commit when tracked files have changes that are not committed.  Run at every build (the
# aq_version_h target in CMakeLists.txt), not when CMake configures, so a rebuild after a new commit names that commit.
# OUT is rewritten only when the text changes, so only aquadecoder.cpp recompiles, and only then.
#   cmake -DGIT=<git> -DSRC=<a folder in the repo> -DOUT=<header> -P aq_version.cmake
set(hash "unknown")
if(GIT)
  execute_process(COMMAND "${GIT}" -C "${SRC}" rev-parse --short HEAD
                  OUTPUT_VARIABLE out OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE rc)
  if(rc EQUAL 0 AND out)
    set(hash "${out}")
    execute_process(COMMAND "${GIT}" -C "${SRC}" status --porcelain --untracked-files=no
                    OUTPUT_VARIABLE changes OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(changes)
      string(APPEND hash "-dirty")
    endif()
  endif()
endif()
string(TIMESTAMP date "%Y%m%d")   # local time, as windows/build_info.cmake
set(text "#define DECODER_NATIVE_VERSION \"${hash}-cpu+${date}\"\n")
set(old "")
if(EXISTS "${OUT}")
  file(READ "${OUT}" old)
endif()
if(NOT old STREQUAL text)
  file(WRITE "${OUT}" "${text}")
endif()
