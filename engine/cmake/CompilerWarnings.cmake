# Strict warnings for first-party targets. Vendored third-party code must not use this.
function(astrovision_set_warnings target)
    if(MSVC)
        set(warnings /W4 /permissive-)
        if(ASTROVISION_WARNINGS_AS_ERRORS)
            list(APPEND warnings /WX)
        endif()
    else()
        set(warnings
            -Wall -Wextra -Wpedantic
            -Wshadow -Wconversion -Wsign-conversion -Wdouble-promotion
            -Wold-style-cast -Wnon-virtual-dtor -Woverloaded-virtual
            -Wnull-dereference -Wimplicit-fallthrough)
        if(ASTROVISION_WARNINGS_AS_ERRORS)
            list(APPEND warnings -Werror)
        endif()
    endif()
    target_compile_options(${target} PRIVATE ${warnings})
endfunction()
