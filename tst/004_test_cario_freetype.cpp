/**
 * @file    004_test_cario_freetype.cpp
 * @brief   Catch2 tests for Cairo + FreeType + HarfBuzz text rendering.
 *
 * @details Renders sample strings with FreeType face
 *          `res/fonts/BD_Cartoon_Shout.ttf` through Cairo, with and without
 *          HarfBuzz shaping, writing PNGs under `tst/`. Built via
 *          `bld/Makefile_tests` as `004_test_cario_freetype.o` into
 *          `test.exe`. Run: `make test`.
 *
 * @par Français
 *          Tests Catch2 du rendu texte Cairo + FreeType + HarfBuzz.
 *          Utilise `res/fonts/BD_Cartoon_Shout.ttf` et écrit des PNG sous
 *          `tst/`. Construit via `bld/Makefile_tests`
 *          (`004_test_cario_freetype.o` / `test.exe`). Exécution :
 *          `make test`.
 *
 * @note    Abyssal Engine
 */

#include <catch2/catch_amalgamated.hpp>
#include <cairo.h>
#include <cairo-ft.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <hb.h>
#include <hb-ft.h>


TEST_CASE( "004.001: String array are computed (pass)", "[cairo_freetypes:font_print]" )
{
	int result = 0;
	// Dimensions de l'image
	int width = 650;
	int height = 200;
	// Initialisation de FreeType
	FT_Library ft_library;
	if (FT_Init_FreeType(&ft_library)) {
		fprintf(stderr, "Erreur : Impossible d'initialiser FreeType\n");
		result = 1;
	}

	// Charger la police depuis un fichier local (remplace "MaPolice.ttf" par le nom de ton fichier)
	FT_Face ft_face;
	if (FT_New_Face(ft_library, "res/fonts/BD_Cartoon_Shout.ttf", 0, &ft_face)) {
		fprintf(stderr, "Erreur : Impossible de charger la police\n");
		FT_Done_FreeType(ft_library);
		result = 1;
	}
	//list_available_fonts();

	// Définir la taille de la police en points (par exemple, 24 points)
	FT_Set_Pixel_Sizes(ft_face, 0, 24);

	// Créer une surface Cairo pour le rendu PNG
	cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
	cairo_t *cr = cairo_create(surface);
	cairo_set_source_rgb(cr, 1.0, 1.0, 1.0); // Blanc
	cairo_paint(cr);

	// Appliquer la police FreeType à Cairo
	cairo_font_face_t *cairo_ft_face = cairo_ft_font_face_create_for_ft_face(ft_face, 0);
	cairo_set_font_face(cr, cairo_ft_face);
	cairo_set_font_size(cr, 24);

	// Positionner et dessiner le texte
	cairo_set_source_rgb(cr, 0, 0, 0); // Noir pour le texte
	cairo_move_to(cr, 50, 100); // Position du texte dans l'image
	cairo_show_text(cr, "Bonjour avec FreeType et Cairo !");

	// Sauvegarde de la surface dans un fichier PNG
	cairo_surface_write_to_png(surface, "tst/TEST.png");

	// Libérer les ressources
	cairo_font_face_destroy(cairo_ft_face);
	cairo_destroy(cr);
	cairo_surface_destroy(surface);
	FT_Done_Face(ft_face);
	FT_Done_FreeType(ft_library);

	REQUIRE( result == 0 );
}

TEST_CASE( "004.002: Harfbuzz test", "[cairo_freetypes:harfbuzz]" )
{
	int result = 0;
    // Dimensions de l'image
    int width = 650;
    int height = 200;

    // Initialisation de FreeType
    FT_Library ft_library;
    if (FT_Init_FreeType(&ft_library)) {
        fprintf(stderr, "Erreur : Impossible d'initialiser FreeType\n");
		result = 1;
    }

    // Charger la police depuis un fichier local
    FT_Face ft_face;
    if (FT_New_Face(ft_library, "res/fonts/BD_Cartoon_Shout.ttf", 0, &ft_face)) {
        fprintf(stderr, "Erreur : Impossible de charger la police\n");
        FT_Done_FreeType(ft_library);
		result = 1;
    }

    // Définir la taille de la police
    FT_Set_Pixel_Sizes(ft_face, 0, 24);

    // Créer une surface Cairo pour le rendu PNG
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
    cairo_t *cr = cairo_create(surface);

    // Fond blanc
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_paint(cr);

    // Appliquer la police FreeType à Cairo
    cairo_font_face_t *cairo_ft_face = cairo_ft_font_face_create_for_ft_face(ft_face, 0);
    cairo_set_font_face(cr, cairo_ft_face);
    cairo_set_font_size(cr, 24);

    // Initialisation de Harfbuzz
    hb_font_t *hb_font = hb_ft_font_create(ft_face, NULL);
    hb_buffer_t *hb_buffer = hb_buffer_create();
    hb_buffer_add_utf8(hb_buffer, "Bonjour avec Harfbuzz, FreeType et Cairo!", -1, 0, -1);
    hb_buffer_guess_segment_properties(hb_buffer);

    // Mise en forme des glyphes avec Harfbuzz
    hb_shape(hb_font, hb_buffer, NULL, 0);

    // Obtenir les informations sur les glyphes
    unsigned int glyph_count;
    hb_glyph_info_t *glyph_info = hb_buffer_get_glyph_infos(hb_buffer, &glyph_count);
    hb_glyph_position_t *glyph_pos = hb_buffer_get_glyph_positions(hb_buffer, &glyph_count);

    // Position initiale pour le texte
	cairo_set_source_rgb(cr, 0, 0, 0); // Noir pour le texte
    double x = 50, y = 110;

    // Boucle pour dessiner chaque glyphe
    for (unsigned int i = 0; i < glyph_count; i++) {
        // Positionner le glyphe
        cairo_glyph_t cg;
        cg.index = glyph_info[i].codepoint;
        cg.x = x + glyph_pos[i].x_offset / 64.0;
        cg.y = y - glyph_pos[i].y_offset / 64.0;

        // Dessiner le glyphe
        cairo_glyph_path(cr, &cg, 1);
        cairo_fill(cr);

        // Avancer la position pour le prochain glyphe
        x += glyph_pos[i].x_advance / 64.0;
        y += glyph_pos[i].y_advance / 64.0;
    }

    // Sauvegarde de la surface dans un fichier PNG
    cairo_surface_write_to_png(surface, "tst/Harfbuzz.png");

    // Libérer les ressources
    hb_buffer_destroy(hb_buffer);
    hb_font_destroy(hb_font);
    cairo_font_face_destroy(cairo_ft_face);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    FT_Done_Face(ft_face);
    FT_Done_FreeType(ft_library);


	REQUIRE( result == 0 );
}

