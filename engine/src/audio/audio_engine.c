/**
 * @file    audio_engine.c
 * @brief   OpenAL/Vorbis helpers and audio engine lifecycle stubs.
 *
 * @details Provides load_ogg (decode OGG Vorbis into an OpenAL buffer) and
 *          playSword (open default device, play a fixed res/audio clip). The
 *          AbyssalAudioEngine initialize/run/shutdown/clean path is still a
 *          stub / not implemented yet beyond logging success.
 *
 * @par Français
 *          Aides OpenAL/Vorbis et stubs de cycle de vie du moteur audio.
 *          load_ogg décode un OGG vers un buffer OpenAL ; playSword joue un
 *          clip fixe. Le cycle initialize/run/shutdown/clean reste un stub.
 *
 * @note    Abyssal Engine
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <vorbis/vorbisfile.h>
#include <AL/al.h>
#include <AL/alc.h>

#include "audio/audio_engine.h"

/**
 * @brief   Decode an OGG Vorbis file into a newly generated OpenAL buffer.
 *
 * @par Français
 *          Décode un fichier OGG Vorbis dans un buffer OpenAL nouvellement
 *          généré.
 *
 * @param[in]  filename  Path to the .ogg file.
 * @param[out] buffer    Receives the generated ALuint buffer name.
 * @return  1 on success, 0 on failure.
 *
 * @note    ov_clear closes the FILE opened for ov_open; do not fclose again.
 */
static int load_ogg(const char *filename, ALuint *buffer)
{
	FILE *file = fopen(filename, "rb");
	if (!file)
	{
		fprintf(stderr, "Erreur : impossible d'ouvrir le fichier %s\n", filename);
		return 0;
	}

	OggVorbis_File vorbisFile;
	if (ov_open(file, &vorbisFile, NULL, 0) < 0)
	{
		fprintf(stderr, "Erreur : le fichier %s n'est pas un fichier OGG Vorbis valide\n", filename);
		fclose(file);
		return 0;
	}

	vorbis_info *info = ov_info(&vorbisFile, -1);
	int channels = info->channels;
	long rate = info->rate;

	ALenum format;
	if (channels == 1)
	{
		format = AL_FORMAT_MONO16;
	} else if (channels == 2)
	{
		format = AL_FORMAT_STEREO16;
	} else
	{
		fprintf(stderr, "Erreur : format audio non pris en charge\n");
		ov_clear(&vorbisFile);
		fclose(file);
		return 0;
	}

	/* PCM accumulate: sizes are non-negative (ov_read < 0 already fails).
	 * Accumulate as size_t so realloc/memcpy stay unsigned. / tailles non négatives */
	char pcm[4096];
	size_t totalSize = 0;
	int bitStream;
	long bytesRead;
	char *data = NULL;

	do
	{
		bytesRead = ov_read(&vorbisFile, pcm, sizeof(pcm), 0, 2, 1, &bitStream);
		if (bytesRead < 0)
		{
			fprintf(stderr, "Erreur de lecture dans le fichier OGG\n");
			free(data);
			ov_clear(&vorbisFile);
			fclose(file);
			return 0;
		}

		{
			const size_t chunk = (size_t)bytesRead; /* bytesRead >= 0 here / octets lus >= 0 */
			char *grown = realloc(data, totalSize + chunk);
			if (NULL == grown && (totalSize + chunk) > 0)
			{
				fprintf(stderr, "Erreur : allocation PCM OGG\n");
				free(data);
				ov_clear(&vorbisFile);
				fclose(file);
				return 0;
			}
			data = grown;
			memcpy(data + totalSize, pcm, chunk);
			totalSize += chunk;
		}
	} while (bytesRead > 0);

	/* rate is samples/s from Vorbis (positive, fits ALsizei on this platform).
	 * totalSize is the PCM byte count (fits ALsizei for demo clips). */
	if (rate < 0 || rate > (long)0x7fffffff || totalSize > (size_t)0x7fffffff)
	{
		fprintf(stderr, "Erreur : taille/rate OGG hors limites OpenAL\n");
		free(data);
		ov_clear(&vorbisFile);
		return 0;
	}

	// Charger dans le buffer OpenAL
	alGenBuffers(1, buffer);
	alBufferData(*buffer, format, data, (ALsizei)totalSize, (ALsizei)rate);

	// Nettoyage
	free(data);
	ov_clear(&vorbisFile);
	//fclose(file); //Already closed by ov_clear(&vorbisFile);

	return 1;
}

/**
 * @brief   Open default OpenAL device and play a fixed sword OGG clip.
 *
 * @par Français
 *          Ouvre le périphérique OpenAL par défaut et joue un clip OGG d'épée
 *          en dur.
 *
 * @return  0 on success, 1 on device/load failure.
 *
 * @note    Blocks with usleep until AL_PLAYING ends; demo/synchronous only.
 * @todo    Integrate with AbyssalAudioDatas instead of local device/context.
 */
