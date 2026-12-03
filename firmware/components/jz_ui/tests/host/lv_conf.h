#ifndef LV_CONF_H
#define LV_CONF_H

/* The finalized boot and settings views need more draw-task memory than LVGL's default host pool. */
#define LV_MEM_SIZE (256 * 1024U)

#define LV_USE_ASSERT_MALLOC 1
#define LV_ASSERT_HANDLER_INCLUDE <stdlib.h>
#define LV_ASSERT_HANDLER { abort(); }

#endif