TEST_CASE( "004.003: Harfbuzz resize", "[cairo_freetypes:harfbuzz_resize]" )
{
	int result = 0;
    // Dimensions de l'image

    // Initialisation de FreeType
    FT_Library ft_library;
    if (FT_Init_FreeType(&ft_library)) {
        fprintf(stderr, "Erreur : Impossible d'initialiser FreeType\n");
		result = 1;
    }

    // Charger la police depuis un fichier local
    FT_Face ft_face;
    if (FT_New_Face(ft_library, "res/fonts/BD_Cartoon_Shout.ttf", 0, &ft_face)) {
        fprintf(stderr, "Erreur : Impossible de charger la police\n");
        FT_Done_FreeType(ft_library);
		result = 1;
    }

    // Définir la taille de la police
    FT_Set_Pixel_Sizes(ft_face, 0, 24);

    // Initialisation de Harfbuzz
    hb_font_t *hb_font = hb_ft_font_create(ft_face, NULL);
    hb_buffer_t *hb_buffer = hb_buffer_create();
    hb_buffer_add_utf8(hb_buffer, "Bonjour avec un texte vachement plus long que\nHarfbuzz, FreeType et Cairo!", -1, 0, -1);
    hb_buffer_guess_segment_properties(hb_buffer);

    // Mise en forme des glyphes avec Harfbuzz
    hb_shape(hb_font, hb_buffer, NULL, 0);

    // Obtenir les informations sur les glyphes
    unsigned int glyph_count;
    hb_glyph_info_t *glyph_info = hb_buffer_get_glyph_infos(hb_buffer, &glyph_count);
    hb_glyph_position_t *glyph_pos = hb_buffer_get_glyph_positions(hb_buffer, &glyph_count);

    // Calculer la largeur totale du texte en pixels
    double text_width = 0;
    for (unsigned int i = 0; i < glyph_count; i++) {
        text_width += glyph_pos[i].x_advance / 64.0; // Division par 64 pour passer des unités Harfbuzz à pixels
    }

    // Définir la hauteur fixe de l'image et un padding
    int padding = 20;
    int height = 100;
    int width = (int)(text_width + 2 * padding);

    // Créer une surface Cairo pour le rendu PNG avec la largeur ajustée
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
    cairo_t *cr = cairo_create(surface);

    // Fond blanc
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_paint(cr);

    // Appliquer la police FreeType à Cairo
    cairo_font_face_t *cairo_ft_face = cairo_ft_font_face_create_for_ft_face(ft_face, 0);
    cairo_set_font_face(cr, cairo_ft_face);
    cairo_set_font_size(cr, 24);

    // Position de départ avec le padding
	cairo_set_source_rgb(cr, 0, 0, 0); // Noir pour le texte
    double x = padding, y = 60; // y = 60 pour un positionnement vertical central approximatif

    // Boucle pour dessiner chaque glyphe
    for (unsigned int i = 0; i < glyph_count; i++) {
        cairo_glyph_t cg;
        cg.index = glyph_info[i].codepoint;
        cg.x = x + glyph_pos[i].x_offset / 64.0;
        cg.y = y - glyph_pos[i].y_offset / 64.0;

        // Dessiner le glyphe
        cairo_glyph_path(cr, &cg, 1);
        cairo_fill(cr);

        // Avancer la position pour le prochain glyphe
        x += glyph_pos[i].x_advance / 64.0;
        y += glyph_pos[i].y_advance / 64.0;
    }

    // Sauvegarde de la surface dans un fichier PNG
    cairo_surface_write_to_png(surface, "tst/Harfbuzz_resize.png");

    // Libérer les ressources
    hb_buffer_destroy(hb_buffer);
    hb_font_destroy(hb_font);
    cairo_font_face_destroy(cairo_ft_face);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    FT_Done_Face(ft_face);
    FT_Done_FreeType(ft_library);


	REQUIRE( result == 0 );
}
