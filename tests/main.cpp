#include "test.h"

#include <chrono>
#include <cstring>

int Failures = 0;
std::vector<TestCase>& AllTests() { static std::vector<TestCase> tests; return tests; }

/** Without arguments all the tests; with one, only those whose name contains it. */
int main(int argc, char** argv)
{
	int run = 0, bad = 0;
	for (const TestCase& t : AllTests())
	{
		if (argc > 1 && !std::strstr(t.name, argv[1])) { continue; }
		const int before = Failures;
		const auto start = std::chrono::steady_clock::now();
		t.run();
		const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
		const bool good = Failures == before;
		std::printf("%s  %-44s %lld ms\n", good ? "ok  " : "FAIL", t.name, static_cast<long long>(ms));
		std::fflush(stdout);
		++run;
		bad += !good;
	}
	std::printf("\n%d tests, %d failed\n", run, bad);
	return bad || !run ? 1 : 0;
}
