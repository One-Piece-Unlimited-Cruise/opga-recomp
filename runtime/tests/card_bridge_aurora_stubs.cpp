// The two aurora core globals the CARD sources read (aurora.cpp defines them in the real build, together with the
// renderer this test does not need). userPath stays null, so aurora puts the card under the current directory.
#include <aurora/aurora.h>

namespace aurora {
AuroraConfig g_config{};
char g_gameName[4]{};
} // namespace aurora
