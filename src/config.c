#include <libintl.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "inih-r58/ini.h"
#include "config.h"
#include "c_utils.h"

#define _(String) gettext(String)

#define MATCH(s, n) strcmp(section, s) == 0 && strcmp(name, n) == 0

int handler(void* user, const char* section, const char* name, const char* value)
{
	config_t* config = (config_t*)user;
	if (MATCH("app", "version"))
		config->version = strdup(value);
	if (MATCH("app", "debug"))
		config->debug = atoi(value);
	if (MATCH("fonts", "launcher_font_path"))
		config->launcher_font_path = strdup(value);
	if (MATCH("fonts", "launcher_font"))
		config->launcher_font = strdup(value);
	if (MATCH("fonts", "launcher_main_window_font_path"))
		config->launcher_main_window_font_path = strdup(value);
	if (MATCH("fonts", "launcher_main_window_font"))
		config->launcher_main_window_font = strdup(value);
	if (MATCH("graphics", "gpu"))
		config->gpu = strdup(value);
	if (MATCH("graphics", "gpu_calculation"))
		config->gpu_calculation = atoi(value);
	if (MATCH("locales", "lang"))
		config->lang = strdup(value);
	if (MATCH("locales", "langs"))
	{
		size_t length = (strlen(value) + 1);
		char* copied_value = (char*)malloc(length * sizeof(char));
		strcpy(copied_value, value);
		copied_value[length] = '\0';
		char* token = strtok(copied_value, ", ");
		if(NULL == token)
			return 0;
		size_t i = 1;
		config->langs = (char**)malloc(i * sizeof(char*));
		while (token != NULL)
		{
			config->langs = (char**)realloc(config->langs, i * sizeof(char*));
			length = strlen(token);
			config->langs[i-1] = (char*)malloc((length + 1) * sizeof(char*));
			strcpy(config->langs[i-1], token);
			config->langs[i-1][length] = '\0';
			i++;
			token = strtok(NULL, ", ");
		}
		config->langs = (char**)realloc(config->langs, i * sizeof(char*));
		config->langs[i-1] = NULL;
		
		free(copied_value);
	}
	else
		return 0;  /* unknown section/name, error */
	return 1;
}

int read_config(const char* filename, config_t* config)
{
	return ini_parse(filename, handler, config);
}

void write_config(const char* filename, const config_t* config)
{
	FILE* file = fopen(filename, "w");
    if (!file) {
        printf("Impossible d'ouvrir le fichier: %s\n", filename);
        return;
    }
	fprintf(file, "[app]\n");
	fprintf(file, "version=%s\n", config->version);
	fprintf(file, "debug=%i\n", config->debug);

	fprintf(file, "[fonts]\n");
	fprintf(file, "launcher_font_path=%s\n", config->launcher_font_path);
	fprintf(file, "launcher_font=%s\n", config->launcher_font);
	fprintf(file, "launcher_main_window_font_path=%s\n", config->launcher_main_window_font_path);
	fprintf(file, "launcher_main_window_font=%s\n", config->launcher_main_window_font);

	fprintf(file, "[graphics]\n");
	fprintf(file, "gpu=%s\n", config->gpu);
	fprintf(file, "gpu_calculation=%i\n", config->gpu_calculation);

	fprintf(file, "[locales]\n");
	fprintf(file, "lang=%s\n", config->lang);
	fprintf(file, "langs=");
	size_t i = 0;
	for(i = 0; NULL != config->langs[i+1]; i++)
		fprintf(file, "%s, ", config->langs[i]);
	fprintf(file, "%s\n", config->langs[i]);
	fclose(file);
}

void determine_best_GPU(main_datas_t* main_datas)
{
	main_datas->config->gpu = (char*)realloc(main_datas->config->gpu, strlen(main_datas->vulkanDatas.physicalDevicesNames[0]) * sizeof(char));
	strcpy(main_datas->config->gpu, main_datas->vulkanDatas.physicalDevicesNames[0]);
}

int check_gpu_calculation_available(main_datas_t* main_datas)
{
	//printf("%i - %i = %i\n", main_datas->vulkanDatas.physicalDevicesCount, 1, main_datas->vulkanDatas.physicalDevicesCount - 1);
	return main_datas->vulkanDatas.physicalDevicesCount - 1;
}

int check_config(main_datas_t* main_datas)
{
	int result = 1;
	/*printf("main_datas->config->gpu : %s\n", main_datas->config->gpu);
	printf("main_datas->vulkanDatas.physicalDevicesCount : %i\n", main_datas->vulkanDatas.physicalDevicesCount);
	uint32_t i = 0;
	for (i = 0; i < main_datas->vulkanDatas.physicalDevicesCount; i++)
	{
		printf("main_datas->vulkanDatas).physicalDevicesNames[%i] : %s\n", i, main_datas->vulkanDatas.physicalDevicesNames[i]);
	}*/
	if(0 > is_string_in_strings_array(main_datas->config->gpu, ((main_datas->vulkanDatas).physicalDevicesNames), main_datas->vulkanDatas.physicalDevicesCount))
	{
		printf("GPU %s NOT FOUND!!!\n", main_datas->config->gpu);
		determine_best_GPU(main_datas);
		printf("REPLACED WITH %s!!!\n", main_datas->config->gpu);
		result = -1; //GPU not found
	}
	main_datas->config->available_gpu_calculation = check_gpu_calculation_available(main_datas);
	if(0 >= main_datas->config->available_gpu_calculation)
		main_datas->config->gpu_calculation = 0;
	//printf("gpu_calculation : %i\n", main_datas->config->gpu_calculation);
	return result;
}

void reset_config(main_datas_t* main_datas)
{
}

int load_locale_langs(main_datas_t* main_datas)
{
	size_t i = 0;
	if(NULL == main_datas->config->langs || NULL == main_datas->config->langs[0])
		return -1;
	char* locale_lang = NULL;
	size_t locale_length = -1;
	main_datas->config->locale_langs = (char**)malloc(i * sizeof(char*));
	for(i = 0; NULL != main_datas->config->langs[i]; i++)
	{
		main_datas->config->locale_langs = (char**)realloc(main_datas->config->locale_langs, (i+1) * sizeof(char*));
		locale_lang = gettext(main_datas->config->langs[i]);
		locale_length = strlen(locale_lang);
		main_datas->config->locale_langs[i] = (char*)malloc((locale_length + 1) * sizeof(char*));
		strcpy(main_datas->config->locale_langs[i], locale_lang);
		main_datas->config->locale_langs[i][locale_length] = '\0';
	}

	main_datas->config->locale_langs = (char**)realloc(main_datas->config->locale_langs, (i+1) * sizeof(char*));
	main_datas->config->locale_langs[i] = NULL;
	return 1;
}

int init_config(const char* filename, main_datas_t* main_datas)
{
	if(0 == read_config(filename, main_datas->config))
	{
		//reset_config(main_datas);
		return -1;
	}

	if(0 > check_config(main_datas))
	{
		write_config(main_datas->config_ini, main_datas->config);
		//reset_config(main_datas);
		return -1;
	}
	return 1;
}

void free_config(main_datas_t* main_datas)
{
	size_t i = 0;
	for(i = 0; NULL != main_datas->config->langs[i]; i++)
	{
		free(main_datas->config->langs[i]);
		free(main_datas->config->locale_langs[i]);
	}
	free(main_datas->config->langs);
}
