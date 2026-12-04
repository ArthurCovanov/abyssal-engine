# Détecter l'OS
UNAME_S := $(shell uname -s)

CC  = gcc
PP  = g++
CMP = #$(CXX)
CAR = ar


MODE ?= debug
CFLAGS_COMMON  := -m64 -fmessage-length=0
CFLAGS_DEBUG   := -O0 -DDEBUG -g -fno-omit-frame-pointer
CFLAGS_RELEASE := -O2 -DNDEBUG
# Warning set (Mission 0005): engine code and tests build with 0 warnings. Same list in
# CMakeLists.txt (ABYSSAL_ENGINE_WARNINGS) and platform/android/CMakeLists.txt.
# WERROR=1 turns them into errors (on in the Quality Gate).
WARN_COMMON := -Wall -Wextra -Wshadow -Wconversion -Wsign-conversion -Wformat=2 -Wundef -Wvla \
               -Wpointer-arith -Wcast-qual -Wwrite-strings
WARN_C      := -Wstrict-prototypes -Wmissing-prototypes
ifeq ($(WERROR),1)
  WARN_COMMON += -Werror
endif
# Opt-in sanitizers / hardening, only the configurations verified on MSYS2 UCRT64
# (docs/design/sanitizers.md): SANITIZE=ubsan (trap mode, no runtime library, MODE=debug)
# or SANITIZE=hardening (use MODE=release: _FORTIFY_SOURCE needs optimisation).
SANITIZE ?=
ifeq ($(SANITIZE),ubsan)
  SAN_FLAGS := -fsanitize=undefined -fsanitize-trap=all -fno-sanitize-recover=all
else ifeq ($(SANITIZE),hardening)
  SAN_FLAGS := -D_FORTIFY_SOURCE=2 -fstack-protector-strong -fcf-protection
else ifneq ($(SANITIZE),)
  $(error SANITIZE=$(SANITIZE) is not a verified configuration: use ubsan or hardening)
endif
# Vendored Steam Audio headers (Mission 0011): system headers, outside the warning set
STEAM_VENDOR_FLAGS = -isystem src/audio/steam/vendor
CFLAGS   = $(CFLAGS_COMMON) $(WARN_COMMON) $(WARN_C) $(CFLAGS_$(shell echo $(MODE) | tr a-z A-Z)) $(SAN_FLAGS) $(STEAM_VENDOR_FLAGS)
CPPFLAGS = $(CFLAGS_COMMON) $(WARN_COMMON) $(CFLAGS_$(shell echo $(MODE) | tr a-z A-Z)) $(SAN_FLAGS) -std=c++14

# The engine library is platform independent: no GLFW include, flag or link.
# The PC runtime (window, loop, INI/CLI, bin/main) is ../platform/glfw.

PKGCMD   = pkg-config --dont-define-prefix
PKGLOCAL = /usr/local/pkgconfig

PKGCCFLAGS_INSTALLED = `${PKGCMD} --cflags vulkan`
PKGCCFLAGS_LOCAL     = `PKG_CONFIG_PATH=${PKGLOCAL} ${PKGCMD} --cflags c_utils vulkan_utils`
PKGCCFLAGS_THIRD_PARTY = `PKG_CONFIG_PATH=${PKGLOCAL} ${PKGCMD} --cflags sqlite inih`
PKGCCFLAGS = ${PKGCCFLAGS_INSTALLED} ${PKGCCFLAGS_LOCAL} $(PKGCCFLAGS_THIRD_PARTY)
PKGPPFLAGS = ${PKGCCFLAGS}
PKGPPFLAGS = `${PKGCMD} --cflags vulkan`

ifeq ($(UNAME_S), Linux)
	PKGCLIBS   = `${PKGCMD} --libs vulkan vorbis ogg vorbisfile cairo freetype2 x11` -lpng -lz -lfontconfig
else
	PKGCLIBS   = `${PKGCMD} --libs vulkan vorbis ogg vorbisfile cairo freetype2`     -lpng -lz -lgdi32
