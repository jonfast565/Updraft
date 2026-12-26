# Lint: the fleet server's tables only ever gain columns. Usage: cmake -DSRC=<source> -P schema_lint.cmake
# An update that doesn't work is taken back, and then the server before opens the same database (docs/self-update.md).
file(GLOB_RECURSE files "${SRC}/apps/updraft-fleet-server/*.cpp" "${SRC}/libs/accounts/*.cpp")
if(NOT files)
  message(SEND_ERROR "no sources of the server found")
endif()
foreach(f IN LISTS files)
  file(STRINGS "${f}" lines REGEX "DROP (TABLE|COLUMN)|RENAME (TO|COLUMN)|ALTER TABLE")
  foreach(line IN LISTS lines)
    if(line MATCHES "DROP |RENAME " OR NOT line MATCHES "ADD COLUMN" OR line MATCHES "NOT NULL")
      message(SEND_ERROR "${f}: tables only gain columns that may be empty: ${line}")
    endif()
  endforeach()
endforeach()
