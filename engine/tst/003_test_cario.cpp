/**
 * @file    003_test_cario.cpp
 * @brief   Catch2 tests for Cairo PNG load and BGRA pixel access.
 *
 * @details Loads `res/images/tst/003.001.png` via
 *          `cairo_image_surface_create_from_png`, checks 4x4 size and
 *          samples B channel values. Built via `bld/Makefile_tests` as
 *          `003_test_cario.o` into `test.exe`. Run: `make test`.
 *          (Filename keeps the historical "cario" spelling.)
 *
 * @par Français
 *          Tests Catch2 du chargement PNG Cairo et de l'accès BGRA.
 *          Charge `res/images/tst/003.001.png`, vérifie 4x4 et le canal B.
 *          Construit via `bld/Makefile_tests` (`003_test_cario.o` /
 *          `test.exe`). Exécution : `make test`.
 *
 * @note    Abyssal Engine
 */

#include <catch2/catch_amalgamated.hpp>
#include <cairo.h>
#include <stdio.h>
#include <stdlib.h>

TEST_CASE( "003.001: Read PNG file (pass)", "[cairo:read_png]" )
{
	int result = 0;
    // Création de la surface à partir d'une image PNG
    cairo_surface_t *surface = cairo_image_surface_create_from_png("res/images/tst/003.001.png");
    if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
        fprintf(stderr, "Impossible de charger l'image.\n");
        result = 1;
    }
    else
    {
		// Récupération des dimensions de l'image
		int width = cairo_image_surface_get_width(surface);
		int height = cairo_image_surface_get_height(surface);
		REQUIRE( width == 4 );
		REQUIRE( height == 4 );

		// Obtention des données de l'image
		unsigned char *data = cairo_image_surface_get_data(surface);

		// Allocation des tableaux pour R, G, B, A
		unsigned char* R = (unsigned char*) malloc(sizeof(unsigned char) * width * height);
		unsigned char* G = (unsigned char*) malloc(sizeof(unsigned char) * width * height);
		unsigned char* B = (unsigned char*) malloc(sizeof(unsigned char) * width * height);
		unsigned char* A = (unsigned char*) malloc(sizeof(unsigned char) * width * height);

		if (R == NULL || G == NULL || B == NULL || A == NULL) {
			fprintf(stderr, "Échec de l'allocation de mémoire.\n");
			cairo_surface_destroy(surface);
			free(R); free(G); free(B); free(A); // Libération de la mémoire allouée
			result = 1;
		}
		else
		{
			// Extraction du composant B (assumant que l'image est en BGRA32)
			for (int y = 0; y < height; ++y) {
				for (int x = 0; x < width; ++x) {
					int i = (y * width + x) * 4 + 2;
					printf("[%03i]", data[i]);
				}
				printf("\n");
			}
			printf("\n");
			// Extraction du composant G (assumant que l'image est en BGRA32)
			for (int y = 0; y < height; ++y) {
				for (int x = 0; x < width; ++x) {
					int i = (y * width + x) * 4 + 1;
					printf("[%03i]", data[i]);
				}
				printf("\n");
			}
			printf("\n");
			// Extraction du composant R (assumant que l'image est en BGRA32)
			for (int y = 0; y < height; ++y) {
				for (int x = 0; x < width; ++x) {
					int i = (y * width + x) * 4 + 0;
					printf("[%03i]", data[i]);
				}
				printf("\n");
			}
			printf("\n");
			// Extraction du composant A (assumant que l'image est en BGRA32)
			for (int y = 0; y < height; ++y) {
				for (int x = 0; x < width; ++x) {
					int i = (y * width + x) * 4 + 3;
					printf("[%03i]", data[i]);
				}
				printf("\n");
			}
			printf("\n");

			// Extraction des composants B, G, R, A (assumant que l'image est en BGRA32)
			for (int y = 0; y < height; ++y) {
				for (int x = 0; x < width; ++x) {
					unsigned char *pixel = data + (y * width + x) * 4;
					B[y * width + x] = pixel[0]; // Blue
					G[y * width + x] = pixel[1]; // Green
					R[y * width + x] = pixel[2]; // Red
					A[y * width + x] = pixel[3]; // Alpha
				}
			}

			// Affichage des premières valeurs pour vérification
			//printf("Premières valeurs de R: %d, G: %d, B: %d, A: %d\n", R[0], G[0], B[0], A[0]);
			REQUIRE(B[ 0]==000);REQUIRE(B[ 1]==255);REQUIRE(B[ 2]==255);REQUIRE(B[ 3]==000);
			REQUIRE(B[ 4]==000);REQUIRE(B[ 5]==000);REQUIRE(B[ 6]==255);REQUIRE(B[ 7]==255);
			REQUIRE(B[ 8]==000);REQUIRE(B[ 9]==128);REQUIRE(B[10]==128);REQUIRE(B[11]==000);
			REQUIRE(B[12]==000);REQUIRE(B[13]==000);REQUIRE(B[14]==128);REQUIRE(B[15]==128);

			// Nettoyage
			cairo_surface_destroy(surface);
			free(R); free(G); free(B); free(A);
		}
	}
	REQUIRE( result == 0 );
}

/*TEST_CASE( "003.002: Write PNG file (pass)", "[cairo:write_png]" )
{
    // Création de la surface et du contexte de dessin
    cairo_surface_t *surface;
    cairo_t *cr;

    // Dimensions de l'image
    int width = 4, height = 4;

    // Création de la surface pour l'image PNG
    surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
    cr = cairo_create(surface);

    // Dessin d'un cercle rouge
    cairo_set_source_rgb(cr, 1.0, 0.0, 0.0); // Couleur rouge
    cairo_arc(cr, width / 2.0, height / 2.0, 100.0, 0, 2 * M_PI); // Cercle centré
    cairo_fill(cr);

    // Sauvegarde de l'image en tant que fichier PNG
    cairo_status_t status = cairo_surface_write_to_png(surface, "output.png");
    if (status != CAIRO_STATUS_SUCCESS) {
        fprintf(stderr, "Impossible d'écrire l'image PNG: %s\n", cairo_status_to_string(status));
        return 1;
    }

    // Nettoyage
    cairo_destroy(cr);
    cairo_surface_destroy(surface);

    printf("Image sauvegardée avec succès en 'output.png'\n");
    return 0;
}*/
