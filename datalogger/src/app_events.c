#include "app_events.h"
#include <stddef.h>

static EventGroupHandle_t s_events;

void app_events_init(void)
{
    if (!s_events) {
        s_events = xEventGroupCreate();
    }
}

EventGroupHandle_t app_events(void)
{
    return s_events;
}
