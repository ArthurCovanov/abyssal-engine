#ifndef _INC_CONFIG_H_
#define _INC_CONFIG_H_

#include "abyssal_engine/abyssal_engine.h"

void write_config(const char* filename, /*const */config_t* config);
int load_locale_langs(config_t* config);
int init_config(const char* filename, config_t* config);
void free_config(config_t* config);

#endif /* INC_CONFIG_H_ */
