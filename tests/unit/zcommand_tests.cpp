// helpers/ZCommand.h: the on/off value of the "z." commands and the help that walks the "z." keys as a tree.
#include "test.h"
#include "ZCommand.h"
#include "cli_reply.h"

#include <string>

namespace {
std::string help(const char *command, bool mt = true, bool room = false)
{
    char out[cli_reply::REMOTE_REPLY_SIZE - 3] = "";
    return zcmd::helpReply(command, mt, out, sizeof(out), room) ? std::string(out) : std::string("<not mine>");
}

std::string root(bool mt = true, bool room = false)
{
    char out[cli_reply::REMOTE_REPLY_SIZE - 3] = "";
    zcmd::appendGroups(out, sizeof(out), 0, "", mt, room);
    return out;
}

// Whether line lists word (" name") as a whole word: followed by a space, a "/" or the end.
bool listsWord(const std::string &line, const std::string &word)
{
    for (size_t at = line.find(word); at != std::string::npos; at = line.find(word, at + 1)) {
        const size_t end = at + word.size();
        if (end == line.size() || line[end] == ' ' || line[end] == '/' || line[end] == '\n') {
            return true;
        }
    }
    return false;
}
}

TEST(zcmd_on_off, "UNIT-ZCMD-001", "on and 1 are on, off and 0 are off, anything else is not a value") {
    uint8_t b = 9;
    CHECK(zcmd::parseOnOff("on", b) && b == 1);
    CHECK(zcmd::parseOnOff("1", b) && b == 1);
    CHECK(zcmd::parseOnOff("off", b) && b == 0);
    CHECK(zcmd::parseOnOff("0", b) && b == 0);
    b = 9;
    CHECK(!zcmd::parseOnOff("", b) && !zcmd::parseOnOff("2", b) && !zcmd::parseOnOff("on ", b) && !zcmd::parseOnOff("ON", b) && b == 9);
}

TEST(zcmd_help_key, "UNIT-ZCMD-002", "help <key> gives the usage of that key") {
    CHECK(help("help mt.enable").find("> mt.enable: on|off") == 0);
    CHECK(help("help mt.relay").find("off|essential|all") != std::string::npos);
    CHECK(help("help mc.ping.enable   ") == help("help mc.ping.enable"));
    CHECK(help("help zc.ping.snr").find("SNR") != std::string::npos);
    CHECK(help("help zc.tx.stalls").find("> zc.tx.stalls:") == 0);
    CHECK(help("help mt.nodeinfo").find("Queue NodeInfo now") != std::string::npos);
    CHECK(help("help mt.nodeinfo").find(" | more: interval") != std::string::npos);
    CHECK(help("help mt.neighbors").find("Meshtastic") != std::string::npos);
}

TEST(zcmd_help_group, "UNIT-ZCMD-003", "help on a group lists its children, whole words only, within the reply") {
    CHECK(help("help mt").find("> mt: enable role relay/ hops zerohop/") == 0);
    CHECK(help("help mt").find(" ping/") != std::string::npos);
    CHECK(help("help zc.ping") == "> zc.ping: snr rssi ignore/");
    char out[40] = "";
    CHECK(zcmd::helpReply("help mt", true, out, sizeof(out)));
    CHECK(strlen(out) < sizeof(out) && out[strlen(out) - 1] != ':' && out[strlen(out) - 1] != ' ');
}

TEST(zcmd_help_other, "UNIT-ZCMD-004", "unrecognized help and ordinary commands leave the help reply untouched") {
    CHECK(help("mt.enable") == "<not mine>");
    CHECK(help("help mt.nope") == "<not mine>");
    CHECK(help("help mt.enable helpme") == "<not mine>");
    CHECK(help("help z.") == "<not mine>");
}

TEST(zcmd_help_no_meshtastic, "UNIT-ZCMD-005", "a build without Meshtastic has no mt help") {
    CHECK(help("help mt.enable", false) == "<not mine>");
    CHECK(help("help mt", false) == "<not mine>");
    CHECK(help("help mc", false).find("> mc: neighbors") == 0);
}

