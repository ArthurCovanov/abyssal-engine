/**
 * @file    png.c
 * @brief   Load PNG images via libpng into a contiguous pixel buffer.
 *
 * @details Opens the file, validates the signature, expands paletted/gray/
 *          16-bit forms toward 8-bit with alpha when needed, and returns a
 *          malloc'd row-major bitmap. Caller owns the buffer.
 *
 * @par Français
 *          Charge des images PNG via libpng dans un buffer de pixels contigu.
 *          Valide la signature, étend palette/gris/16 bits vers 8 bits avec
 *          alpha si besoin, et renvoie un bitmap row-major malloc'd.
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <stdlib.h>

#include "abyssal_engine/resources_manager/png.h"

/**
 * @brief   Decode a PNG file to an 8-bit interleaved pixel buffer.
 *
 * @par Français
 *          Décode un fichier PNG vers un buffer de pixels 8 bits entrelacés.
 *
 * @param[in]  filename  Path to read.
 * @param[out] width     Receives image width.
 * @param[out] height    Receives image height.
 * @param[out] channels  Receives channel count after expansion.
 * @return  Pixel bytes on success, NULL on any I/O or libpng error.
 */
unsigned char* load_png_image(const char* filename, int* width, int* height, int* channels)
{
	FILE* fp = fopen(filename, "rb");
	if(!fp)
	{
		fprintf(stderr, "Erreur : Impossible d'ouvrir le fichier %s\n", filename);
		return NULL;
	}

	// Lire l'en-tête PNG
	png_byte header[8];
	fread(header, 1, 8, fp);
	if(png_sig_cmp(header, 0, 8))
	{
		fprintf(stderr, "Erreur : Le fichier %s n'est pas un fichier PNG valide\n", filename);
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
