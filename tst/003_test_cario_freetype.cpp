#include <catch2/catch.hpp>
#include <cairo.h>
#include <cairo-ft.h>
#include <ft2build.h>
#include FT_FREETYPE_H

TEST_CASE( "003.001: String array are computed (pass)", "[cairo_freetypes:font_print]" )
{
	// Dimensions de l'image
	int width = 650;
	int height = 200;
	int result = 0;
	// Initialisation de FreeType
	FT_Library ft_library;
	if (FT_Init_FreeType(&ft_library)) {
		fprintf(stderr, "Erreur : Impossible d'initialiser FreeType\n");
		result = 1;
	}

	// Charger la police depuis un fichier local (remplace "MaPolice.ttf" par le nom de ton fichier)
	FT_Face ft_face;
	if (FT_New_Face(ft_library, "assets/fonts/BD_Cartoon_Shout.ttf", 0, &ft_face)) {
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
