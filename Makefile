# Abyssal Engine repository — top-level Makefile dispatcher.
#
# Each module keeps its own Makefile (and build_win.sh on Windows):
#   engine/     core engine library + demo
#   launcher/   independent GTK4 launcher (nested git repository)
#
# On Windows prefer each module's build_win.sh, which adds the MSYS2 paths:
#   (cd engine && ./build_win.sh)  (cd launcher && ./build_win.sh)

MODULES = engine launcher

.PHONY: all engine launcher install uninstall clean

all: engine launcher

engine:
	$(MAKE) -C engine

launcher:
	$(MAKE) -C launcher

install uninstall clean:
	for dir in $(MODULES); do \
		$(MAKE) -C $$dir $@ || exit 1; \
	done
