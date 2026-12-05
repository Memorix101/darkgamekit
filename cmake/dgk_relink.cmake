# Run before a program builds with Visual Studio (see dgk_add_program):
#   cmake -DPROGRAM=<exe> -DLIBRARIES=<lib>|<lib>... -P dgk_relink.cmake
# MSBuild's file tracking does not record the static libraries the linker reads, so a program
# is not linked again after DarkGameKit changed. Deleting a program older than one of its
# libraries makes MSBuild link it.
string(REPLACE "|" ";" libraries "${LIBRARIES}")
if (EXISTS "${PROGRAM}")
    foreach(library IN LISTS libraries)
        if (EXISTS "${library}" AND "${library}" IS_NEWER_THAN "${PROGRAM}")
            file(REMOVE "${PROGRAM}")
            break()
        endif()
    endforeach()
endif()
