"""Compile the login, CLI and room code of the server roles against a fake mesh.

Usage: ztc_extract_roles.py <zephcore dir> <output dir>

`unsigned long` becomes uint32_t, its size on every target.
"""
import re
import sys
from pathlib import Path

ROLES = (
    ("app/RepeaterMesh.cpp", "ztc_role_repeater.inc", ("onPeerDataRecv", "handleCommand")),
    ("app/RoomServerMesh.cpp", "ztc_role_room_server.inc", ("onAnonDataRecv", "onPeerDataRecv", "handleCommand")),
    ("app/SensorMesh.cpp", "ztc_role_sensor.inc", ("onPeerDataRecv", "handleCommand")),
    ("app/SensorMesh.cpp", "ztc_role_sensor_requests.inc", (
        "findTelemValueRaw", "hasGPSDelta", "findTelemValue", "telemHasChanged", "handleRequest", "findTelemValueIf")),
    ("app/RepeaterRoom.cpp", "ztc_role_room.inc", (
        "roomSaveFilter", "roomLoadAcl", "roomSaveAcl", "roomOpenAcl", "roomRemoveClient", "roomDropMembers", "roomOnAccessChanged", "roomAddPost",
        "roomPushPostToClient", "roomProcessAck", "onSecondaryAnonDataRecv", "roomLoop",
        "roomMsUntilNextMaintenance", "roomHandleCommand")),
)


# The `password` branch of CommonCLI::handleCommand(), as a function of its own.
PASSWORD = ("helpers/CommonCLI.cpp", "ztc_role_password.inc",
            '\t} else if (memcmp(command, "password ", 9) == 0) {', '\t} else if (memcmp(command, "clear stats"')

# The sensor application's own CLI hook, a member defined in its class.
SENSOR_CLI = ("src/main_sensor.cpp", "ztc_role_sensor_cli.inc", "\tbool handleCustomCommand(")


def body(source, start, name):
    depth = 0
    for end in range(source.index("{", start), len(source)):
        depth += (source[end] == "{") - (source[end] == "}")
        if depth == 0:
            return source[start:end + 1]
    raise ValueError("Incomplete function: " + name)


def extract(source, names):
    found = []
    for name in names:
        start = re.search(r"^[a-z][\w:]*[ *&].*\b" + name + r"\(", source, re.M)
        if start is None:
            raise ValueError("Function missing: " + name)
        found.append(body(source, start.start(), name))
    text = "\n\n".join(found) + "\n"
    defines = [f"#undef {m[1]}\n{m[0]}\n" for m in re.finditer(r"^ *#define (\w+) +\S.*$", source, re.M)
               if re.search(r"\b" + m[1] + r"\b", text)]
    return "".join(defines) + "\n" + text.replace("unsigned long", "uint32_t")


if __name__ == "__main__":
    production, output = map(Path, sys.argv[1:])
    for source, target, names in ROLES:
        (output / target).write_text(extract((production / source).read_text(encoding="utf-8"), names),
                                     encoding="utf-8")
    source, target, first = SENSOR_CLI
    text = (production / source).read_text(encoding="utf-8")
    (output / target).write_text(body(text, text.index(first), first) + "\n", encoding="utf-8")
    source, target, first, last = PASSWORD
    text = (production / source).read_text(encoding="utf-8")
    begin = text.index(first)
    (output / target).write_text("void PasswordCli::run(const char *command, char *reply)\n{\n\tif (false) {\n" +
                                 text[begin:text.index(last, begin)] + "\t}\n}\n", encoding="utf-8")
