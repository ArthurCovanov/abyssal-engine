# Abyssal Engine



# MSYS2 - UCRT64 (Windows)

## Requirement

pacman -Syu

pacman -S make mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-gdb mingw-w64-ucrt-x86_64-binutils pkg-config mingw-w64-ucrt-x86_64-glslang \
  mingw-w64-ucrt-x86_64-glfw \
  mingw-w64-ucrt-x86_64-vulkan-headers \
  mingw-w64-ucrt-x86_64-vulkan-loader \
  mingw-w64-ucrt-x86_64-gtk4 \
  mingw-w64-ucrt-x86_64-openal \
  mingw-w64-ucrt-x86_64-libvorbis \
  mingw-w64-ucrt-x86_64-libogg \
  mingw-w64-ucrt-x86_64-cairo \
  mingw-w64-ucrt-x86_64-freetype \
  mingw-w64-ucrt-x86_64-pkgconf \
  mingw-w64-ucrt-x86_64-vulkan-validation-layers

## Packaging

ldd bin/main.exe | grep -i '/ucrt64/' | awk '{print $3}' | sort -u | xargs -I{} cp -v {} bin/

