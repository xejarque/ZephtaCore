// text_add_line() (helpers/ui/text_line.h): the neighbours list of the joystick's repeater admin screen.
#include "test.h"
#include "text_line.h"

#include <cstring>
#include <string>

TEST(ui_text_lines, "ZTC-UITEXT-001", "Lines are separated by one line break, with none before the first") {
	char text[32] = "";
	CHECK(text_add_line(text, sizeof(text), "one"));
	CHECK(text_add_line(text, sizeof(text), "two"));
	CHECK(std::strcmp(text, "one\ntwo") == 0);
}

TEST(ui_text_full, "ZTC-UITEXT-002", "A neighbour that does not fit is left out whole, and nothing is written past the text") {
	struct { char text[256]; char guard[64]; } b;
	std::memset(&b, 0x5A, sizeof(b));
	b.text[0] = '\0';
	const std::string line = std::string(31, 'N') + " 1000m -32dB";    // the longest name, 43 characters
	int n = 0;
	while (n < 20 && text_add_line(b.text, sizeof(b.text), line.c_str())) n++;
	CHECK(n == 5);                                                     // 5 * 43 + 4 = 219; a sixth needs 263
	CHECK(std::strlen(b.text) == 219);
	for (char c : b.guard) CHECK(c == 0x5A);
}

TEST(ui_text_exact, "ZTC-UITEXT-003", "A line that fills the text to its last byte fits; one more character does not") {
	char text[8] = "";
	CHECK(text_add_line(text, sizeof(text), "abc"));
	CHECK(!text_add_line(text, sizeof(text), "defg"));
	CHECK(text_add_line(text, sizeof(text), "def"));
	CHECK(std::strcmp(text, "abc\ndef") == 0);
	CHECK(!text_add_line(text, sizeof(text), ""));
}
