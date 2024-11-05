/*************************************/
/* Name        : c_utils.c           */
/* Author      : Arthur Covanov      */
/* Version     : 0.1                 */
/* Copyright   : GPL                 */
/* Description : Usefull tools for C */
/*************************************/

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "c_utils/string_utils.h"

int stprintf(char ** __restrict__ _Dest, const char * __restrict__ _Format, ...)
{
	va_list arg;
	int size = 0;
	int done = 0;
	char *result = NULL;

	va_start (arg, _Format);
	size = vsnprintf(NULL, size, _Format, arg);
	va_end (arg);

	if(size < 0)
		return size;

	result = (char*) malloc((size+1)*sizeof(char));
	result[0]='\0';

	va_start (arg, _Format);
	done = vsprintf(result, _Format, arg);
	va_end (arg);

	if(done < 0 || done != size)
	{
		free(result);
		result = NULL;
		return done;
	}

	result[done] = '\0';

	*_Dest = result;
	return done;
}

int is_string_in_strings_array(const char* searched_string, char** strings_array, size_t size)
{
	if(NULL == searched_string || NULL == strings_array || size < 0)
		return -1;
	size_t i = 0;
	for (i = 0; i < size; i++)
	{
		if (!strcmp(searched_string, strings_array[i]))
			return i;
	}
	return -1;
}
