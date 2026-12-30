// The observer's MQTT publisher, run over the fakes of support/ztc_mqtt_publisher.c.
#include "test.h"
#include "ztc_mqtt_fakes.h"
#include <adapters/mqtt/ZephyrMQTTPublisher.h>
#include <adapters/mqtt/uplink_creds.h>
#include <MeshcoreJson.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {
std::vector<std::string> published;
std::vector<std::string> wills;

void record_publish(const char *topic, const char *payload) { published.push_back(std::string(topic) + " " + payload); }
void record_will(const char *topic) { wills.push_back(topic); }

bool observer_creds_save(const ObserverCreds *, const char *) { return true; }

// `set mqtt.iata` and buildTopics() of app/ObserverMesh.cpp.
struct ObserverMesh {
    struct Store { const char *getBasePath() { return ""; } } store, *_store = &store;
    ObserverCreds creds{}, *_creds = &creds;
    char _pubkey_hex[8] = "AB";
    char _packets_topic[160], _status_topic[160];
    void buildTopics();
    void set(const char *rest, char *reply, int reply_size);
};
#include "ztc_observer_topics.inc"
void ObserverMesh::set(const char *rest, char *reply, int reply_size) {
    auto find_val = [](const char *s, const char *prefix) -> const char * {
        const size_t n = strlen(prefix);
        return strncmp(s, prefix, n) == 0 && s[n] == ' ' ? s + n + 1 : nullptr;
    };
    const char *val;
    if (false) {
#include "ztc_observer_iata.inc"
    }
}
ObserverMesh observer;

void start() {
    strcpy(observer.creds.mqtt_host, "broker");
    observer.buildTopics();
    ztc_mqtt_fake.on_publish = record_publish;
    ztc_mqtt_fake.on_connect = record_will;
    mqtt_publisher_start(&observer.creds, "id", observer._status_topic, observer._packets_topic);
}

void change_iata() {
    if (ztc_mqtt_fake.sessions == 1) {
        char reply[64];
        observer.set("mqtt.iata BUD", reply, sizeof(reply));
        return;
    }
    if (published.size() == 3) {
        size_t size;
        strcpy(mqtt_publisher_stage(&size), "{}");
        mqtt_publisher_commit(MQTT_PUB_TOPIC_PACKETS, 2);
    } else {
        ztc_mqtt_fake.stop = true;
    }
}
}

TEST(mqtt_reconnect_ends_backoff, "ZTC-MQTT-002", "New settings end the retry wait at once and restart it from 5 s") {
    start();
    ztc_mqtt_fake.dns_failures = 16;
    ztc_mqtt_fake.stop_after_lookups = 9;
    ztc_mqtt_fake.request_at_ms = 400 * 1000;  // in the 300 s wait that starts at 315 s
    ztc_mqtt_run();
    const int64_t at_s[] = {0, 5, 15, 35, 75, 155, 315, 400, 405};
    for (int i = 0; i < 9; ++i) CHECK(ztc_mqtt_fake.lookup_at_ms[i] == at_s[i] * 1000);
}
TEST(mqtt_iata_applies, "ZTC-MQTT-001", "set mqtt.iata moves status, will and packets to the new topics on the reconnect") {
    start();
    ztc_mqtt_fake.in_session = change_iata;
    ztc_mqtt_run();
    CHECK((wills == std::vector<std::string>{"meshcore/XXX/AB/status", "meshcore/BUD/AB/status"}));
    CHECK(published.size() == 4);
    CHECK(published[0] == "meshcore/XXX/AB/status {\"status\":\"online\"}");
    CHECK(published[1] == "meshcore/XXX/AB/status {\"status\":\"offline\"}");  // clears the retained "online"
    CHECK(published[2] == "meshcore/BUD/AB/status {\"status\":\"online\"}");
    CHECK(published[3] == "meshcore/BUD/AB/packets {}");
}
TEST(ota_identity_json, "ZTC-MQTT-003", "The WiFi OTA page's identity stays valid JSON with a quote in the longest node name") {
    char identity_json[128];
    const std::string quotes(31, '"');
    const char *node_name = quotes.c_str(), *board_name = "Ikoka Nano-E22-30dBm (Xiao_nrf52)";
#include "ztc_ota_identity.inc"
    std::string want = "{\"name\":\"";
    for (int i = 0; i < 31; ++i) want += "\\\"";
    CHECK(identity_json == want + "\",\"board\":\"" + board_name + "\"}");
}
