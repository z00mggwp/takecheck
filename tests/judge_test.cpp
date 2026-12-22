// SPDX-License-Identifier: GPL-2.0-or-later
#include "../src/judge.hpp"

#include <cstdio>
#include <cstdlib>
#include <functional>

using namespace take;

static int failures = 0;

#define CHECK(what)                                                    \
	do {                                                           \
		if (!(what)) {                                         \
			std::printf("line %d: %s\n", __LINE__, #what); \
			++failures;                                    \
		}                                                      \
	} while (0)

// Two readings a second, as in OBS
static int run(Judge &judge, double from, double to, const std::function<void(Reading &)> &change = nullptr)
{
	int begun = 0;
	for (double time = from; time < to; time += 0.5) {
		Reading reading;
		reading.time = time;
		reading.sounds = {{"Mic", true, false, -20}, {"Desktop", false, false, -25}};
		reading.picture = {true, 100, 40, 3, 0x336699};
		reading.frames = static_cast<std::int64_t>(time * 60);
		if (change)
			change(reading);
		begun += static_cast<int>(judge.feed(reading).size());
	}
	return begun;
}

static bool near(double a, double b)
{
	return a > b - 0.6 && a < b + 0.6;
}

int main()
{
	{
		Judge judge;
		run(judge, 0, 600);
		judge.finish(600);
		CHECK(judge.findings().empty());
		CHECK(judge.verdict() == Verdict::Good);
		CHECK(near(judge.length(), 600));
	}
	{ // The microphone is off from the start
		Judge judge;
		CHECK(run(judge, 0, 100, [](Reading &r) { r.sounds[0].level = kNothing; }) == 1);
		judge.finish(100);
		CHECK(judge.findings().size() == 1);
		CHECK(judge.findings()[0].kind == Kind::Silent && judge.findings()[0].who == "Mic");
		CHECK(near(judge.findings()[0].from, 0) && near(judge.findings()[0].to, 100));
		CHECK(!judge.findings()[0].open);
		CHECK(judge.verdict() == Verdict::Spoiled);
	}
	{ // Nobody says anything for 20 seconds
		Judge judge;
		run(judge, 0, 30);
		run(judge, 30, 50, [](Reading &r) { r.sounds[0].level = -80; });
		run(judge, 50, 90);
		CHECK(judge.findings().empty());
	}
	{ // Talks although muted, with pauses. This has to be told soon
		Judge judge;
		run(judge, 0, 30);
		const auto muted = [](Reading &r) {
			r.sounds[0].muted = true;
			r.sounds[0].level = static_cast<int>(r.time * 2) % 5 < 2 ? -70 : -20;
		};
		CHECK(run(judge, 30, 34, muted) == 1);
		CHECK(run(judge, 34, 50, muted) == 0);
		run(judge, 50, 90);
		CHECK(judge.findings().size() == 1);
		CHECK(judge.findings()[0].kind == Kind::TalkingMuted);
		CHECK(near(judge.findings()[0].from, 31) && judge.findings()[0].to < 50);
		CHECK(judge.verdict() == Verdict::Look);
	}
	{ // Long pauses while muted are still the same mistake
		Judge judge;
		run(judge, 0, 100, [](Reading &r) {
			r.sounds[0].muted = true;
			r.sounds[0].level = static_cast<int>(r.time) % 50 < 5 ? -20 : -70;
		});
		judge.finish(100);
		CHECK(judge.findings().size() == 1);
		CHECK(judge.findings()[0].kind == Kind::TalkingMuted);
		CHECK(judge.verdict() == Verdict::Spoiled);
	}
	{ // Muted and quiet is meant so, until it takes long
		Judge judge;
		const auto muted = [](Reading &r) {
			r.sounds[0].muted = true;
			r.sounds[0].level = -65;
		};
		CHECK(run(judge, 0, 20, muted) == 0);
		CHECK(run(judge, 20, 40, muted) == 1);
		CHECK(judge.findings()[0].kind == Kind::Silent);
	}
	{ // One of two microphones is off. The desktop may be quiet for longer
		Judge judge;
		run(judge, 0, 100, [](Reading &r) {
			r.sounds[1].level = kNothing;
			r.sounds.push_back({"Second", true, true, kNothing});
		});
		judge.finish(100);
		CHECK(judge.findings().size() == 1 && judge.findings()[0].who == "Second");
		CHECK(judge.verdict() == Verdict::Look);
	}
	{ // Too loud
		Judge judge;
		run(judge, 0, 10);
		run(judge, 10, 10.5, [](Reading &r) { r.sounds[0].level = 0; });
		run(judge, 10.5, 20);
		CHECK(judge.findings().empty());
		run(judge, 20, 24, [](Reading &r) { r.sounds[0].level = 0; });
		CHECK(judge.findings().size() == 1 && judge.findings()[0].kind == Kind::Clipping);
	}
	{ // Black, then the picture stands still
		Judge judge;
		run(judge, 0, 10);
		run(judge, 10, 12, [](Reading &r) { r.picture = {true, 0, 0, 0, 0}; });
		run(judge, 12, 20);
		CHECK(judge.findings().empty());
		run(judge, 20, 30, [](Reading &r) { r.picture = {true, 0, 0, 0, 0}; });
		run(judge, 30, 100, [](Reading &r) { r.picture.change = 0; });
		run(judge, 100, 110);
		CHECK(judge.findings().size() == 2);
		CHECK(judge.findings()[0].kind == Kind::Black && near(judge.findings()[0].length(), 9.5));
		CHECK(judge.findings()[1].kind == Kind::Frozen && !judge.findings()[1].open);
		// A dark game is not black
		run(judge, 110, 200, [](Reading &r) { r.picture = {true, 4, 6, 1, 0x040404}; });
		CHECK(judge.findings().size() == 2);
	}
	{ // Mostly black
		Judge judge;
		run(judge, 0, 60, [](Reading &r) { r.picture = {true, 0, 0, 0, 0}; });
		judge.finish(60);
		CHECK(judge.verdict() == Verdict::Spoiled);
	}
	{ // Frames get lost for a while. Those of an earlier recording do not count
		Judge judge;
		std::int64_t lost = 1000;
		const auto all = [&](Reading &r) { r.lost = lost; };
		run(judge, 0, 30, all);
		CHECK(judge.findings().empty());
		run(judge, 30, 40, [&](Reading &r) { r.lost = lost += 3; });
		run(judge, 40, 70, all);
		CHECK(judge.findings().size() == 1 && judge.findings()[0].kind == Kind::Lost);
		CHECK(!judge.findings()[0].open);
	}
	{ // The disk gets full
		Judge judge;
		CHECK(run(judge, 0, 60, [](Reading &r) { r.secondsLeftOnDisk = 630 - r.time; }) == 1);
		CHECK(near(judge.findings()[0].from, 30.5));
		CHECK(judge.findings()[0].open);
	}
	{ // A source is taken away
		Judge judge;
		run(judge, 0, 40, [](Reading &r) { r.sounds[0].level = kNothing; });
		run(judge, 40, 60, [](Reading &r) { r.sounds.clear(); });
		CHECK(judge.findings().size() == 1 && !judge.findings()[0].open);
		CHECK(near(judge.findings()[0].to, 39.5));
	}
	CHECK(clock(75) == "1:15");
	CHECK(clock(3700) == "1:01:40");
	CHECK(clock(-3) == "0:00");

	std::puts(failures ? "FAILED" : "all passed");
	return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
