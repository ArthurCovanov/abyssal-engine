# Détecter l'OS
UNAME_S := $(shell uname -s)

CC  = gcc
PP  = g++
CMP = #$(CXX)
CAR = ar


#CFLAGS   = -O2 -g -m64 -Wall -fmessage-length=0
CFLAGS   = -O0 -g -m64 -Wall -fmessage-length=0 -DNDEBUG
CPPFLAGS = $(CFLAGS) -std=c++11

PKGCCFLAGS = `pkg-config --dont-define-prefix --cflags glfw3 vulkan gtk4 openal`
PKGPPFLAGS = ${PKGCCFLAGS}
PKGPPFLAGS = `pkg-config --dont-define-prefix --cflags glfw3 vulkan gtk4`
#PKGCLIBS   = `pkg-config --dont-define-prefix --libs glfw3 vulkan gtk4 x11`

ifeq ($(UNAME_S), Linux)
	PKGCLIBS   = `pkg-config --dont-define-prefix --libs glfw3 vulkan gtk4 openal vorbis ogg vorbisfile cairo freetype2 x11` -lfontconfig
else
	PKGCLIBS   = `pkg-config --dont-define-prefix --libs glfw3 vulkan gtk4 openal vorbis ogg vorbisfile cairo freetype2`     -lfontconfig -lgdi32 -lintl
endif
#else ifeq ($(UNAME_S), Darwin)
#	PKGCLIBS   = `pkg-config --dont-define-prefix --libs glfw3 vulkan gtk4` # pour macOS, pas besoin de X11 normalement
#else ifeq ($(OS), Windows_NT)
#	PKGCLIBS   = `pkg-config --dont-define-prefix --libs glfw3 vulkan gtk4` # Pas de X11 sous Windows
#endif

ARFLAGS = rcs

GCC	= $(CC) $(CFLAGS)
GPP	= $(PP) $(CPPFLAGS)
AR = $(CAR) $(ARFLAGS)


SDIR	= src
IDIR	= inc
LDIR	= lib
ODIR	= obj
TDIR	= bin


include build/Makefile_c_utils
include build/Makefile_vulkan_utils
include build/Makefile_locales
include build/Makefile_launcher
include build/Makefile_shaders
include build/Makefile_engine
include build/Makefile_tests


OBJS		= main.o config.o locales shaders
ODIRS_OBJS	= $(OBJS) $(C_UTILS_OBJS) $(LAUNCHER_OBJS) $(VULKAN_UTILS_OBJS) $(ENGINE_OBJS)

ODIRS		= $(ODIR)/*.o $(C_UTILS_ODIR)/*.o $(VULKAN_UTILS_ODIR)/*.o $(LAUNCHER_ODIR)/*.o $(ENGINE_ODIR)/*.o
TARGET		= $(TDIR)/main


config.o: $(SDIR)/config.c
	$(GCC) -o $(ODIR)/$@ -c $^ -I $(IDIR)

main.o: $(SDIR)/main.c
	$(GCC) -o $(ODIR)/$@ -c $^ -I $(IDIR) $(PKGCCFLAGS)

al: al.c
	$(GCC) -o $@ $^ $(PKGCCFLAGS) $(PKGCLIBS) -lm

$(TARGET): $(ODIRS_OBJS)
	mkdir -p $(TDIR)
	$(GPP) -o $@ $(ODIRS) -L $(LDIR) $(PKGCLIBS)

install:	$(TARGET)

clean: clean_tests clean_c_utils clean_vulkan_utils clean_launcher clean_engine clean_locales clean_shaders
	rm -f $(ODIR)/*.o $(TARGET)

all:		clean install
Debug:		clean $(TARGET)
Release:	clean $(TARGET)
