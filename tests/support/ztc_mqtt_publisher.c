/* The real MQTT publisher over a fake kernel, socket and broker. */
#include <errno.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <zephyr/logging/log.h>
#include "ztc_mqtt_fakes.h"

#define CONFIG_LOG_DEFAULT_LEVEL 0
#define BIT(n) (1U << (n))
#define ARG_UNUSED(x) (void)(x)
#undef MIN
#define MIN(a, b) ((a) < (b) ? (a) : (b))

typedef int64_t k_timeout_t;
#define K_NO_WAIT 0
#define K_FOREVER (-1)
#define K_SECONDS(s) ((k_timeout_t)(s) * 1000)

struct k_event { uint32_t bits; };
struct k_mutex { int unused; };
struct k_msgq { char *buf; size_t size; unsigned len, head, used; };
#define K_EVENT_DEFINE(name) struct k_event name
#define K_MUTEX_DEFINE(name) struct k_mutex name
#define K_MSGQ_DEFINE(name, msg_size, count, align) \
	static char name##_buf[(msg_size) * (count)]; \
	static struct k_msgq name = { name##_buf, msg_size, count, 0, 0 }
#define K_THREAD_DEFINE(name, stack, fn, a, b, c, prio, opts, delay) extern int name##_unused

#define WIFI_READY_BIT BIT(0)
static struct k_event g_wifi_events = { WIFI_READY_BIT };
static void zc_wifi_station_session_up(bool up) { (void)up; }

struct ztc_mqtt_fake ztc_mqtt_fake;
static jmp_buf done;

void mqtt_publisher_reconnect(void);

/* Posts the reconnect request when it falls within the wait. */
static bool request_within(k_timeout_t wait)
{
	int64_t at = ztc_mqtt_fake.request_at_ms;

	if (!at || at > ztc_mqtt_fake.now_ms + wait) return false;
	ztc_mqtt_fake.request_at_ms = 0;
	mqtt_publisher_reconnect();
	return true;
}
static inline void k_sleep(k_timeout_t wait)
{
	request_within(wait);
	ztc_mqtt_fake.now_ms += wait;
}
static void k_event_post(struct k_event *ev, uint32_t bits) { ev->bits |= bits; }
static void k_event_clear(struct k_event *ev, uint32_t bits) { ev->bits &= ~bits; }
static uint32_t k_event_test(struct k_event *ev, uint32_t bits) { return ev->bits & bits; }
static uint32_t k_event_wait(struct k_event *ev, uint32_t bits, bool reset, k_timeout_t wait)
{
	int64_t at = ztc_mqtt_fake.request_at_ms;

	(void)reset;
	if (!(ev->bits & bits) && wait > 0) {
		ztc_mqtt_fake.now_ms = request_within(wait) ? at : ztc_mqtt_fake.now_ms + wait;
	}
	return ev->bits & bits;
}
static inline void k_mutex_lock(struct k_mutex *m, k_timeout_t wait) { (void)m; (void)wait; }
static inline void k_mutex_unlock(struct k_mutex *m) { (void)m; }
static int k_msgq_put(struct k_msgq *q, const void *msg, k_timeout_t wait)
{
	(void)wait;
	if (q->used == q->len) return -ENOMSG;
	memcpy(q->buf + q->size * ((q->head + q->used++) % q->len), msg, q->size);
	return 0;
}
static int k_msgq_get(struct k_msgq *q, void *msg, k_timeout_t wait)
{
	(void)wait;
	if (!q->used) return -ENOMSG;
	memcpy(msg, q->buf + q->size * q->head, q->size);
	q->head = (q->head + 1) % q->len;
	q->used--;
	return 0;
}

/* Sockets */
struct zsock_addrinfo { int ai_family, ai_socktype; void *ai_addr; };
struct zsock_pollfd { int fd; short events, revents; };
enum { ZSOCK_POLLIN = 1, ZSOCK_POLLHUP = 2, ZSOCK_POLLERR = 4 };
static struct sockaddr_in broker;
static struct zsock_addrinfo broker_info = { 0, 0, &broker };
static int zsock_getaddrinfo(const char *host, const char *port, const struct zsock_addrinfo *hints,
			     struct zsock_addrinfo **res)
{
	(void)host; (void)port; (void)hints;
	if (ztc_mqtt_fake.stop_after_lookups && ztc_mqtt_fake.lookups == ztc_mqtt_fake.stop_after_lookups) longjmp(done, 1);
	ztc_mqtt_fake.lookup_at_ms[ztc_mqtt_fake.lookups] = ztc_mqtt_fake.now_ms;
	if (++ztc_mqtt_fake.lookups <= ztc_mqtt_fake.dns_failures) return -1;
	*res = &broker_info;
	return 0;
}
static void zsock_freeaddrinfo(struct zsock_addrinfo *res) { (void)res; }

/* Broker */
enum { MQTT_QOS_0_AT_MOST_ONCE };
enum { MQTT_TRANSPORT_SECURE, MQTT_TRANSPORT_NON_SECURE };
enum { TLS_PEER_VERIFY_NONE };
enum mqtt_evt_type { MQTT_EVT_CONNACK, MQTT_EVT_DISCONNECT, MQTT_EVT_PUBLISH, MQTT_EVT_PUBACK, MQTT_EVT_PINGRESP };
struct mqtt_evt { enum mqtt_evt_type type; int result; struct { struct { int return_code; } connack; } param; };
struct mqtt_utf8 { const uint8_t *utf8; uint32_t size; };
struct mqtt_topic { struct mqtt_utf8 topic; uint8_t qos; };
struct mqtt_publish_param {
	struct { struct mqtt_topic topic; struct { uint8_t *data; uint32_t len; } payload; } message;
	uint16_t message_id;
	uint8_t dup_flag, retain_flag;
};
struct mqtt_sec_config {
	int peer_verify; uint32_t cipher_count; const int *cipher_list; uint32_t sec_tag_count;
	const int *sec_tag_list; const char *hostname;
};
struct mqtt_client {
	struct mqtt_utf8 client_id, *user_name, *password, *will_message;
	struct mqtt_topic *will_topic;
	void *broker;
	uint8_t *rx_buf, *tx_buf;
	uint32_t rx_buf_size, tx_buf_size;
	uint16_t keepalive;
	uint8_t clean_session, will_retain;
	struct { int type; struct { int sock; } tcp; struct { int sock; struct mqtt_sec_config config; } tls; } transport;
	void (*evt_cb)(struct mqtt_client *client, const struct mqtt_evt *evt);
};
static bool connack_due;
static void mqtt_client_init(struct mqtt_client *client) { memset(client, 0, sizeof(*client)); }
static int mqtt_connect(struct mqtt_client *client)
{
	if (ztc_mqtt_fake.on_connect) ztc_mqtt_fake.on_connect((const char *)client->will_topic->topic.utf8);
	connack_due = true;
	return 0;
}
static int mqtt_input(struct mqtt_client *client)
{
	struct mqtt_evt evt = { MQTT_EVT_CONNACK, 0, { { 0 } } };

	connack_due = false;
	ztc_mqtt_fake.sessions++;
	client->evt_cb(client, &evt);
	return 0;
}
static int mqtt_publish(struct mqtt_client *client, const struct mqtt_publish_param *p)
{
	(void)client;
	if (ztc_mqtt_fake.on_publish) {
		ztc_mqtt_fake.on_publish((const char *)p->message.topic.topic.utf8,
					 (const char *)p->message.payload.data);
	}
	return 0;
}
static int mqtt_keepalive_time_left(const struct mqtt_client *client) { return client->keepalive * 1000; }
static int mqtt_ping(struct mqtt_client *client) { (void)client; return 0; }
static int mqtt_disconnect(struct mqtt_client *client, const void *param) { (void)client; (void)param; return 0; }
static int zsock_poll(struct zsock_pollfd *fds, int n, int timeout_ms)
{
	(void)n;
	fds->revents = 0;
	if (connack_due) return 1;
	if (ztc_mqtt_fake.stop) longjmp(done, 1);
	if (ztc_mqtt_fake.in_session) ztc_mqtt_fake.in_session();
	ztc_mqtt_fake.now_ms += timeout_ms;
	return 0;
}

#include "ztc_mqtt_publisher.inc"

void ztc_mqtt_run(void)
{
	if (!setjmp(done)) mqtt_thread_fn(NULL, NULL, NULL);
}
