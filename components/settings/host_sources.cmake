# Sources of this component that build on the PC (no ESP-IDF headers). Paths relative to this file.
# set_nvs.c is target-only and deliberately not listed.
# set.h includes ctl.h (-> pr.h) and sh.h: those include dirs are listed so this
# component builds even when the owning components have no host_sources.cmake yet.
set(HOST_SOURCES src/set.c src/set_ram.c)
set(HOST_INCLUDES include ../control/include ../shelly/include ../prices/include)
