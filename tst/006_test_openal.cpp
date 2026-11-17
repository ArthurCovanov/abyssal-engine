/**
 * @file    006_test_openal.cpp
 * @brief   OpenAL sine-scale experiment written as a Catch2-style case.
 *
 * @details Synthesizes Do–Re–Mi–Fa–Sol–La–Si tones with OpenAL and plays
 *          them for seven seconds. Uses `TEST_CASE`/`REQUIRE` but does not
 *          include Catch2 headers and is not listed in `bld/Makefile_tests`
 *          (unlike `al.c` -> `al.exe`). Treat as a standalone experiment.
 *
 * @par Français
 *          Expérience OpenAL (gamme Do–Si en sinusoïdes) au format
 *          TEST_CASE, sans include Catch2 et hors `bld/Makefile_tests`
 *          (contrairement à `al.c` -> `al.exe`). Expérience autonome.
 *
 * @note    Abyssal Engine
 *
 * @warning Missing `#include <catch2/...>` while using TEST_CASE/REQUIRE.
 * @warning `return -1` inside TEST_CASE is not valid Catch usage.
 * @warning Include Catch2 manquant ; `return -1` invalide dans un TEST_CASE.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <AL/al.h>
#include <AL/alc.h>
#include <math.h>
#include <unistd.h>  // Pour la fonction sleep sous Unix/Linux/MacOS

#ifdef _WIN32
#include <Windows.h>
#define sleep(x) Sleep(1000 * (x))  // Windows utilise Sleep en millisecondes
#endif

/**
 * @brief   Print OpenAL device names from a nul-separated device list.
 *
 * @par Français
 *          Affiche les noms de périphériques OpenAL (liste séparée par \0).
 *
 * @param[in] devices  ALC device specifier string list.
 */
void list_audio_devices(const ALCchar *devices)
{
	const ALCchar *device = devices, *next = devices + 1;
	while (device && *device != '\0' && next && *next != '\0')
	{
		printf("Device: %s\n", device);
		size_t len = strlen(device);
		device += (len + 1);
		next += (len + 2);
	}
}

