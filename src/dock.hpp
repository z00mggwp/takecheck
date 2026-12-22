// The panel. It knows nothing about OBS either, so its pictures can be made without it.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "judge.hpp"

#include <QCheckBox>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QWidget>

#include <functional>
#include <vector>

using Translate = std::function<QString(const char *)>;

QString describe(const take::Finding &finding, const Translate &tr);

// Draws the take from left to right: every sound as a wave, the picture as stripes of its colors
class Lanes : public QWidget {
public:
	explicit Lanes(Translate tr, QWidget *parent = nullptr);

	void clear();
	void add(const take::Reading &reading);
	void setFindings(const std::vector<take::Finding> &findings, double length);
	QSize sizeHint() const override;
	QSize minimumSizeHint() const override { return sizeHint(); }

protected:
	void paintEvent(QPaintEvent *event) override;

private:
	struct Slot {
		float level = -1; // -1: was not there
		bool muted = false;
		QRgb color = 0;
	};
	struct Lane {
		std::string name;
		bool picture = false;
		std::vector<Slot> slots_;
	};

	Lane &lane(const std::string &name, bool picture);

	Translate tr_;
	std::vector<Lane> lanes_;
	std::vector<take::Finding> findings_;
	double length_ = 0;
	int perSlot_ = 1; // readings that share one slot
	int count_ = 0;
};

class Dock : public QWidget {
public:
	explicit Dock(Translate tr, QWidget *parent = nullptr);

	void begin();
	void watch(const take::Reading &reading, const take::Judge &judge);
	void end(const take::Judge &judge, const QString &file);

	bool notify() const { return notify_->isChecked(); }
	int silence() const { return silence_->value(); }
	void setOptions(bool notify, int silence);
	std::function<void()> onOptions;

private:
	void list(const take::Judge &judge);
	void setVerdict(const char *key, const char *color, const QString &detail);

	Translate tr_;
	QLabel *verdict_;
	QLabel *detail_;
	Lanes *lanes_;
	QListWidget *list_;
	QPushButton *copy_;
	QCheckBox *notify_;
	QSpinBox *silence_;
	QString file_;
};
