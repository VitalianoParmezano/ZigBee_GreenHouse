// Тип джерела запиту на глибокий сон, ідея така: 
// коли кожен надішле запит тоді буде глибокий сон
typedef enum {
    DEEP_SLEEP_REQUEST_BY_LIGHT_SENSOR = 0,
    DEEP_SLEEP_REQUEST_BY_BATTERY,
    DEEP_SLEEP_REQUEST_MAX   /* Кількість джерел запиту (має бути останнім) */
} deep_sleep_requester_t;

void deep_sleep_request(deep_sleep_requester_t who_requested);
void deep_sleep_after(uint32_t time_ms);