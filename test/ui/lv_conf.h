/* LVGL without a display: the configuration of the host tests of the screens. */
#ifndef LV_CONF_H
#define LV_CONF_H

#include <stdint.h>

/* The firmware gets these values from sdkconfig (see sdkconfig.defaults and the Kconfig of
 * LVGL). The values here are the same, thus the screens run with the widgets, the fonts and
 * the memory limit of the device. A value that is not here has the default of LVGL. */

#define LV_COLOR_DEPTH 16
#define LV_USE_STDLIB_MALLOC LV_STDLIB_BUILTIN
#define LV_USE_STDLIB_STRING LV_STDLIB_BUILTIN
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_BUILTIN
/* CONFIG_LV_MEM_SIZE_KILOBYTES is LV_MEM_SIZE for LVGL. */
#define LV_MEM_SIZE (128 * 1024U)
#define LV_DEF_REFR_PERIOD 33
#define LV_DPI_DEF 130
#define LV_USE_OS LV_OS_NONE
#define LV_USE_DRAW_SW 1
#define LV_DRAW_SW_COMPLEX 1
#define LV_DRAW_SW_DRAW_UNIT_CNT 1
#define LV_USE_FONT_COMPRESSED 1
#define LV_FONT_MONTSERRAT_12 1
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_16 1
#define LV_FONT_MONTSERRAT_18 1
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_22 1
#define LV_FONT_MONTSERRAT_24 1
#define LV_FONT_MONTSERRAT_26 1
#define LV_FONT_MONTSERRAT_28 1
#define LV_FONT_DEFAULT &lv_font_montserrat_14
#define LV_USE_TINY_TTF 1
#define LV_TINY_TTF_CACHE_GLYPH_CNT 256
#define LV_TINY_TTF_CACHE_KERNING_CNT 256
#define LV_CACHE_DEF_SIZE 0
/* 1 is LV_TXT_ENC_UTF8, a name that only the private headers of LVGL have. */
#define LV_TXT_ENC 1
#define LV_USE_THEME_DEFAULT 1
#define LV_USE_THEME_SIMPLE 1
#define LV_USE_MATRIX 0
#define LV_USE_FLOAT 0
#define LV_USE_LOG 0
#define LV_USE_ASSERT_NULL 1
#define LV_USE_ASSERT_MALLOC 1
#define LV_ASSERT_HANDLER_INCLUDE "assert.h"
#define LV_DRAW_BUF_STRIDE_ALIGN 1
#define LV_COLOR_MIX_ROUND_OFS 128
#define LV_ATTRIBUTE_MEM_ALIGN_SIZE 1

/* The device stops in the handler of an assert. On the host, a failed assert must stop the
 * test with a message. */
#define LV_ASSERT_HANDLER assert(0);

#endif /* LV_CONF_H */
