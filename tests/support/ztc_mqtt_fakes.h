/* What the MQTT publisher test drives: a fake clock, broker and reconnect request. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

struct ztc_mqtt_fake {
	int64_t now_ms;
	int64_t request_at_ms;     /* a reconnect request arrives then; 0 = never */
	int dns_failures;          /* the first lookups that fail */
	int lookups;
	int64_t lookup_at_ms[16];
	int sessions;              /* sessions accepted by the broker */
	bool stop;                 /* ends the run at the next poll of a session */
	int stop_after_lookups;    /* ends the run at the lookup after these; 0 = never */
	void (*in_session)(void);  /* runs in the poll loop of each session */
	void (*on_connect)(const char *will_topic);
	void (*on_publish)(const char *topic, const char *payload);
};
extern struct ztc_mqtt_fake ztc_mqtt_fake;

/* The publisher thread, until one of the stops above. */
void ztc_mqtt_run(void);

#ifdef __cplusplus
}
#endif
