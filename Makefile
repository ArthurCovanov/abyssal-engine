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

PKGCMD   = pkg-config --dont-define-prefix
PKGLOCAL = /usr/local/pkgconfig

PKGCCFLAGS_INSTALLED = `${PKGCMD} --cflags glfw3 vulkan gtk4 openal`
PKGCCFLAGS_LOCAL     = `PKG_CONFIG_PATH=${PKGLOCAL} ${PKGCMD} --cflags c_utils`
PKGCCFLAGS_THIRD_PARTY = `PKG_CONFIG_PATH=${PKGLOCAL} ${PKGCMD} --cflags sqlite inih`
PKGCCFLAGS = ${PKGCCFLAGS_INSTALLED} ${PKGCCFLAGS_LOCAL} $(PKGCCFLAGS_THIRD_PARTY)
PKGPPFLAGS = ${PKGCCFLAGS}
PKGPPFLAGS = `${PKGCMD} --cflags glfw3 vulkan gtk4`

ifeq ($(UNAME_S), Linux)
	PKGCLIBS   = `${PKGCMD} --libs glfw3 vulkan gtk4 openal vorbis ogg vorbisfile cairo freetype2 x11` -lpng -lz -lfontconfig
else
	PKGCLIBS   = `${PKGCMD} --libs glfw3 vulkan gtk4 openal vorbis ogg vorbisfile cairo freetype2`     -lpng -lz -lgdi32 -lintl
endif
PKGCLIBS_LOCAL =  -Wl,-Bstatic `PKG_CONFIG_PATH=${PKGLOCAL} ${PKGCMD} --libs c_utils`
PKGCLIBS_THIRD_PARTY = -Wl,-Bstatic `PKG_CONFIG_PATH=${PKGLOCAL} ${PKGCMD} --libs sqlite inih`

ARFLAGS = rcs

GCC	= $(CC)  $(CFLAGS)
GPP	= $(PP)  $(CPPFLAGS)
AR  = $(CAR) $(ARFLAGS)


SDIR	= src
EDIR	= enc
IDIR	= inc
LDIR	= lib
ODIR	= obj
TDIR	= bin


all:       build


include bld/Makefile_vulkan_utils
include bld/Makefile_locales
include bld/Makefile_tools
include bld/Makefile_shaders
include bld/Makefile_engine
include bld/Makefile_tests


OBJS		= $(ODIR)/main.o $(ODIR)/config.o locales shaders
ODIRS_OBJS	= $(OBJS) $(VULKAN_UTILS_OBJS) $(ENGINE_OBJS) $(TOOLS_OBJS)

ODIRS		= $(ODIR)/*.o  $(VULKAN_UTILS_ODIR)/*.o $(ENGINE_ODIR)/*.o $(TOOLS_ODIRS)
TARGET		= $(TDIR)/main

$(ODIR)/config.o: $(SDIR)/config.c
	$(GCC) -o $@ -c $^ -I $(IDIR) -I $(EDIR) $(PKGCCFLAGS)

$(ODIR)/main.o: $(SDIR)/main.c
	$(GCC) -o $@ -c $^ -I $(IDIR) -I $(EDIR) $(PKGCCFLAGS)

al: al.c
	$(GCC) -o $@ $^ $(PKGCCFLAGS) $(PKGCLIBS) -lm

$(TARGET): $(ODIRS_OBJS)
	mkdir -p $(TDIR)
	$(GPP) -o $@ $(ODIRS) -L $(LDIR) $(PKGCLIBS) $(PKGCLIBS_LOCAL) $(PKGCLIBS_THIRD_PARTY)

clean: clean_tests clean_vulkan_utils clean_tools clean_engine clean_locales clean_shaders
	rm -f $(ODIR)/*.o $(TARGET)


.PHONY:    build rebuild install uninstall all clean

build:     $(TARGET)
rebuild:   clean build
install:
uninstall:
debug:
	$(MAKE) rebuild MODE=debug
release:
	$(MAKE) rebuild MODE=release
run:
	$(TARGET)
