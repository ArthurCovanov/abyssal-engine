#ifndef _INC_ABYSSAL_GRAPHIC_ENGINE_H_
#define _INC_ABYSSAL_GRAPHIC_ENGINE_H_

#ifdef __cplusplus
extern "C"
{
#endif

typedef struct
{
} AbyssalGraphicDatas;

typedef struct
{
    void (*initialize)(AbyssalGraphicDatas* datas);
    void (*run)(AbyssalGraphicDatas* datas);
    void (*shutdown)(AbyssalGraphicDatas* datas);
    void (*clean)(AbyssalGraphicDatas* datas);
} AbyssalGraphicEngine;

AbyssalGraphicEngine abyssalGraphicEngineCreation();

#ifdef __cplusplus
}
#endif

#endif /* INC_ABYSSAL_GRAPHIC_ENGINE_H_ */
