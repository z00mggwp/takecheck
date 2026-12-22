// Draws the panel without OBS, in the colors of its dark and its light theme, and checks what it says.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "../src/dock.hpp"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QRegularExpression>

#include <cmath>
#include <cstdio>
#include <functional>

using namespace take;

static QMap<QString, QString> load(const QString &path)
{
	QMap<QString, QString> texts;
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
		return texts;
	const QRegularExpression line(QStringLiteral("^([\\w.]+)=\"(.*)\"$"));
	for (const QString &one : QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'))) {
		const auto match = line.match(one.trimmed());
		if (match.hasMatch())
			texts[match.captured(1)] = match.captured(2);
	}
	return texts;
}

static double noise(double x)
{
	const double value = std::sin(x * 127.1) * 43758.5453;
	return value - std::floor(value);
}

static Reading at(double time)
{
	Reading reading;
	reading.time = time;
	const double speech = std::sin(time / 3.1) + std::sin(time / 7.7) > -0.9 ? -14 - 26 * noise(time) : -52;
	reading.sounds = {{"Mic/Aux", true, false, speech}, {"Desktop Audio", false, false, -22 - 18 * noise(time + 9) - 8 * std::sin(time / 40)}};
	// Scenes of a game: a place lasts a while, then another one follows
	const double scene = std::floor(time / 41);
	const double hue = noise(scene + 3), light = 60 + 110 * noise(scene + 5) + 14 * noise(time);
	const QColor color = QColor::fromHsvF(static_cast<float>(hue), 0.45f, static_cast<float>(light / 255));
	reading.picture = {true, light, 40, 3, color.rgb() & 0xffffff};
	reading.frames = static_cast<std::int64_t>(time * 60);
	return reading;
}

static int failures = 0;

static void check(bool right, const char *what)
{
	if (!right) {
		std::printf("wrong: %s\n", what);
		++failures;
	}
}

int main(int count, char **values)
{
	QApplication app(count, values);
	if (count < 3)
		return 2;
	const QString pictures = QString::fromLocal8Bit(values[2]);
	QDir().mkpath(pictures);

	const auto english = load(QString::fromLocal8Bit(values[1]) + "/en-US.ini");
	const auto turkish = load(QString::fromLocal8Bit(values[1]) + "/tr-TR.ini");
	check(!english.isEmpty(), "there are texts");
	check(english.keys() == turkish.keys(), "both languages have the same texts");

	const QString dark = "* { font-size: 10pt; } QWidget { background: #1d1f26; color: #fefefe; }"
			     "QListWidget { background: #272a33; border-radius: 4px; padding: 4px; } QListWidget::item { padding: 5px 4px; }"
			     "QPushButton, QSpinBox { background: #3c404d; border-radius: 4px; padding: 5px 10px; }";
	const QString light = "* { font-size: 10pt; } QWidget { background: #e5e5e5; color: #101010; }"
			      "QListWidget { background: #ffffff; border-radius: 4px; padding: 4px; } QListWidget::item { padding: 5px 4px; }"
			      "QPushButton, QSpinBox { background: #ffffff; border-radius: 4px; padding: 5px 10px; }";

	const auto make = [&](const QString &name, const QMap<QString, QString> &texts, const QString &style, double length,
			      const std::function<void(Reading &)> &change, bool finished) {
		QPalette palette;
		palette.setColor(QPalette::Window, QColor(style == dark ? "#1d1f26" : "#e5e5e5"));
		palette.setColor(QPalette::WindowText, QColor(style == dark ? "#fefefe" : "#101010"));
		QApplication::setPalette(palette);

		Dock dock([&](const char *key) {
			check(texts.contains(key), key);
			return texts.value(key);
		});
		dock.setStyleSheet(style);
		dock.resize(360, 560);
		Judge judge;
		if (length > 0) {
			dock.begin();
			for (double time = 0; time < length; time += 0.5) {
				Reading reading = at(time);
				if (change)
					change(reading);
				judge.feed(reading);
				dock.watch(reading, judge);
			}
			if (finished) {
				judge.finish(length);
				dock.end(judge, "2026-12-22 20-15-04.mkv");
			}
		}
		static_cast<QWidget &>(dock).show();
		QApplication::processEvents();
		check(dock.width() == 360, "the panel is not wider than a dock");
		QPixmap picture(dock.size() * 2);
		picture.setDevicePixelRatio(2);
		dock.render(&picture);
		check(picture.save(pictures + "/" + name + ".png"), "the picture is saved");
	};

	const auto trouble = [](Reading &reading) {
		if (reading.time > 205 && reading.time < 262)
			reading.sounds[0].muted = true;
		if (reading.time > 610 && reading.time < 668)
			reading.picture = {true, 0, 0, 0, 0};
	};
	const auto off = [](Reading &reading) { reading.sounds[0].level = kNothing; };

	make("idle", english, dark, 0, nullptr, false);
	make("watching", english, dark, 170, nullptr, false);
	make("wrong", english, dark, 230, trouble, false);
	make("look", english, dark, 1130, trouble, true);
	make("good", english, dark, 1130, nullptr, true);
	make("spoiled", english, dark, 5400, off, true);
	make("light", english, light, 1130, trouble, true);
	make("turkish", turkish, dark, 1130, trouble, true);

	std::puts(failures ? "FAILED" : "all passed");
	return failures ? 1 : 0;
}
