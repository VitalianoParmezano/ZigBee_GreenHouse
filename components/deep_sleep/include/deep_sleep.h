// Тип джерела запиту на глибокий сон, ідея така: 
// коли кожен надішле запит тоді буде глибокий сон
#define DEEP_SLEEP_TIME_MS  (60000) // час сну
#define DEEP_SLEEP_WATCHDOG_TIME_MS  (10000) // час вотчдога

typedef enum {
    DEEP_SLEEP_REQUEST_BY_LIGHT_SENSOR = 0,
    DEEP_SLEEP_REQUEST_BY_BATTERY,
    DEEP_SLEEP_REQUEST_MAX   /* Кількість джерел запиту (має бути останнім) */
} deep_sleep_requester_t;

void deep_sleep_request(deep_sleep_requester_t who_requested);
void deep_sleep_for_time(uint32_t time_ms);