set(INCROOT ${PROJECT_SOURCE_DIR}/include/lug/Core)
set(SRCROOT ${PROJECT_SOURCE_DIR}/src/lug/Core)

# all source files
set(SRC
     ${SRCROOT}/Application.cpp
     ${SRCROOT}/FreeMovement.cpp
     ${SRCROOT}/Input/ActionMap.cpp
     ${SRCROOT}/Input/InputManager.cpp
)
source_group("src" FILES ${SRC})

# all header files
set(INC
    ${INCROOT}/Application.hpp
    ${INCROOT}/Application.inl
    ${INCROOT}/FreeMovement.hpp
    ${INCROOT}/Input/ActionMap.hpp
    ${INCROOT}/Input/InputManager.hpp
    ${INCROOT}/Version.hpp
    ${INCROOT}/Version.inl
    ${INCROOT}/Export.hpp
)
source_group("inc" FILES ${INC})

# define the target
lug_add_library(lug-core
                SOURCES ${SRC} ${INC}
                DEPENDS lug-window lug-graphics lug-system
)
