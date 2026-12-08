#pragma once

#ifdef ESP_PLATFORM
# include <freertos/FreeRTOS.h>
# include <freertos/task.h>
# include <freertos/queue.h>
# include <freertos/semphr.h>
#else
# include <FreeRTOS.h>
# include <task.h>
# include <queue.h>
# include <semphr.h>
#endif