int playSword()
{
	// Initialisation d'OpenAL
	ALCdevice *device = alcOpenDevice(NULL);
	if (!device)
	{
		fprintf(stderr, "Erreur : impossible d'ouvrir le périphérique audio\n");
		return 1;
	}

	ALCcontext *context = alcCreateContext(device, NULL);
	alcMakeContextCurrent(context);

	// Charger un fichier OGG
	ALuint buffer;
	if (!load_ogg("res/audio/sounds/WEAPSwrd_Epee (ID 0129)_LS.ogg", &buffer))
	{
		fprintf(stderr, "Erreur : échec du chargement du fichier OGG\n");
		alcDestroyContext(context);
		alcCloseDevice(device);
		return 1;
	}

	// Jouer le son
	ALuint source;
	alGenSources(1, &source);
	/* alSourcei(AL_BUFFER) takes ALint; OpenAL buffer names from alGenBuffers are
	 * small positive ALuint values (well below INT_MAX). / noms de buffer positifs */
	if (buffer > (ALuint)0x7fffffff)
	{
		fprintf(stderr, "Erreur : nom de buffer OpenAL hors plage ALint\n");
		alDeleteBuffers(1, &buffer);
		alcDestroyContext(context);
		alcCloseDevice(device);
		return 1;
	}
	alSourcei(source, AL_BUFFER, (ALint)buffer);
	alSourcePlay(source);

	printf("Lecture en cours...\n");
	// Vérifier si la source joue encore
	ALint state;
	do
	{
		alGetSourcei(source, AL_SOURCE_STATE, &state);
		if (state == AL_PLAYING)
		{
			usleep(50 * 1000); // Attendre 50 milisecondes avant de vérifier à nouveau
		}
	} while (state == AL_PLAYING);

	// Nettoyage
	alDeleteSources(1, &source);
	alDeleteBuffers(1, &buffer);
	alcDestroyContext(context);
	alcCloseDevice(device);

	return 0;
}

/**
 * @brief   Initialize the audio engine (stub / not implemented yet).
 *
 * @par Français
 *          Initialise le moteur audio (stub / pas encore implémenté).
 *
 * @param[in,out] datas  Audio datas (unused).
 * @return  RETURN_SUCCESS.
 *
 * @note    Called from abyssalEnginePreInitialize with a NULL datas pointer
 *          today — real init must tolerate or stop that.
 */
static AbyssalReturnInfo abyssalAudioEngineInitialize(AbyssalAudioDatas* datas)
{
	(void)datas; /* lifecycle stub signature imposed by AudioEngineFunction / signature imposée */

	printf("Initialize AbyssalAudioEngine\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief   Run the audio engine (stub / not implemented yet).
 *
 * @par Français
 *          Exécute le moteur audio (stub / pas encore implémenté).
 *
 * @param[in,out] datas  Audio datas (unused).
 * @return  RETURN_SUCCESS.
 *
 * @note    Symbol is abyssalAudioEngineeRun (double 'e' in "Enginee").
 */
static AbyssalReturnInfo abyssalAudioEngineeRun(AbyssalAudioDatas* datas)
{
	(void)datas; /* lifecycle stub signature imposed by AudioEngineFunction / signature imposée */

	//printf("Run AbyssalAudioEngine\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief   Shut down the audio engine (stub / not implemented yet).
 *
 * @par Français
 *          Arrête le moteur audio (stub / pas encore implémenté).
 *
 * @param[in,out] datas  Audio datas (unused).
 * @return  RETURN_SUCCESS.
 */
static AbyssalReturnInfo abyssalAudioEngineShutdown(AbyssalAudioDatas* datas)
{
	(void)datas; /* lifecycle stub signature imposed by AudioEngineFunction / signature imposée */

	printf("Shutdown AbyssalAudioEngine\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief   Clean the audio engine (stub / not implemented yet).
 *
 * @par Français
 *          Nettoie le moteur audio (stub / pas encore implémenté).
 *
 * @param[in,out] datas  Audio datas (unused).
 * @return  RETURN_SUCCESS.
 */
static AbyssalReturnInfo abyssalAudioEngineClean(AbyssalAudioDatas* datas)
{
	(void)datas; /* lifecycle stub signature imposed by AudioEngineFunction / signature imposée */

	printf("Clean AbyssalAudioEngine\n");

	return CREATE_RETURN_INFO(RETURN_SUCCESS);
}

/**
 * @brief   Create the audio engine vtable and attach it to datas.
 *
 * @par Français
 *          Crée la vtable du moteur audio et l'attache à datas.
 *
 * @param[in,out] datas  Destination audio datas.
 * @return  Wired AbyssalAudioEngine by value.
 */
AbyssalAudioEngine abyssalAudioEngineCreation(AbyssalAudioDatas* datas)
{
	AbyssalAudioEngine audioEngine;

	audioEngine.initialize = abyssalAudioEngineInitialize;
	audioEngine.run = abyssalAudioEngineeRun;
	audioEngine.shutdown = abyssalAudioEngineShutdown;
	audioEngine.clean = abyssalAudioEngineClean;
	audioEngine.play_sound = playSword;

	datas->audioEngine = audioEngine;

	return audioEngine;
}