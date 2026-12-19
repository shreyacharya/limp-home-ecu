# Strict warnings for our own code in the host test build. Every warning is an error.
set(HOST_WARNING_FLAGS
    -Wall
    -Wextra
    -Werror
    -Wshadow
    -Wconversion
    -Wno-sign-conversion
)
