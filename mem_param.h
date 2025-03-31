#ifndef __MEM_PARAM_H__
#define __MEM_PARAM_H__

#include <stdint.h>

#ifdef __cplusplus 
extern "C" { 
#endif

enum {
    kMemParamNoneError = 0,
    kMemParamUninitialized,
    kMemParamRebuildFailed,
    kMemParamWriteAreaUnvalid,
    kMemParamWriteOffsetUnvalid,
    kMemParamWriteFailed,
    kMemParamReadAreaUnvalid,
    kMemParamReadOffsetUnvalid,
    kMemParamReadFailed,
};

int mem_param_init(void);
uint16_t mem_param_get_words(void);
int mem_param_write(uint16_t offset, const uint32_t *data, uint16_t words);
int mem_param_read(uint16_t offset, uint32_t *data, uint16_t words);


#ifdef __cplusplus 
} 
#endif

#endif /* __MEM_PARAM_H__ */
