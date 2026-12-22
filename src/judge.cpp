// SPDX-License-Identifier: GPL-2.0-or-later
#include "judge.hpp"

#include <algorithm>
#include <cstdio>

namespace take {

namespace {
constexpr double kSilent = -60;  // below this, a microphone hears nothing
constexpr double kSpeech = -38;  // above this, somebody talks into it
constexpr double kClipped = -0.2;
constexpr double kMusicSilence = 120; // games and desktops may be quiet for a while
}

void Judge::hold(Kind kind, const std::string &who, bool bad, double need, double grace)
{
	State &state = states_[{kind, who}];
	state.seen = true;

	if (bad) {
		if (state.since < 0)
			state.since = time_;
		state.last = time_;

		if (state.open < 0 && time_ - state.since >= need) {
			state.open = static_cast<int>(findings_.size());
			findings_.push_back({kind, who, state.since, time_, true});
			begun_.push_back(findings_.back());
		}
		if (state.open >= 0)
			findings_[state.open].to = time_;
	} else if (state.since >= 0 && time_ - state.last >= grace) {
		if (state.open >= 0)
			findings_[state.open].open = false;
		state.open = -1;
		state.since = -1;
	}
}

std::vector<Finding> Judge::feed(const Reading &reading)
{
	time_ = std::max(time_, reading.time);
	begun_.clear();
	for (auto &entry : states_)
		entry.second.seen = false;

	for (const Sound &sound : reading.sounds) {
		const double heard = sound.muted ? kNothing : sound.level;

		bool talking = false;
		if (sound.microphone) {
			microphones_[sound.name] = true;
			// Words have pauses between them. Once it was told, it goes on until the microphone is back
			const State &before = states_[{Kind::TalkingMuted, sound.name}];
			const double grace = !sound.muted ? 0 : before.open >= 0 ? 1e9 : 4;
			hold(Kind::TalkingMuted, sound.name, sound.muted && sound.level > kSpeech, 1.5, grace);
			talking = before.open >= 0;
		}

		// Who talks while muted is told that, and not also that there is silence
		hold(Kind::Silent, sound.name, heard < kSilent && !talking,
		     sound.microphone ? limits_.silence : std::max(kMusicSilence, limits_.silence), 0);
		hold(Kind::Clipping, sound.name, heard >= kClipped, 1.5, 3);
	}

	if (reading.picture.known) {
		const bool black = reading.picture.brightness < 5 && reading.picture.spread < 3;
		hold(Kind::Black, "", black, limits_.black, 0);
		hold(Kind::Frozen, "", !black && reading.picture.change < 0.02, limits_.frozen, 0);
	}

	hold(Kind::Disk, "", reading.secondsLeftOnDisk >= 0 && reading.secondsLeftOnDisk < limits_.disk, 0, 10);

	// More than 1 of 50 frames lost within the last 10 seconds
	Reading small;
	small.time = reading.time;
	small.frames = reading.frames;
	small.lost = reading.lost;
	window_.push_back(small);
	while (window_.size() > 1 && time_ - window_.front().time > 10)
		window_.erase(window_.begin());
	const std::int64_t frames = reading.frames - window_.front().frames;
	const std::int64_t lost = reading.lost - window_.front().lost;
	hold(Kind::Lost, "", frames >= 60 && lost * 50 > frames, 0, 5);

	// What is no longer there cannot go on
	for (auto &entry : states_) {
		if (!entry.second.seen)
			hold(entry.first.first, entry.first.second, false, 0, 0);
	}

	return begun_;
}

void Judge::finish(double time)
{
	time_ = std::max(time_, time);
	for (Finding &finding : findings_) {
		if (finding.open)
			finding.to = time_;
		finding.open = false;
	}
	states_.clear();
}

double Judge::total(Kind kind, const std::string &who) const
{
	double sum = 0;
	for (const Finding &finding : findings_) {
		if (finding.kind == kind && finding.who == who)
			sum += finding.length();
	}
	return sum;
}

Verdict Judge::verdict() const
{
	if (findings_.empty())
		return Verdict::Good;
	if (total(Kind::Black, "") > time_ / 2)
		return Verdict::Spoiled;

	// With two microphones, one of them may be meant to be off
	bool usable = microphones_.empty();
	for (const auto &microphone : microphones_) {
		if (total(Kind::Silent, microphone.first) + total(Kind::TalkingMuted, microphone.first) <= time_ / 2)
			usable = true;
	}
	return usable ? Verdict::Look : Verdict::Spoiled;
}

std::string clock(double seconds)
{
	const int all = std::max(0, static_cast<int>(seconds));
	char text[32];

	if (all >= 3600)
		std::snprintf(text, sizeof text, "%d:%02d:%02d", all / 3600, all / 60 % 60, all % 60);
	else
		std::snprintf(text, sizeof text, "%d:%02d", all / 60, all % 60);
	return text;
}

} // namespace take
