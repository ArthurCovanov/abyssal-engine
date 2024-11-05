#ifndef _INC_CONFIG_H_
#define _INC_CONFIG_H_

#include "main.h"

void write_config(const char* filename, const config_t* config);
int load_locale_langs(main_datas_t* main_datas);
int init_config(const char* filename, main_datas_t* main_datas);
void free_config(main_datas_t* main_datas);

#endif /* INC_CONFIG_H_ */
