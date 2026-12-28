# Copy the discovered CPython runtime data without modifying any dependency
# files.
if(NOT EXISTS "${studio_python_stdlib}/encodings/__init__.py")
  message(
    FATAL_ERROR "The Python standard library must contain encodings/__init__.py"
  )
endif()
file(MAKE_DIRECTORY "${studio_python_bin}/Lib")
file(
  COPY "${studio_python_stdlib}/"
  DESTINATION "${studio_python_bin}/Lib"
  PATTERN "site-packages" EXCLUDE
  PATTERN "__pycache__" EXCLUDE
  PATTERN "test" EXCLUDE
  PATTERN "tests" EXCLUDE)
if(IS_DIRECTORY "${studio_python_home}/DLLs")
  file(
    COPY "${studio_python_home}/DLLs/"
    DESTINATION "${studio_python_bin}/DLLs"
    PATTERN "__pycache__" EXCLUDE)
endif()