endif
PKGCLIBS_LOCAL =  -Wl,-Bstatic `PKG_CONFIG_PATH=${PKGLOCAL} ${PKGCMD} --libs c_utils vulkan_utils`
PKGCLIBS_THIRD_PARTY = -Wl,-Bstatic `PKG_CONFIG_PATH=${PKGLOCAL} ${PKGCMD} --libs sqlite inih`

ARFLAGS = rcs

GCC	= $(CC)  $(CFLAGS)
GPP	= $(PP)  $(CPPFLAGS)
AR  = $(CAR) $(ARFLAGS)


SDIR	= src
# Headers live next to their sources: src/ is the include root
IDIR	= $(SDIR)
LDIR	= lib
ODIR	= obj
TDIR	= bin


all:       build


include bld/Makefile_engine
include bld/Makefile_tests


# ------------------------------------------------------------------
# libabyssal_engine (static .a + .dll/.dll.a + pkg-config), same layout
# as libs/c_utils and libs/vulkan_utils. One object set is used for both
# the static and the dynamic library (MinGW exports every symbol when no
# dllexport attribute is used).
# ------------------------------------------------------------------
LIB_TARGET  = abyssal_engine
LIBNAME     = lib$(LIB_TARGET)
VERSION     = 1.0.0
LIB_STATIC  = $(LDIR)/$(LIBNAME).a
ifeq ($(UNAME_S), Linux)
	LIB_DYNAMIC = $(LDIR)/$(LIBNAME).so
else
	LIB_DYNAMIC = $(LDIR)/$(LIBNAME).dll
	LIB_IMPLIB  = $(LDIR)/$(LIBNAME).dll.a
