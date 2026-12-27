// cli_text_line (adapters/usb/cli_text_line.h): a console line of the companion runs whole or not at all.
#include "test.h"
#include <adapters/usb/cli_text_line.h>

#include <string>

namespace {
struct Line {
	cli_text_line l{};
	char buf[256] = {};
	size_t echoed = 0;
	void type(const std::string &s) { for (char c : s) echoed += cli_text_line_add(&l, buf, sizeof(buf), c); }
	std::string text() const { return std::string(buf, l.len); }
};
}  // namespace

TEST(cli_line_key, "ZTC-CLILINE-001", "\"set prv.key\" with its 128 digits fits in a line") {
	Line x;
	const std::string cmd = "set prv.key " + std::string(128, 'a');
	x.type(cmd);
	CHECK(!x.l.too_long && x.text() == cmd && x.echoed == cmd.size());
}

TEST(cli_line_long, "ZTC-CLILINE-002", "A line of 255 characters fits; one more marks it, with no echo and no write, until the line ends") {
	Line x;
	x.type(std::string(255, 'a'));
	CHECK(!x.l.too_long && x.l.len == 255);
	x.type("bc");
	CHECK(x.l.too_long && x.l.len == 255 && x.echoed == 255 && x.buf[255] == 0);
	cli_text_line_reset(&x.l);
	x.type("ver");
	CHECK(!x.l.too_long && x.text() == "ver");
}