TEST_CASE( "005.001: Do Re Mi Fa Sol La Si", "[openal:EFGABCD]" )
{
	int result = 0;
	
	printf("Initialisation d'OpenAL\n");
	// Initialisation d'OpenAL
	ALCdevice *device;
	ALCcontext *context;

	// Liste des périphériques de sortie audio disponibles
	const ALCchar *deviceList = alcGetString(NULL, ALC_DEVICE_SPECIFIER);
	printf("Liste des périphériques audio disponibles :\n");
	list_audio_devices(deviceList);

	// Ouvrir le périphérique par défaut
	device = alcOpenDevice(NULL);
	if (!device)
	{
		fprintf(stderr, "Impossible d'ouvrir le périphérique audio.\n");
		return -1;
	}

	// Créer un contexte
	context = alcCreateContext(device, NULL);
	if (!alcMakeContextCurrent(context))
	{
		fprintf(stderr, "Impossible de créer un contexte audio.\n");
		return -1;
	}

	// Générer une source audio
	ALuint source;
	alGenSources(1, &source);
	alSourcef(source, AL_PITCH, 1);
	alSourcef(source, AL_GAIN, 1);
	alSource3f(source, AL_POSITION, 0, 0, 0);
	alSource3f(source, AL_VELOCITY, 0, 0, 0);
	alSourcei(source, AL_LOOPING, AL_FALSE);

	// Générer un tampon audio pour un son "bip"
	ALuint buffer;
	alGenBuffers(1, &buffer);

	// Définir les paramètres du bip
	const float freq_do  = 261.63f;
	const float freq_re  = 293.66f;
	const float freq_mi  = 329.63f;
	const float freq_fa  = 349.23f;
	const float freq_sol = 392.00f;
	const float freq_la  = 440.00f;
	const float freq_si  = 493.88f;

	const int sample_rate = 44100;
	const int duration = 7;  // Durée du bip en secondes
	const int samples = sample_rate * duration;
	short *data = malloc(samples * sizeof(short));
	for (int i = 0; i < sample_rate; i++)
		data[i + 0 * sample_rate] = 32760 * sin((2.f * 3.14159f * freq_do ) / sample_rate * i);
	for (int i = 0; i < sample_rate; i++)
		data[i + 1 * sample_rate] = 32760 * sin((2.f * 3.14159f * freq_re ) / sample_rate * i);
	for (int i = 0; i < sample_rate; i++)
		data[i + 2 * sample_rate] = 32760 * sin((2.f * 3.14159f * freq_mi ) / sample_rate * i);
	for (int i = 0; i < sample_rate; i++)
		data[i + 3 * sample_rate] = 32760 * sin((2.f * 3.14159f * freq_fa ) / sample_rate * i);
	for (int i = 0; i < sample_rate; i++)
		data[i + 4 * sample_rate] = 32760 * sin((2.f * 3.14159f * freq_sol) / sample_rate * i);
	for (int i = 0; i < sample_rate; i++)
		data[i + 5 * sample_rate] = 32760 * sin((2.f * 3.14159f * freq_la ) / sample_rate * i);
	for (int i = 0; i < sample_rate; i++)
		data[i + 6 * sample_rate] = 32760 * sin((2.f * 3.14159f * freq_si ) / sample_rate * i);

	/*for (int i = 0; i < sample_rate; i++)
		data[i + 0 * sample_rate] = 32760 * sin((2.f * 3.14159f * (freq_do + (((i+1)/sample_rate) * (freq_re - freq_do ))) ) / sample_rate * i);
	for (int i = 0; i < sample_rate; i++)
		data[i + 1 * sample_rate] = 32760 * sin((2.f * 3.14159f * (freq_re + (((i+1)/sample_rate) * (freq_mi - freq_re )))) / sample_rate * i);
	for (int i = 0; i < sample_rate; i++)
		data[i + 2 * sample_rate] = 32760 * sin((2.f * 3.14159f * (freq_mi + (((i+1)/sample_rate) * (freq_fa - freq_mi )))) / sample_rate * i);
	for (int i = 0; i < sample_rate; i++)
		data[i + 3 * sample_rate] = 32760 * sin((2.f * 3.14159f * (freq_fa + (((i+1)/sample_rate) * (freq_sol- freq_fa )))) / sample_rate * i);
	for (int i = 0; i < sample_rate; i++)
		data[i + 4 * sample_rate] = 32760 * sin((2.f * 3.14159f * (freq_sol+ (((i+1)/sample_rate) * (freq_la - freq_sol)))) / sample_rate * i);
	for (int i = 0; i < sample_rate; i++)
		data[i + 5 * sample_rate] = 32760 * sin((2.f * 3.14159f * (freq_la + (((i+1)/sample_rate) * (freq_si - freq_la )))) / sample_rate * i);
	for (int i = 0; i < sample_rate; i++)
		data[i + 6 * sample_rate] = 32760 * sin((2.f * 3.14159f * (freq_si )) / sample_rate * i);*/

	float percent = 1.0f;
	float freq = 0.0f;

	/*for (int i = 0; i < sample_rate; i++)
	{
		percent = ((float)i) /(sample_rate-1);
		freq = freq_do + ((freq_re - freq_do ) * percent);
		//printf("%f : %f\n", percent, freq);
		data[i + 0 * sample_rate] = 32760 * sin(((2.f * 3.14159f) * freq) * percent);
	}
	for (int i = 0; i < sample_rate; i++)
	{
		percent = ((float)i) /(sample_rate-1);
		freq = freq_re + ((freq_mi - freq_re ) * percent);
		//printf("%f : %f\n", percent, freq);
		data[i + 1 * sample_rate] = 32760 * sin(((2.f * 3.14159f) * freq) * percent);
	}
	for (int i = 0; i < sample_rate; i++)
	{
		percent = ((float)i) /(sample_rate-1);
		freq = freq_mi + ((freq_fa - freq_mi ) * percent);
		//printf("%f : %f\n", percent, freq);
		data[i + 2 * sample_rate] = 32760 * sin(((2.f * 3.14159f) * freq) * percent);
	}
	for (int i = 0; i < sample_rate; i++)
	{
		percent = ((float)i) /(sample_rate-1);
		freq = freq_fa + ((freq_sol- freq_fa ) * percent);
		//printf("%f : %f\n", percent, freq);
		data[i + 3 * sample_rate] = 32760 * sin(((2.f * 3.14159f) * freq) * percent);
	}
	for (int i = 0; i < sample_rate; i++)
	{
		percent = ((float)i) /(sample_rate-1);
		freq = freq_sol+ ((freq_la - freq_sol) * percent);
		//printf("%f : %f\n", percent, freq);
		data[i + 4 * sample_rate] = 32760 * sin(((2.f * 3.14159f) * freq) * percent);
	}
	for (int i = 0; i < sample_rate; i++)
	{
		percent = ((float)i) /(sample_rate-1);
		freq = freq_la + ((freq_si - freq_la ) * percent);
		//printf("%f : %f\n", percent, freq);
		data[i + 5 * sample_rate] = 32760 * sin(((2.f * 3.14159f) * freq) * percent);
	}
	for (int i = 0; i < sample_rate; i++)
	{
		percent = i /(sample_rate-1);
		data[i + 6 * sample_rate] = 32760 * sin((2.f * 3.14159f) * freq_si * percent);
	}*/

	// Charger les données dans le tampon
	alBufferData(buffer, AL_FORMAT_MONO16, data, samples * sizeof(short), sample_rate);
	alSourcei(source, AL_BUFFER, buffer);

	// Jouer le son
	alSourcePlay(source);
	printf("Lecture du bip...\n");
	sleep(7);  // Attendre la fin de la lecture

	// Libérer les ressources
	alDeleteSources(1, &source);
	alDeleteBuffers(1, &buffer);
	alcMakeContextCurrent(NULL);
	alcDestroyContext(context);
	alcCloseDevice(device);
	free(data);

	printf("Fin du programme.\n");
	

	REQUIRE( result == 0 );
}
