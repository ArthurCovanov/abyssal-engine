#ifndef _INC_CONFIG_H_
#define _INC_CONFIG_H_

#include "main.h"

/*int handler(void* user, const char* section, const char* name, const char* value);
void read_config(const char* filename, config_t* config);*/
void write_config(const char* filename, const config_t* config);
int init_config(const char* filename, main_datas_t* main_datas);

#endif /* INC_CONFIG_H_ */
