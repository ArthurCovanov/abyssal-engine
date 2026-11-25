# Détecter l'OS
UNAME_S := $(shell uname -s)

CC  = gcc
PP  = g++
CMP = #$(CXX)
CAR = ar


MODE ?= debug
CFLAGS_COMMON  := -m64 -Wall -fmessage-length=0
CFLAGS_DEBUG   := -O0 -DDEBUG -g -fno-omit-frame-pointer
CFLAGS_RELEASE := -O2 -DNDEBUG
CFLAGS   = $(CFLAGS_COMMON) $(CFLAGS_$(shell echo $(MODE) | tr a-z A-Z))
CPPFLAGS = $(CFLAGS) -std=c++14

# Transitional (phase A): the GLFW window layer and the demo entry point live in
# ../platform/glfw but are still built here; the engine headers include
# window/window_layer.h from there. Phase B extracts them.
PLATFORM_GLFW_DIR = ../platform/glfw
CFLAGS += -I $(PLATFORM_GLFW_DIR)/src

PKGCMD   = pkg-config --dont-define-prefix
PKGLOCAL = /usr/local/pkgconfig

PKGCCFLAGS_INSTALLED = `${PKGCMD} --cflags glfw3 vulkan openal`
PKGCCFLAGS_LOCAL     = `PKG_CONFIG_PATH=${PKGLOCAL} ${PKGCMD} --cflags c_utils vulkan_utils`
PKGCCFLAGS_THIRD_PARTY = `PKG_CONFIG_PATH=${PKGLOCAL} ${PKGCMD} --cflags sqlite inih`
PKGCCFLAGS = ${PKGCCFLAGS_INSTALLED} ${PKGCCFLAGS_LOCAL} $(PKGCCFLAGS_THIRD_PARTY)
PKGPPFLAGS = ${PKGCCFLAGS}
PKGPPFLAGS = `${PKGCMD} --cflags glfw3 vulkan`

ifeq ($(UNAME_S), Linux)
	PKGCLIBS   = `${PKGCMD} --libs glfw3 vulkan openal vorbis ogg vorbisfile cairo freetype2 x11` -lpng -lz -lfontconfig
else
	PKGCLIBS   = `${PKGCMD} --libs glfw3 vulkan openal vorbis ogg vorbisfile cairo freetype2`     -lpng -lz -lgdi32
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


include bld/Makefile_shaders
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
LIB_OBJS    = $(ENGINE_OBJS) $(ENGINE_ODIR)/engine_api.o $(ODIR)/config.o $(ODIR)/cli.o
# Public header: src/api/engine_api.h, installed under its frozen public name
# <prefix>/include/abyssal_engine/abyssal_engine_api.h (consumers unchanged)
PUBLIC_HEADER = $(IDIR)/api/engine_api.h
PUBLIC_HEADER_INSTALLED = abyssal_engine_api.h

PREFIX    ?= /usr/local
PC_PREFIX ?= /usr/local
LIBDIR    = lib
INCDIR    = include
PKGDIR    = pkgconfig
SHAREDIR  = share
PC_FOLD   = $(LDIR)/pkgconfig
PC_FILE   = $(LIB_TARGET).pc

OBJS		= $(ODIR)/main.o shaders
ODIRS_OBJS	= $(OBJS) $(LIB_STATIC)

TARGET		= $(TDIR)/main

$(ODIR)/config.o: $(SDIR)/config/config.c
	$(GCC) -o $@ -c $^ -I $(IDIR) $(PKGCCFLAGS)

$(ODIR)/cli.o: $(SDIR)/config/cli.c
	$(GCC) -o $@ -c $^ -I $(IDIR)

$(ODIR)/main.o: $(PLATFORM_GLFW_DIR)/demo/main.c
	$(GCC) -o $@ -c $^ -I $(IDIR) $(PKGCCFLAGS)

al: al.c
	$(GCC) -o $@ $^ $(PKGCCFLAGS) $(PKGCLIBS) -lm

