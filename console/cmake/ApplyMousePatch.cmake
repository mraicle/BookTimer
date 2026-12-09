# FetchContent runs this inside the pinned FTXUI checkout.
execute_process(
  COMMAND "${GIT_EXECUTABLE}" apply --reverse --check "${MOUSE_PATCH}"
  RESULT_VARIABLE already_applied
  OUTPUT_QUIET ERROR_QUIET
)
if(NOT already_applied EQUAL 0)
  execute_process(
    COMMAND "${GIT_EXECUTABLE}" apply "${MOUSE_PATCH}"
    COMMAND_ERROR_IS_FATAL ANY
  )
endif()
