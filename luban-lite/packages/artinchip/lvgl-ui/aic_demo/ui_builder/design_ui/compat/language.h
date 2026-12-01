#ifndef LANGUAGE_H_
#define LANGUAGE_H_
#include "aic_lang.h"

typedef enum {
    LANGUAGE_ENGLISH_OPTION = 0,
    LANGUAGE_CHINESE_OPTION,
    LANGUAGE_KOREAN_OPTION,
    LANGUAGE_SINGAPOREAN_OPTION,
    LANGUAGE_THAI_OPTION,
    LANGUAGE_OPTION_MAX,
} language_option_e;

/* 两套枚举前两项相反，必须走本映射，不能强转 */
lang_type_t language_option_to_lang_type(language_option_e o);
#endif
