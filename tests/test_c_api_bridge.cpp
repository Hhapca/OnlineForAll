#include "test.h"

extern "C" int RunCApiTest(void);

TEST(CApi_OverRealSockets) { CHECK(RunCApiTest() == 0); }
