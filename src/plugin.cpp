// Connects the judge and the panel to OBS.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "dock.hpp"
#include "judge.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <util/config-file.h>
#include <util/platform.h>

#include <QApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QPointer>
#include <QSystemTrayIcon>
#include <QTimer>

#include <atomic>
#include <cmath>
#include <cstring>
#include <list>
#include <memory>
#include <mutex>
#include <vector>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("takecheck", "en-US")

#define LOG(level, format, ...) blog(level, "[takecheck] " format, ##__VA_ARGS__)

namespace {

constexpr int kInterval = 500; // milliseconds between two readings

QString text(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

// ---- Sound ------------------------------------------------------------------------------------

// Hears a source after its filters and before the mixer, which works also while it is muted
class Ear {
public:
	Ear(obs_source_t *source, bool microphone) : weak_(obs_source_get_weak_source(source)), microphone_(microphone)
	{
		obs_source_add_audio_capture_callback(source, &Ear::hear, this);
	}

	~Ear()
	{
		if (obs_source_t *source = obs_weak_source_get_source(weak_)) {
			obs_source_remove_audio_capture_callback(source, &Ear::hear, this);
			obs_source_release(source);
		}
		obs_weak_source_release(weak_);
	}

	Ear(const Ear &) = delete;
	Ear &operator=(const Ear &) = delete;

	bool is(obs_source_t *source) const { return obs_weak_source_references_source(weak_, source); }

	bool gone() const
	{
		obs_source_t *source = obs_weak_source_get_source(weak_);
		obs_source_release(source);
		return !source;
	}

	// False if the source is gone or not part of the scene
	bool read(take::Sound &sound)
	{
		obs_source_t *source = obs_weak_source_get_source(weak_);
		if (!source)
			return false;

		const float peak = peak_.exchange(0);
		const bool active = obs_source_active(source);
		sound.name = obs_source_get_name(source);
		sound.microphone = microphone_;
		// The slider at the bottom and a source in no track do the same as mute
		sound.muted = muted_ || obs_source_muted(source) || obs_source_get_volume(source) < 0.001f ||
			      obs_source_get_audio_mixers(source) == 0;
		sound.level = peak > 0 ? 20 * std::log10(peak) : take::kNothing;
		obs_source_release(source);
		return active;
	}

private:
	static void hear(void *param, obs_source_t *, const struct audio_data *audio, bool muted)
	{
		Ear *ear = static_cast<Ear *>(param);
		float peak = 0;

		for (size_t channel = 0; channel < MAX_AV_PLANES && audio->data[channel]; ++channel) {
			const float *samples = reinterpret_cast<const float *>(audio->data[channel]);
			for (uint32_t i = 0; i < audio->frames; ++i) {
				const float value = std::fabs(samples[i]);
				if (value > peak)
					peak = value;
			}
		}
		ear->muted_ = muted;
		float last = ear->peak_;
		while (peak > last && !ear->peak_.compare_exchange_weak(last, peak)) {
		}
	}

	obs_weak_source_t *weak_;
	bool microphone_;
	std::atomic<float> peak_{0};
	std::atomic<bool> muted_{false};
};

// ---- Picture ----------------------------------------------------------------------------------

// Looks at a small copy of what is being recorded
class Eye {
public:
	Eye() { obs_add_main_rendered_callback(&Eye::rendered, this); }

	~Eye()
	{
		obs_remove_main_rendered_callback(&Eye::rendered, this);
		obs_enter_graphics();
		gs_texrender_destroy(small_);
		gs_stagesurface_destroy(stage_);
		obs_leave_graphics();
	}

	Eye(const Eye &) = delete;
	Eye &operator=(const Eye &) = delete;

	void ask() { wanted_ = true; }

	take::Picture picture()
	{
		std::lock_guard<std::mutex> lock(mutex_);
		take::Picture picture = picture_;
		picture_.known = false;
		return picture;
	}

private:
	static constexpr uint32_t kWidth = 160;
	static constexpr uint32_t kHeight = 90;

	static void rendered(void *param) { static_cast<Eye *>(param)->look(); }

	void look()
	{
		// The copy is fetched one frame later, so that OBS does not have to wait for it
		if (staged_) {
			staged_ = false;
			uint8_t *data = nullptr;
			uint32_t line = 0;
			if (gs_stagesurface_map(stage_, &data, &line)) {
				measure(data, line);
				gs_stagesurface_unmap(stage_);
			}
		}
		if (!wanted_.exchange(false))
			return;

		struct obs_video_info info;
		if (!obs_get_video_info(&info))
			return;
		if (!small_)
			small_ = gs_texrender_create(GS_BGRA, GS_ZS_NONE);
		if (!stage_)
			stage_ = gs_stagesurface_create(kWidth, kHeight, GS_BGRA);
		if (!small_ || !stage_)
			return;

		gs_texrender_reset(small_);
		if (!gs_texrender_begin(small_, kWidth, kHeight))
			return;
		struct vec4 black;
		vec4_zero(&black);
		gs_clear(GS_CLEAR_COLOR, &black, 0, 0);
		gs_ortho(0, static_cast<float>(info.base_width), 0, static_cast<float>(info.base_height), -100, 100);
		gs_blend_state_push();
		gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
		obs_render_main_texture();
		gs_blend_state_pop();
		gs_texrender_end(small_);
		gs_stage_texture(stage_, gs_texrender_get_texture(small_));
		staged_ = true;
	}

	void measure(const uint8_t *data, uint32_t line)
	{
		std::vector<uint8_t> pixels(kWidth * kHeight * 4);
		double sums[3] = {0, 0, 0}, light = 0, squares = 0, change = 0;

		for (uint32_t y = 0; y < kHeight; ++y) {
			for (uint32_t x = 0; x < kWidth * 4; x += 4) {
				const uint8_t *from = data + y * line + x;
				uint8_t *to = &pixels[(y * kWidth * 4) + x];
				double sum = 0;
				for (int i = 0; i < 3; ++i) {
					to[i] = from[i];
					sums[i] += from[i];
					sum += from[i];
					if (!last_.empty())
						change += std::abs(int(from[i]) - int(last_[y * kWidth * 4 + x + i]));
				}
				light += sum / 3;
				squares += sum / 3 * sum / 3;
			}
		}

		const double count = kWidth * kHeight;
		take::Picture picture;
		picture.known = true;
		picture.brightness = light / count;
		picture.spread = std::sqrt(std::max(0.0, squares / count - picture.brightness * picture.brightness));
		picture.change = last_.empty() ? 255 : change / count / 3;
		picture.color = uint32_t(sums[2] / count) << 16 | uint32_t(sums[1] / count) << 8 | uint32_t(sums[0] / count);
		last_ = std::move(pixels);

		std::lock_guard<std::mutex> lock(mutex_);
		picture_ = picture;
	}

	std::atomic<bool> wanted_{false};
	bool staged_ = false;
	gs_texrender_t *small_ = nullptr;
	gs_stagesurf_t *stage_ = nullptr;
	std::vector<uint8_t> last_;
	std::mutex mutex_;
	take::Picture picture_;
};

// ---- A take -----------------------------------------------------------------------------------

// Microphones have ids such as wasapi_input_capture, pulse_input_capture and coreaudio_input_capture
bool isMicrophone(const char *id)
{
	return strstr(id, "input_capture") != nullptr;
}

bool isSound(const char *id)
{
	return strstr(id, "output_capture") != nullptr || strcmp(id, "sck_audio_capture") == 0;
}

class Take {
public:
	explicit Take(Dock *dock) : dock_(dock), judge_(limits(dock))
	{
		recording_ = obs_frontend_recording_active();
		output_ = recording_ ? obs_frontend_get_recording_output() : obs_frontend_get_streaming_output();
		firstLost_ = lost();
		firstFrames_ = obs_get_total_frames();
		watch_.start();
		dock_->begin();
		listen();
		eye_.ask();
	}

	~Take() { obs_output_release(output_); }

	Take(const Take &) = delete;
	Take &operator=(const Take &) = delete;

	bool ofRecording() const { return recording_; }

	void read()
	{
		// The times have to be those of the file, which has no pauses
		if (recording_ && obs_frontend_recording_paused()) {
			before_ += watch_.isValid() ? watch_.elapsed() : 0;
			watch_.invalidate();
			return;
		}
		if (!watch_.isValid())
			watch_.start();

		listen();

		take::Reading reading;
		reading.time = seconds();
		for (auto &ear : ears_) {
			take::Sound sound;
			if (ear->read(sound))
				reading.sounds.push_back(sound);
		}
		reading.picture = eye_.picture();
		eye_.ask();
		reading.frames = static_cast<std::int64_t>(obs_get_total_frames()) - firstFrames_;
		reading.lost = lost() - firstLost_;
		if (recording_)
			reading.secondsLeftOnDisk = secondsLeft(reading.time);

		for (const take::Finding &finding : judge_.feed(reading))
			tell(finding);
		dock_->watch(reading, judge_);
	}

	void end()
	{
		judge_.finish(seconds());
		QString file;
		if (recording_) {
			if (char *path = obs_frontend_get_last_recording()) {
				file = QFileInfo(QString::fromUtf8(path)).fileName();
				bfree(path);
			}
		}
		dock_->end(judge_, file);
		for (const take::Finding &finding : judge_.findings())
			LOG(LOG_INFO, "%s - %s: %s", take::clock(finding.from).c_str(), take::clock(finding.to).c_str(),
			    describe(finding, text).toUtf8().constData());
		LOG(LOG_INFO, "take of %s ended with %d findings", take::clock(judge_.length()).c_str(),
		    static_cast<int>(judge_.findings().size()));
	}

private:
	static take::Limits limits(const Dock *dock)
	{
		take::Limits limits;
		limits.silence = dock->silence();
		return limits;
	}

	double seconds() const { return (before_ + (watch_.isValid() ? watch_.elapsed() : 0)) / 1000.0; }

	// Sources can be added and removed while recording
	void listen()
	{
		ears_.remove_if([](const std::unique_ptr<Ear> &ear) { return ear->gone(); });
		obs_enum_sources(
			[](void *param, obs_source_t *source) {
				auto *ears = static_cast<std::list<std::unique_ptr<Ear>> *>(param);
				const char *id = obs_source_get_unversioned_id(source);
				const bool microphone = id && isMicrophone(id);

				if (!id || (!microphone && !isSound(id)))
					return true;
				for (const auto &ear : *ears) {
					if (ear->is(source))
						return true;
				}
				ears->push_back(std::make_unique<Ear>(source, microphone));
				return true;
			},
			&ears_);
	}

	std::int64_t lost() const
	{
		video_t *video = obs_get_video();
		return static_cast<std::int64_t>(obs_get_lagged_frames()) +
		       (video ? video_output_get_skipped_frames(video) : 0) +
		       (output_ ? obs_output_get_frames_dropped(output_) : 0);
	}

	double secondsLeft(double time) const
	{
		const double written = output_ ? static_cast<double>(obs_output_get_total_bytes(output_)) : 0;
		char *path = obs_frontend_get_current_record_output_path();
		if (!path)
			return -1;
		const std::uint64_t space = os_get_free_disk_space(path);
		bfree(path);
		// The first seconds say little about the rate
		if (time < 10 || written <= 0 || space == 0)
			return -1;
		return static_cast<double>(space) / (written / time);
	}

	void tell(const take::Finding &finding)
	{
		const QString what = describe(finding, text);
		LOG(LOG_WARNING, "at %s: %s", take::clock(finding.from).c_str(), what.toUtf8().constData());

		if (!dock_->notify())
			return;
		auto *tray = static_cast<QSystemTrayIcon *>(obs_frontend_get_system_tray());
		if (tray && tray->isVisible())
			tray->showMessage(text("Wrong"), what, QSystemTrayIcon::Warning, 8000);
	}

	Dock *dock_;
	take::Judge judge_;
	Eye eye_;
	std::list<std::unique_ptr<Ear>> ears_;
	obs_output_t *output_ = nullptr;
	bool recording_ = false;
	QElapsedTimer watch_;
	qint64 before_ = 0;
	std::int64_t firstLost_ = 0;
	std::int64_t firstFrames_ = 0;
};

// ---- The plugin -------------------------------------------------------------------------------

QPointer<Dock> dock;
QPointer<QTimer> timer;
std::unique_ptr<Take> current;

void begin()
{
	if (!dock || current)
		return;
	current = std::make_unique<Take>(dock);
	timer->start(kInterval);
}

void end()
{
	if (!current)
		return;
	timer->stop();
	current->end();
	current.reset();
}

char *optionsPath()
{
	return obs_module_config_path("options.json");
}

void loadOptions()
{
	char *path = optionsPath();
	if (obs_data_t *data = obs_data_create_from_json_file(path)) {
		obs_data_set_default_bool(data, "notify", true);
		obs_data_set_default_int(data, "silence", 30);
		dock->setOptions(obs_data_get_bool(data, "notify"), static_cast<int>(obs_data_get_int(data, "silence")));
		obs_data_release(data);
	}
	bfree(path);
}

void saveOptions()
{
	char *folder = obs_module_config_path("");
	char *path = optionsPath();
	obs_data_t *data = obs_data_create();

	os_mkdirs(folder);
	obs_data_set_bool(data, "notify", dock->notify());
	obs_data_set_int(data, "silence", dock->silence());
	obs_data_save_json(data, path);
	obs_data_release(data);
	bfree(path);
	bfree(folder);
}

void onEvent(enum obs_frontend_event event, void *)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_RECORDING_STARTED:
		// The times shall fit the file, so a recording takes over from the stream
		end();
		begin();
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STARTED:
		begin();
		break;
	case OBS_FRONTEND_EVENT_RECORDING_STOPPED:
		if (current && current->ofRecording())
			end();
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
		if (current && !current->ofRecording())
			end();
		break;
	case OBS_FRONTEND_EVENT_EXIT:
		if (timer)
			timer->stop();
		current.reset();
		break;
	default:
		break;
	}
}

} // namespace

bool obs_module_load(void)
{
	auto *window = static_cast<QWidget *>(obs_frontend_get_main_window());
	if (!window)
		return false;

	dock = new Dock(text, window);
	timer = new QTimer(dock);
	QObject::connect(timer, &QTimer::timeout, dock, [] {
		if (current)
			current->read();
	});
	loadOptions();
	dock->onOptions = saveOptions;

	if (!obs_frontend_add_dock_by_id("takecheck", obs_module_text("Title"), dock)) {
		delete dock;
		return false;
	}
	obs_frontend_add_event_callback(onEvent, nullptr);
	LOG(LOG_INFO, "loaded");
	return true;
}

void obs_module_unload(void)
{
	obs_frontend_remove_event_callback(onEvent, nullptr);
	current.reset();
}

MODULE_EXPORT const char *obs_module_description(void)
{
	return "Tells whether a recording can be used: muted microphones, silence, a black picture and lost frames";
}
