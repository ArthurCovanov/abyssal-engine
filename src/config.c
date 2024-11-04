#include <libintl.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "inih-r58/ini.h"
#include "config.h"

#define MATCH(s, n) strcmp(section, s) == 0 && strcmp(name, n) == 0
// Callback pour lire les données
int handler(void* user, const char* section, const char* name, const char* value)
{
	config_t* config = (config_t*)user;
	if (MATCH("app", "version"))
		config->version = strdup(value);
	if (MATCH("app", "lang"))
		config->lang = strdup(value);
	if (MATCH("app", "debug"))
		config->debug = atoi(value);
	if (MATCH("graphics", "gpu"))
		config->gpu = strdup(value);
	if (MATCH("app", "gpu_calculation"))
		config->gpu_calculation = atoi(value);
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
	if (file)
	{
		fprintf(file, "[app]\n");
		fprintf(file, "version=%s\n", config->version);
		fprintf(file, "lang=%s\n", config->lang);
		fprintf(file, "debug=%i\n", config->debug);
		fprintf(file, "[graphics]\n");
		fprintf(file, "gpu=%s\n", config->gpu);
		fprintf(file, "gpu_calculation=%i\n", config->gpu_calculation);
		fclose(file);
	}
}

int string_in(const char* string, char** strings, uint32_t strings_num)
{
	uint32_t i = 0;
	for (i = 0; i < strings_num; i++)
	{
		if (!strcmp(string, strings[i]))
		{
			return i;
		}
	}
	printf("%s NOT FOUND!!!\n", string);
	return -1;
}

int determine_best_GPU(main_datas_t* main_datas)
{
	main_datas->config->gpu = (char*)realloc(main_datas->config->gpu, strlen(main_datas->vulkanDatas.physicalDevicesNames[0]) * sizeof(char));
	strcpy(main_datas->config->gpu, main_datas->vulkanDatas.physicalDevicesNames[0]);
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
	if(0 > string_in(main_datas->config->gpu, ((main_datas->vulkanDatas).physicalDevicesNames), main_datas->vulkanDatas.physicalDevicesCount))
	{
		printf("GPU %s NOT FOUND!!!\n", main_datas->config->gpu);
		determine_best_GPU(main_datas);
		printf("REPLACED WITH %s!!!\n", main_datas->config->gpu);
		result = -1; //GPU not found
	}
	return result;
}

void reset_config(main_datas_t* main_datas)
{
}

int init_config(const char* filename, main_datas_t* main_datas)
{
	if(0 == read_config(filename, main_datas->config))
	{
		reset_config(main_datas);
		return -1;
	}

	if(0 > check_config(main_datas))
	{
		write_config(main_datas->config_ini, main_datas->config);
		reset_config(main_datas);
		return -1;
	}
	return 1;
}
