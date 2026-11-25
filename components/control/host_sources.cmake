# Sources of this component that build on the PC (no ESP-IDF headers). Paths relative to this file.
# ctl.h includes pr.h; ../prices/include is listed too so control builds even while the prices
# component is skipped by the harness (only the header is needed, no pr_* function is called).
set(HOST_SOURCES src/ctl.c)
set(HOST_INCLUDES include ../prices/include)
