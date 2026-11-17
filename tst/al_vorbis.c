/**
 * @file    al_vorbis.c
 * @brief   Standalone OpenAL + libvorbis OGG playback experiment.
 *
 * @details Loads an OGG Vorbis file into an OpenAL buffer (`load_ogg`) and
 *          plays it to completion. Not referenced by `bld/Makefile_tests`
 *          (no build rule observed) — standalone experiment. Typical
 *          manual build would link OpenAL and vorbisfile.
 *
 * @par Français
 *          Expérience OpenAL + libvorbis : charge et joue un OGG.
 *          Absent de `bld/Makefile_tests` — expérience autonome.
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

/**
 * @brief   Decode an Ogg Vorbis file into a new OpenAL buffer.
 *
 * @par Français
 *          Décode un fichier Ogg Vorbis dans un nouveau buffer OpenAL.
 *
 * @param[in]  filename  Path to the .ogg file.
 * @param[out] buffer    Receives the generated ALuint buffer name.
 * @return  1 on success, 0 on failure.
 *
 * @warning `ov_clear` already closes the FILE*; the trailing `fclose` is
 *          commented out intentionally — do not double-close.
 * @warning `ov_clear` ferme déjà le FILE* ; le `fclose` final est commenté.
 */
int load_ogg(const char *filename, ALuint *buffer)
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

	// Lire les données PCM
	char pcm[4096];
	long totalSize = 0;
	int bitStream;
	long bytesRead;
	char *data = NULL;

	do
	{
		bytesRead = ov_read(&vorbisFile, pcm, sizeof(pcm), 0, 2, 1, &bitStream);
		if (bytesRead < 0)
		{
			fprintf(stderr, "Erreur de lecture dans le fichier OGG\n");
			ov_clear(&vorbisFile);
			fclose(file);
			return 0;
		}

		data = realloc(data, totalSize + bytesRead);
		memcpy(data + totalSize, pcm, bytesRead);
		totalSize += bytesRead;
	} while (bytesRead > 0);

	// Charger dans le buffer OpenAL
	alGenBuffers(1, buffer);
	alBufferData(*buffer, format, data, totalSize, rate);

	// Nettoyage
	free(data);
	ov_clear(&vorbisFile);
	//fclose(file);

	return 1;
}

/**
 * @brief   Play a sample OGG sword sound through OpenAL until finished.
 *
 * @par Français
 *          Joue un sample OGG d'épée via OpenAL jusqu'à la fin.
 *
 * @return  0 on success, 1 on init/load failure.
 */
int main()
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
	alSourcei(source, AL_BUFFER, buffer);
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

	// Libérer les ressources une fois la lecture terminée
	alSourceStop(source);
	//getchar(); // Attendre une entrée utilisateur pour arrêter

	// Nettoyage
	alDeleteSources(1, &source);
	alDeleteBuffers(1, &buffer);
	alcDestroyContext(context);
	alcCloseDevice(device);

	return 0;
}
