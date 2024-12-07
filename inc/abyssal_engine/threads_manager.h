#ifndef _INC_THREADS_MANAGER_H_
#define _INC_THREADS_MANAGER_H_

#include "abyssal_engine/return_codes.h"

#ifdef __cplusplus
extern "C"
{
#endif

typedef struct AbyssalThreadsDatas AbyssalThreadsDatas;

typedef AbyssalReturnInfo (*ThreadsManagerFunction)(AbyssalThreadsDatas* datas);

typedef struct AbyssalThreadsManager
{
	ThreadsManagerFunction initialize;
	ThreadsManagerFunction run;
	ThreadsManagerFunction shutdown;
	ThreadsManagerFunction clean;
} AbyssalThreadsManager;

typedef struct AbyssalThreadsDatas
{
	AbyssalThreadsManager threadsManager;
} AbyssalThreadsDatas;

AbyssalThreadsManager abyssalThreadsManagerCreation(AbyssalThreadsDatas* datas);

#ifdef __cplusplus
}
#endif

#endif // _INC_THREADS_MANAGER_H_
