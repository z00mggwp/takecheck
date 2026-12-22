// takecheck: tells whether a take can be used. This part knows nothing about OBS, so it can be tested alone.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace take {

enum class Kind { Silent, TalkingMuted, Clipping, Black, Frozen, Lost, Disk };

constexpr double kNothing = -120.0; // dB

struct Sound {
	std::string name;
	bool microphone = false;
	bool muted = false;       // nothing of it gets into the file
	double level = kNothing;  // loudest moment since the last reading, in dB, as if it were not muted
};

struct Picture {
	bool known = false;
	double brightness = 0; // 0 to 255
	double spread = 0;     // how much the picture varies from place to place
	double change = 0;     // how much it differs from the reading before
	std::uint32_t color = 0; // average, 0xRRGGBB
};

struct Reading {
	double time = 0; // seconds since the start of the file
	std::vector<Sound> sounds;
	Picture picture;
	double secondsLeftOnDisk = -1; // less than 0: not known
	std::int64_t frames = 0;       // all until now
	std::int64_t lost = 0;
};

struct Finding {
	Kind kind = Kind::Silent;
	std::string who;
	double from = 0;
	double to = 0;
	bool open = false; // still going on
	double length() const { return to - from; }
};

struct Limits {
	double silence = 30; // seconds without any sound from a microphone
	double black = 4;
	double frozen = 60;
	double disk = 600; // seconds that still fit
};

enum class Verdict { Good, Look, Spoiled };

class Judge {
public:
	explicit Judge(Limits limits = {}) : limits_(limits) {}

	// Returns what has just begun
	std::vector<Finding> feed(const Reading &reading);
	void finish(double time);

	const std::vector<Finding> &findings() const { return findings_; }
	Verdict verdict() const;
	double length() const { return time_; }

private:
	struct State {
		double since = -1;
		double last = -1;
		int open = -1;
		bool seen = false;
	};

	void hold(Kind kind, const std::string &who, bool bad, double need, double grace);
	double total(Kind kind, const std::string &who) const;

	Limits limits_;
	double time_ = 0;
	std::map<std::pair<Kind, std::string>, State> states_;
	std::map<std::string, bool> microphones_;
	std::vector<Finding> findings_;
	std::vector<Finding> begun_;
	std::vector<Reading> window_;
};

// 75 -> "1:15", 3700 -> "1:01:40"
std::string clock(double seconds);

} // namespace take