$(ENGINE_ODIR)/engine_api.o: $(SDIR)/api/engine_api.c
	mkdir -p $(ENGINE_ODIR)
	$(GCC) -DABYSSAL_ENGINE_VERSION=\"$(VERSION)\" -o $@ -c $^ -I $(IDIR) $(PKGCCFLAGS)

$(LIB_STATIC): $(LIB_OBJS)
	mkdir -p $(LDIR)
	$(AR) $@ $^

$(LIB_DYNAMIC): $(LIB_OBJS)
	mkdir -p $(LDIR)
ifeq ($(UNAME_S), Linux)
	$(GPP) -shared -o $@ $^ $(PKGCLIBS) $(PKGCLIBS_LOCAL) $(PKGCLIBS_THIRD_PARTY)
else
	$(GPP) -shared -o $@ $^ $(PKGCLIBS) $(PKGCLIBS_LOCAL) $(PKGCLIBS_THIRD_PARTY) -Wl,--out-implib,$(LIB_IMPLIB)
endif

$(PC_FOLD)/$(PC_FILE): Makefile
	mkdir -p $(PC_FOLD)
	printf "prefix=$(PC_PREFIX)\n\
exec_prefix=\$${prefix}\n\
libdir=\$${prefix}/$(LIBDIR)\n\
includedir=\$${prefix}/$(INCDIR)/$(LIB_TARGET)\n\
datadir=\$${prefix}/$(SHAREDIR)/$(LIB_TARGET)\n\
\n\
Name: $(LIB_TARGET)\n\
Description: Abyssal Engine library (GLFW window + Vulkan renderer)\n\
Version: $(VERSION)\n\
Requires.private: glfw3 vulkan openal vorbisfile vorbis ogg cairo freetype2 libpng zlib\n\
Cflags: -I\$${includedir}\n\
Libs: -L\$${libdir} -l$(LIB_TARGET)\n\
Libs.private: -lvulkan_utils -lc_utils -linih -lsqlite -lstdc++\n" > $@

lib: shaders $(LIB_STATIC) $(LIB_DYNAMIC) $(PC_FOLD)/$(PC_FILE)

$(TARGET): $(ODIRS_OBJS)
	mkdir -p $(TDIR)
	$(GPP) -o $@ $(ODIR)/main.o $(LIB_STATIC) -L $(LDIR) $(PKGCLIBS) $(PKGCLIBS_LOCAL) $(PKGCLIBS_THIRD_PARTY)

clean: clean_tests clean_engine clean_shaders
	rm -f $(ODIR)/*.o $(TARGET)
	rm -f $(LIB_STATIC) $(LIB_DYNAMIC) $(LIB_IMPLIB) $(PC_FOLD)/$(PC_FILE)


.PHONY:    build rebuild install uninstall all clean lib

build:     lib $(TARGET)
rebuild:   clean build
install:   lib
	mkdir -p $(DESTDIR)$(PREFIX)/$(LIBDIR)
	mkdir -p $(DESTDIR)$(PREFIX)/$(INCDIR)/$(LIB_TARGET)
	mkdir -p $(DESTDIR)$(PREFIX)/$(PKGDIR)
	mkdir -p $(DESTDIR)$(PREFIX)/$(SHAREDIR)/$(LIB_TARGET)/res/shaders
	cp $(LIB_STATIC) $(DESTDIR)$(PREFIX)/$(LIBDIR)
	cp $(LIB_DYNAMIC) $(DESTDIR)$(PREFIX)/$(LIBDIR)
ifneq ($(UNAME_S), Linux)
	cp $(LIB_IMPLIB) $(DESTDIR)$(PREFIX)/$(LIBDIR)
endif
	cp $(PUBLIC_HEADER) $(DESTDIR)$(PREFIX)/$(INCDIR)/$(LIB_TARGET)/$(PUBLIC_HEADER_INSTALLED)
	cp $(PC_FOLD)/$(PC_FILE) $(DESTDIR)$(PREFIX)/$(PKGDIR)
	cp $(SHADERS_DIR)/*.spv $(DESTDIR)$(PREFIX)/$(SHAREDIR)/$(LIB_TARGET)/res/shaders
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
run:
	$(TARGET)