endif
LIB_OBJS    = $(ENGINE_OBJS)
# Public umbrella and domain headers, preserving their relative layout.
PUBLIC_HEADER = $(IDIR)/api/engine.h
API_DOMAIN_HEADERS = $(wildcard $(IDIR)/api/engine/*.h)
CORE_PUBLIC_HEADERS = $(IDIR)/core/return_codes.h
EXCEPTION_PUBLIC_HEADERS = $(wildcard $(IDIR)/core/exceptions/*_exceptions.h)

PREFIX    ?= /usr/local
PC_PREFIX ?= /usr/local
LIBDIR    = lib
INCDIR    = include
PKGDIR    = pkgconfig
SHAREDIR  = share
PC_FOLD   = $(LDIR)/pkgconfig
PC_FILE   = $(LIB_TARGET).pc

$(LIB_STATIC): $(LIB_OBJS)
	mkdir -p $(LDIR)
	$(AR) $@ $^

$(LIB_DYNAMIC): $(LIB_OBJS)
	mkdir -p $(LDIR)
ifeq ($(UNAME_S), Linux)
	$(GPP) -shared -o $@ $^ $(PKGCLIBS) $(PKGCLIBS_LOCAL) $(PKGCLIBS_THIRD_PARTY) `${PKGCMD} --libs vulkan`
else
	$(GPP) -shared -o $@ $^ $(PKGCLIBS) $(PKGCLIBS_LOCAL) $(PKGCLIBS_THIRD_PARTY) `${PKGCMD} --libs vulkan` -Wl,--out-implib,$(LIB_IMPLIB)
endif

$(PC_FOLD)/$(PC_FILE): Makefile
	mkdir -p $(PC_FOLD)
	printf "prefix=$(PC_PREFIX)\n\
exec_prefix=\$${prefix}\n\
libdir=\$${prefix}/$(LIBDIR)\n\
includedir=\$${prefix}/$(INCDIR)/$(LIB_TARGET)\n\
\n\
Name: $(LIB_TARGET)\n\
Description: Abyssal Engine library (platform-independent frame API + Vulkan renderer)\n\
Version: $(VERSION)\n\
Requires.private: vulkan vorbisfile vorbis ogg cairo freetype2 libpng zlib\n\
Cflags: -I\$${prefix}/include -I\$${prefix}/include/$(LIB_TARGET)\n\
Libs: -L\$${libdir} -l$(LIB_TARGET)\n\
Libs.private: -lvulkan_utils -lc_utils -linih -lsqlite -lstdc++\n" > $@

lib: $(LIB_STATIC) $(LIB_DYNAMIC) $(PC_FOLD)/$(PC_FILE)

clean: clean_tests clean_engine
	rm -f $(ODIR)/*.o
	rm -f $(LIB_STATIC) $(LIB_DYNAMIC) $(LIB_IMPLIB) $(PC_FOLD)/$(PC_FILE)


.PHONY:    build rebuild install uninstall all clean lib check_glfw_free check_frame_alloc gate

build:     lib
rebuild:   clean build
install:   lib
	mkdir -p $(DESTDIR)$(PREFIX)/$(LIBDIR)
	mkdir -p $(DESTDIR)$(PREFIX)/$(INCDIR)/$(LIB_TARGET)/core/exceptions
	mkdir -p $(DESTDIR)$(PREFIX)/$(INCDIR)/$(LIB_TARGET)/engine
	mkdir -p $(DESTDIR)$(PREFIX)/$(PKGDIR)
	cp $(LIB_STATIC) $(DESTDIR)$(PREFIX)/$(LIBDIR)
	cp $(LIB_DYNAMIC) $(DESTDIR)$(PREFIX)/$(LIBDIR)
ifneq ($(UNAME_S), Linux)
	cp $(LIB_IMPLIB) $(DESTDIR)$(PREFIX)/$(LIBDIR)
endif
	cp $(PUBLIC_HEADER) $(DESTDIR)$(PREFIX)/$(INCDIR)/$(LIB_TARGET)/engine.h
	cp $(API_DOMAIN_HEADERS) $(DESTDIR)$(PREFIX)/$(INCDIR)/$(LIB_TARGET)/engine/
	cp $(CORE_PUBLIC_HEADERS) $(DESTDIR)$(PREFIX)/$(INCDIR)/$(LIB_TARGET)/core/
	cp $(EXCEPTION_PUBLIC_HEADERS) $(DESTDIR)$(PREFIX)/$(INCDIR)/$(LIB_TARGET)/core/exceptions/
	rm -f $(DESTDIR)$(PREFIX)/$(INCDIR)/$(LIB_TARGET)/abyssal_engine_api.h
	cp $(PC_FOLD)/$(PC_FILE) $(DESTDIR)$(PREFIX)/$(PKGDIR)
	# No runtime data: shaders belong to the applications (engine.h v0 shader contract).
	# Drop the share/ tree an older install left behind.
	rm -rf $(DESTDIR)$(PREFIX)/$(SHAREDIR)/$(LIB_TARGET)
uninstall:
	rm -f $(DESTDIR)$(PREFIX)/$(LIBDIR)/$(LIBNAME).a
	rm -f $(DESTDIR)$(PREFIX)/$(LIBDIR)/$(LIBNAME).dll $(DESTDIR)$(PREFIX)/$(LIBDIR)/$(LIBNAME).dll.a $(DESTDIR)$(PREFIX)/$(LIBDIR)/$(LIBNAME).so
	rm -rf $(DESTDIR)$(PREFIX)/$(INCDIR)/$(LIB_TARGET)
	rm -f $(DESTDIR)$(PREFIX)/$(PKGDIR)/$(PC_FILE)
	rm -rf $(DESTDIR)$(PREFIX)/$(SHAREDIR)/$(LIB_TARGET)
reinstall: uninstall install
debug:
	$(MAKE) rebuild MODE=debug
release:
	$(MAKE) rebuild MODE=release

# GLFW-free gate (sources, build files, optional static archive symbols)
check_glfw_free: $(LIB_STATIC)
	./tst/check_glfw_free.sh . $(LIB_STATIC)

# Full Quality Gate (CMake Debug/Release + ctest, Makefile debug/release + unit_tests, static checks;
# GATE_UBSAN=1 / GATE_HARDENING=1 / GATE_REQUIRE_GPU=1): docs/CONVENTIONS.md section 5. It cleans obj/.
gate:
	bash ./tst/run_gate.sh

# Static gate: no allocator call in the frame path (runtime twin: tst/016_test_frame_alloc.c)
check_frame_alloc:
	bash ./tst/check_frame_alloc.sh .