TEST(zcmd_help_free_text, "UNIT-ZCMD-006", "help is an ordinary argument unless it precedes the command name") {
    char out[60] = "sentinel";
    CHECK(!zcmd::helpReply("mc.ping.trigger help", true, out, sizeof(out)));
    CHECK(std::string(out) == "sentinel");
    CHECK(zcmd::route("mc.ping.trigger help", true, true, true, out, sizeof(out)) == zcmd::Route::Ready);
    CHECK(std::string(out) == "set z.mc.ping.trigger help");
}

TEST(zcmd_parse, "UNIT-ZCMD-007", "A z. line is taken apart once: get or set, the protocol, the key and its value; anything else is not one") {
    auto p = zcmd::parse("get z.mc.fw.rate");
    CHECK(p.ok && p.get && p.proto == 'c' && std::string(p.key) == "fw.rate");
    p = zcmd::parse("set z.mt.ping.enable on /ping");
    CHECK(p.ok && !p.get && p.proto == 't' && std::string(p.key) == "ping.enable on /ping");
    p = zcmd::parse("set z.ping.snr off");
    CHECK(p.ok && p.proto == 0 && std::string(p.key) == "ping.snr off");
    p = zcmd::parse("get z.info");
    CHECK(p.ok && p.get && p.proto == 0 && std::string(p.key) == "info");
    p = zcmd::parse("get z.mx.fw.rate");
    CHECK(p.ok && p.proto == 0 && std::string(p.key) == "mx.fw.rate");
    for (const char *line : {"get zz.mc.fw.rate", "get z", "set x.mc", "", "gets z.mc.fw.rate", "get  z.mc.fw.rate"}) CHECK(!zcmd::parse(line).ok);
    char name[8];
    CHECK(std::string(zcmd::splitValue("rate 12", name, sizeof(name))) == "12" && std::string(name) == "rate");
    CHECK(std::string(zcmd::splitValue("rate", name, sizeof(name))) == "" && std::string(name) == "rate");
    CHECK(std::string(zcmd::splitValue("a b c", name, sizeof(name))) == "b c" && std::string(name) == "a");
    CHECK(std::string(zcmd::splitValue("toolongname 5", name, sizeof(name))) == "" && std::string(name) == "toolong");
}

TEST(zcmd_help_root, "UNIT-ZCMD-008", "help lists the namespaces and how to browse them") {
    CHECK(root() == "Commands: mt/ mc/ zc/\nhelp <key> (/ has more)");
    CHECK(root(false) == "Commands: mc/ zc/\nhelp <key> (/ has more)");
    const std::string extras = "get/set:\r\n autoshutdown <mV>|0\r\n v.contact on|off\r\n v.batteryalert <mV>|0|default";
    CHECK(extras.size() + 2 + root().size() <= 175);
}

TEST(zcmd_help_tree, "UNIT-ZCMD-009", "from a group, a / marks a child with more under it; a key with more under it lists them after its usage") {
    CHECK(help("help mt.relay").find("> mt.relay: off|essential|all") == 0);
    CHECK(help("help mt.relay").find(" | more: opaque") != std::string::npos);
    CHECK(help("help mt.zerohop").find(" | more: add remove clear") != std::string::npos);
    CHECK(help("help mt.zerohop.add").find("8 hex digits") != std::string::npos);
    CHECK(help("help mt.fw") == "> mt.fw: drop gap rate stats");
    CHECK(help("help mt.ping").find(" | more: enable trigger") != std::string::npos);
    CHECK(help("help mc.fw") == "> mc.fw: drop gap rate stats");
    CHECK(help("help zc.ping.ignore") == "> zc.ping.ignore: direct remote");
}

TEST(zcmd_help_default, "UNIT-ZCMD-011", "the usage of z.mt.hops names the default the firmware boots with, not the Zephtacore variant's") {
    // zephcore/Kconfig: ZEPHTACORE_MT_HOP_LIMIT default 3. The Zephtacore build
    // overrides it to 7 in boards/common/zephtacore.conf, so the usage names the
    // default and says where the 7 comes from.
    const std::string usage = help("help mt.hops");
    CHECK(usage.find("default 3") != std::string::npos);
    CHECK(usage.find("default 7") == std::string::npos);
    CHECK(usage.find("Zephtacore") != std::string::npos);
}

