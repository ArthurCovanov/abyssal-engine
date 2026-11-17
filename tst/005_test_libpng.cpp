/**
 * @file    005_test_libpng.cpp
 * @brief   Catch2 tests for libpng image loading.
 *
 * @details Implements `load_png_image` (libpng read path with expand-to-
 *          RGBA) and a TEST_CASE that loads `res/images/tst/005.001.png`
 *          expecting 4x4 RGBA. Built via `bld/Makefile_tests` as
 *          `005_test_libpng.o` into `test.exe`. Run: `make test`.
 *
 * @par Français
 *          Tests Catch2 du chargement d'images libpng. Fournit
 *          `load_png_image` et un TEST_CASE sur
 *          `res/images/tst/005.001.png` (4x4 RGBA). Construit via
 *          `bld/Makefile_tests` (`005_test_libpng.o` / `test.exe`).
 *          Exécution : `make test`.
 *
 * @note    Abyssal Engine
 */

#include <catch2/catch_amalgamated.hpp>
#include <stdio.h>
#include <stdlib.h>
#include <png.h>

/**
 * @brief   Load a PNG file as 8-bit RGBA pixel buffer via libpng.
 *
 * @par Français
 *          Charge un PNG en tampon pixels RGBA 8 bits via libpng.
 *
 * @param[in]  file_name Path to the PNG file.
 * @param[out] width     Image width in pixels.
 * @param[out] height    Image height in pixels.
 * @param[out] channels  Channel count after conversion (typically 4).
 * @return  Heap-allocated pixel buffer (caller frees), or NULL on error.
 */
unsigned char* load_png_image(const char* file_name, int* width, int* height, int* channels)
{
	FILE* fp = fopen(file_name, "rb");
	if(!fp)
	{
		fprintf(stderr, "Erreur : Impossible d'ouvrir le fichier %s\n", file_name);
		return NULL;
	}

	// Lire l'en-tête PNG
	png_byte header[8];
	fread(header, 1, 8, fp);
	if(png_sig_cmp(header, 0, 8))
	{
		fprintf(stderr, "Erreur : Le fichier %s n'est pas un fichier PNG valide\n", file_name);
		fclose(fp);
		return NULL;
	}

	// Créer des structures de lecture PNG
	png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
	if(!png)
	{
		fprintf(stderr, "Erreur : Impossible de créer la structure PNG\n");
		fclose(fp);
		return NULL;
	}

	png_infop info = png_create_info_struct(png);
	if(!info)
	{
		fprintf(stderr, "Erreur : Impossible de créer la structure d'informations PNG\n");
		png_destroy_read_struct(&png, NULL, NULL);
		fclose(fp);
		return NULL;
	}

	if(setjmp(png_jmpbuf(png)))
	{
		fprintf(stderr, "Erreur : Erreur lors de la lecture du fichier PNG\n");
		png_destroy_read_struct(&png, &info, NULL);
		fclose(fp);
		return NULL;
	}

	png_init_io(png, fp);
	png_set_sig_bytes(png, 8);
	png_read_info(png, info);

	*width = png_get_image_width(png, info);
	*height = png_get_image_height(png, info);
	png_byte color_type = png_get_color_type(png, info);
	png_byte bit_depth = png_get_bit_depth(png, info);

	// Conversion en format 8 bits RGBA si nécessaire
	if(bit_depth == 16)
	{
		png_set_strip_16(png);
	}
	if(color_type == PNG_COLOR_TYPE_PALETTE)
	{
		png_set_palette_to_rgb(png);
	}
	if(color_type == PNG_COLOR_TYPE_GRAY && bit_depth < 8)
	{
		png_set_expand_gray_1_2_4_to_8(png);
	}
	if(png_get_valid(png, info, PNG_INFO_tRNS))
	{
		png_set_tRNS_to_alpha(png);
	}
	if(color_type == PNG_COLOR_TYPE_RGB || color_type == PNG_COLOR_TYPE_GRAY)
	{
		png_set_add_alpha(png, 0xFF, PNG_FILLER_AFTER);
	}

	png_read_update_info(png, info);

	*channels = png_get_channels(png, info);
	int rowbytes = png_get_rowbytes(png, info);

	unsigned char* data = (unsigned char*)malloc((*height) * rowbytes);
	if(!data)
	{
		fprintf(stderr, "Erreur : Allocation mémoire échouée\n");
		png_destroy_read_struct(&png, &info, NULL);
		fclose(fp);
		return NULL;
	}

	png_bytep* row_pointers = (png_bytep*)malloc(sizeof(png_bytep) * (*height));
	for (int y = 0; y < *height; y++)
	{
		row_pointers[y] = data + y * rowbytes;
	}

	png_read_image(png, row_pointers);
	png_read_end(png, NULL);

	free(row_pointers);
	png_destroy_read_struct(&png, &info, NULL);
	fclose(fp);

	return data;
}

TEST_CASE( "005.001: Read PNG file (pass)", "[libpng:read_png]" )
{
	int result = 0;

	const char* filename = "res/images/tst/005.001.png";
	int width, height, channels;
	unsigned char* data = load_png_image(filename, &width, &height, &channels);

	if (data)
	{
		printf("Image chargée : %s\n", filename);
		printf("Dimensions : %dx%d\n", width, height);
		REQUIRE( width == 4 );
		REQUIRE( height == 4 );
		printf("Canaux : %d\n", channels);
		REQUIRE( channels == 4 );

		/*// Exemple : Accès aux pixels (RGBA)
		for (int y = 0; y < height; y++)
		{
			for (int x = 0; x < width; x++)
			{
				unsigned char* pixel = data + (y * width + x) * channels;
				printf("Pixel [%d, %d] : R=%d, G=%d, B=%d, A=%d\n",
					x, y, pixel[0], pixel[1], pixel[2], pixel[3]);
			}
		}*/

		for (int y = 0; y < height; y++)
		{
			for (int x = 0; x < width; x++)
			{
				unsigned char* pixel = data + (y * width + x) * channels;
				printf("[%03i]", pixel[0]);
			}
				printf("\n");
		}
		printf("\n");
		for (int y = 0; y < height; y++)
		{
			for (int x = 0; x < width; x++)
			{
				unsigned char* pixel = data + (y * width + x) * channels;
				printf("[%03i]", pixel[1]);
			}
				printf("\n");
		}
		printf("\n");
		for (int y = 0; y < height; y++)
		{
			for (int x = 0; x < width; x++)
			{
				unsigned char* pixel = data + (y * width + x) * channels;
				printf("[%03i]", pixel[2]);
			}
				printf("\n");
		}
		printf("\n");
		for (int y = 0; y < height; y++)
		{
			for (int x = 0; x < width; x++)
			{
				unsigned char* pixel = data + (y * width + x) * channels;
				printf("[%03i]", pixel[3]);
			}
				printf("\n");
		}
		printf("\n");

		free(data);
	}
	REQUIRE( result == 0 );
}
