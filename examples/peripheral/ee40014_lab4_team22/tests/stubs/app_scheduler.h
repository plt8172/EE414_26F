#include "sdk_stubs.h"
typedef void (*app_sched_event_handler_t)(void *, uint16_t);
ret_code_t app_sched_event_put(void const *data, uint16_t size,
                               app_sched_event_handler_t handler);
void app_sched_execute(void);
#define APP_SCHED_INIT(max_size, queue_size) do {(void)(max_size);(void)(queue_size);} while (0)
