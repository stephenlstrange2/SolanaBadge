file(GLOB_RECURSE BADGE_SRCS *.c *.cpp)

idf_component_register(SRCS ${BADGE_SRCS}
                       INCLUDE_DIRS "." "drivers")