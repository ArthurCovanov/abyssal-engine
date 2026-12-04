# platform/glfw — PC runtime (libabyssal_platform_glfw + bin/main)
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

# Engine library (built separately): ../../engine/lib/libabyssal_engine.a
ENGINE_DIR = ../../engine
ENGINE_LIB = $(ENGINE_DIR)/lib/libabyssal_engine.a

PKGCMD   = pkg-config --dont-define-prefix
PKGLOCAL = /usr/local/pkgconfig

PKGCCFLAGS_INSTALLED = `${PKGCMD} --cflags vulkan glfw3`
PKGCCFLAGS_LOCAL     = `PKG_CONFIG_PATH=${PKGLOCAL} ${PKGCMD} --cflags c_utils vulkan_utils`
PKGCCFLAGS_THIRD_PARTY = `PKG_CONFIG_PATH=${PKGLOCAL} ${PKGCMD} --cflags sqlite inih`
PKGCCFLAGS = ${PKGCCFLAGS_INSTALLED} ${PKGCCFLAGS_LOCAL} $(PKGCCFLAGS_THIRD_PARTY)

ifeq ($(UNAME_S), Linux)
	PKGCLIBS   = `${PKGCMD} --libs vulkan vorbis ogg vorbisfile cairo freetype2 x11 glfw3` -lpng -lz -lfontconfig
else
	PKGCLIBS   = `${PKGCMD} --libs vulkan vorbis ogg vorbisfile cairo freetype2 glfw3`     -lpng -lz -lgdi32
endif
PKGCLIBS_LOCAL =  -Wl,-Bstatic `PKG_CONFIG_PATH=${PKGLOCAL} ${PKGCMD} --libs c_utils vulkan_utils`
PKGCLIBS_THIRD_PARTY = -Wl,-Bstatic `PKG_CONFIG_PATH=${PKGLOCAL} ${PKGCMD} --libs sqlite inih`

ARFLAGS = rcs

GCC	= $(CC)  $(CFLAGS)
GPP	= $(PP)  $(CPPFLAGS)
AR  = $(CAR) $(ARFLAGS)

SDIR	= src
IDIR	= $(SDIR)
LDIR	= lib
ODIR	= obj
TDIR	= bin

# Include: platform sources + engine public/private headers
INCLUDES = -I $(IDIR) -I $(IDIR)/api -I $(ENGINE_DIR)/src -I $(ENGINE_DIR)/src/api

all:       build

include bld/Makefile_platform
include bld/Makefile_demo
include bld/Makefile_tests

# ------------------------------------------------------------------
# libabyssal_platform_glfw
# ------------------------------------------------------------------
LIB_TARGET  = abyssal_platform_glfw
LIBNAME     = lib$(LIB_TARGET)
VERSION     = 1.0.0
LIB_STATIC  = $(LDIR)/$(LIBNAME).a
LIB_OBJS    = $(PLATFORM_OBJS)
PUBLIC_HEADER = $(IDIR)/api/platform_glfw.h

PREFIX    ?= /usr/local
PC_PREFIX ?= /usr/local
LIBDIR    = lib
INCDIR    = include
PKGDIR    = pkgconfig
PC_FOLD   = $(LDIR)/pkgconfig
PC_FILE   = $(LIB_TARGET).pc

$(LIB_STATIC): $(LIB_OBJS) Makefile
	mkdir -p $(LDIR)
	rm -f $@.tmp
	$(AR) $@.tmp $(LIB_OBJS)
	mv -f $@.tmp $@

$(PC_FOLD)/$(PC_FILE): Makefile
	mkdir -p $(PC_FOLD)
	printf "prefix=$(PC_PREFIX)\n\
exec_prefix=\$${prefix}\n\
libdir=\$${prefix}/$(LIBDIR)\n\
includedir=\$${prefix}/$(INCDIR)\n\
\n\
Name: $(LIB_TARGET)\n\
Description: Abyssal Engine PC runtime (GLFW window, surface, loop, INI/CLI)\n\
Version: $(VERSION)\n\
Requires: abyssal_engine\n\
Requires.private: glfw3 vulkan\n\
Cflags: -I\$${prefix}/include -I\$${prefix}/include/abyssal_platform_glfw\n\
Libs: -L\$${libdir} -l$(LIB_TARGET)\n\
Libs.private: -lpthread\n" > $@

lib: $(LIB_STATIC) $(PC_FOLD)/$(PC_FILE)

# Demo shaders: the demo (not the engine) owns its shader code.
# demo/shaders/<name> -> res/shaders/<name>.spv (generated, gitignored), read by
# bin/main after its chdir to platform/glfw and passed to the engine as blobs.
DEMO_SHADERS_SRC = demo/shaders
DEMO_SHADERS_DIR = res/shaders
DEMO_SHADERS     = triangle.vert quad.vert base.frag textured.vert textured.frag
DEMO_SPV         = $(addprefix $(DEMO_SHADERS_DIR)/,$(addsuffix .spv,$(DEMO_SHADERS)))
GLSLANG         ?= glslangValidator

$(DEMO_SHADERS_DIR)/%.spv: $(DEMO_SHADERS_SRC)/%
	mkdir -p $(DEMO_SHADERS_DIR)
	$(GLSLANG) -V $< -o $@

shaders: $(DEMO_SPV)

resources: shaders
	mkdir -p etc
	if [ ! -f etc/config.ini ] && [ -f $(ENGINE_DIR)/etc/config.ini ]; then cp -f $(ENGINE_DIR)/etc/config.ini etc/config.ini; fi

demo: lib resources $(TDIR)/main.exe

build:     lib demo
rebuild:   clean build

clean: clean_tests clean_platform clean_demo
	rm -f $(ODIR)/*.o
	rm -f $(LIB_STATIC) $(PC_FOLD)/$(PC_FILE)
	rm -rf res/shaders

# The demo loads the MSYS2 toolchain DLLs from PATH: $MSYSTEM_PREFIX/bin first when make runs in MSYS2
smoke:
	@PATH="$${MSYSTEM_PREFIX:+$$MSYSTEM_PREFIX/bin:}$$PATH" bash tst/smoke_pc.sh bin/main.exe

install: lib
	mkdir -p $(DESTDIR)$(PREFIX)/$(LIBDIR)
	mkdir -p $(DESTDIR)$(PREFIX)/$(INCDIR)/abyssal_platform_glfw
	mkdir -p $(DESTDIR)$(PREFIX)/$(PKGDIR)
	cp $(LIB_STATIC) $(DESTDIR)$(PREFIX)/$(LIBDIR)
	cp $(PUBLIC_HEADER) $(DESTDIR)$(PREFIX)/$(INCDIR)/abyssal_platform_glfw/platform_glfw.h
	cp $(PC_FOLD)/$(PC_FILE) $(DESTDIR)$(PREFIX)/$(PKGDIR)

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/$(LIBDIR)/$(LIBNAME).a
	rm -rf $(DESTDIR)$(PREFIX)/$(INCDIR)/abyssal_platform_glfw
	rm -f $(DESTDIR)$(PREFIX)/$(PKGDIR)/$(PC_FILE)

.PHONY: all build rebuild clean lib demo resources shaders install uninstall unit_tests smoke