TEST(zcmd_help_reach, "UNIT-ZCMD-010", "every key is reached from help through the groups above it, and every reply fits the remote reply") {
    for (bool mt : {false, true}) {
        for (bool room : {false, true}) {
            for (const zcmd::Help &h : zcmd::kHelp) {
                if (!zcmd::helpListed(h, mt, room)) {
                    continue;
                }
                const std::string key = h.key;
                size_t start = 0;
                for (;;) {
                    const size_t dot = key.find('.', start);
                    const std::string child = key.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
                    const std::string listing = start == 0 ? root(mt, room)
                        : help(("help " + key.substr(0, start - 1)).c_str(), mt, room);

                    CHECK(listsWord(listing, " " + child));
                    if (dot == std::string::npos) {
                        break;
                    }
                    CHECK(listsWord(listing, " " + child + "/"));
                    start = dot + 1;
                }
                const std::string usage = help(("help " + key).c_str(), mt, room);
                CHECK(usage.find("> " + key + ": ") == 0);
                CHECK(usage.find(h.text) != std::string::npos);
            }
        }
    }
}


TEST(zcmd_public_routes, "UNIT-ZCMD-012", "Public extension syntax routes queries, settings and actions without confusing them") {
    char out[80];
    const auto routes = [&](const char *command, const char *expected, bool standalone = true) {
        return zcmd::route(command, true, true, standalone, out, sizeof(out)) == zcmd::Route::Ready
               && std::string(out) == expected;
    };
    CHECK(routes("mt.role", "get z.mt.role"));
    CHECK(routes("mt.role router", "set z.mt.role router"));
    CHECK(routes("mt.nodeinfo", "mt.nodeinfo"));
    CHECK(routes("mt.trace", "get z.mt.trace"));
    CHECK(routes("mt.trace 6ef5", "set z.mt.trace 6ef5"));
    CHECK(routes("mt.trace @[EA3JCD (MT)]", "set z.mt.trace @[EA3JCD (MT)]"));
    CHECK(routes("mt.nodeinfo.interval", "get z.mt.nodeinfo"));
    CHECK(routes("mt.nodeinfo.interval 3600", "set z.mt.nodeinfo 3600"));
    CHECK(routes("mt.position.interval", "get z.mt.position.interval"));
    CHECK(routes("mt.position.interval 3600", "set z.mt.position.interval 3600"));
    CHECK(routes("mt.channel", "get z.mt.channel"));
    CHECK(routes("mt.channel", "get z.mt.channels", false));
    CHECK(routes("mt.channel.add Test AQ==", "set z.mt.channel.add Test AQ==", false));
    CHECK(routes("mt.zerohop.clear", "set z.mt.zerohop.clear"));
    CHECK(routes("mc.regions 2", "get z.mc.regions 2"));
    CHECK(routes("mt.neighbors 2 recent", "get z.mt.neighbors 2 recent"));
    CHECK(routes("mc.ping", "get z.mc.ping.status"));
    CHECK(routes("mc.room.enable on", "set z.room.on on"));
    CHECK(routes("mc.room.advert", "set z.room.advert flood"));
    CHECK(routes("mc.room.advert.zerohop", "set z.room.advert"));
    CHECK(routes("mc.room.post hello there", "set z.room.post hello there"));
    CHECK(routes("zc.tx.stalls", "get z.tx.stalls"));
    for (const char *command : {"mt.nodeinfo 60", "mc.room.advert flood", "zc.info more", "mc.room.post", "mt.zerohop.clear all"}) {
        CHECK(zcmd::route(command, true, true, true, out, sizeof(out)) == zcmd::Route::Arguments);
    }
    for (const char *command : {"get z.mt.role", "set z.mt.role router", "mt.nodeinfo.send", "mt.channels"}) {
        CHECK(zcmd::route(command, true, true, true, out, sizeof(out)) == zcmd::Route::Unknown);
    }
    CHECK(zcmd::route("mt.role router", false, true, true, out, sizeof(out)) == zcmd::Route::Unknown);
    CHECK(zcmd::route("mc.room.enable on", true, false, true, out, sizeof(out)) == zcmd::Route::Unknown);
    CHECK(zcmd::route("mt.role router", true, true, true, out, 8) == zcmd::Route::TooLong);
}
