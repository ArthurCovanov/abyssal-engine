# Abyssal Engine repository — top-level Makefile dispatcher.
#
# Each module keeps its own Makefile (and build_win.sh on Windows):
#   engine/          core engine library (libabyssal_engine)
#   platform/glfw/   PC runtime library + demo (libabyssal_platform_glfw, bin/main)
#   launcher/        independent GTK4 launcher (nested git repository)
#
# On Windows prefer each module's build_win.sh, which adds the MSYS2 paths:
#   (cd engine && ./build_win.sh)
#   (cd platform/glfw && ./build_win.sh)
#   (cd launcher && ./build_win.sh)

MODULES = engine platform/glfw launcher

.PHONY: all engine platform/glfw launcher install uninstall clean

all: engine platform/glfw launcher

engine:
	$(MAKE) -C engine

platform/glfw:
	$(MAKE) -C platform/glfw

launcher:
	$(MAKE) -C launcher

install uninstall clean:
	for dir in $(MODULES); do \
		$(MAKE) -C $$dir $@ || exit 1; \
	done
