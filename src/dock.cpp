// SPDX-License-Identifier: GPL-2.0-or-later
#include "dock.hpp"

#include <QClipboard>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QPainter>
#include <QPalette>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

using take::Finding;
using take::Kind;
using take::Verdict;

namespace {
constexpr int kLaneHeight = 34;
constexpr int kNameHeight = 18;
constexpr int kGap = 8;
constexpr int kMostSlots = 480;

// The same red and green have to be readable in the light and in the dark themes of OBS
QColor pick(const QWidget *widget, const char *onDark, const char *onLight)
{
	const bool dark = widget->palette().color(QPalette::Window).lightness() < 128;
	return QColor(QLatin1String(dark ? onDark : onLight));
}

QColor bad(const QWidget *widget)
{
	return pick(widget, "#ff7a66", "#b3261e");
}

QColor good(const QWidget *widget)
{
	return pick(widget, "#7fd18b", "#1d6b2c");
}

QString stamp(double seconds)
{
	return QString::fromStdString(take::clock(seconds));
}

const char *keyOf(Kind kind)
{
	switch (kind) {
	case Kind::Silent:
		return "Found.Silent";
	case Kind::TalkingMuted:
		return "Found.TalkingMuted";
	case Kind::Clipping:
		return "Found.Clipping";
	case Kind::Black:
		return "Found.Black";
	case Kind::Frozen:
		return "Found.Frozen";
	case Kind::Lost:
		return "Found.Lost";
	case Kind::Disk:
		return "Found.Disk";
	}
	return "";
}
}

QString describe(const Finding &finding, const Translate &tr)
{
	QString text = tr(keyOf(finding.kind));
	return text.replace(QStringLiteral("%1"), QString::fromStdString(finding.who));
}

Lanes::Lanes(Translate tr, QWidget *parent) : QWidget(parent), tr_(std::move(tr))
{
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void Lanes::clear()
{
	lanes_.clear();
	findings_.clear();
	length_ = 0;
	perSlot_ = 1;
	count_ = 0;
	updateGeometry();
	update();
}

Lanes::Lane &Lanes::lane(const std::string &name, bool picture)
{
	for (Lane &lane : lanes_) {
		if (lane.name == name && lane.picture == picture)
			return lane;
	}
	Lane lane;
	lane.name = name;
	lane.picture = picture;
	// The picture is always the last one
	const auto place = picture || lanes_.empty() || !lanes_.back().picture ? lanes_.end() : lanes_.end() - 1;
	const auto added = lanes_.insert(place, std::move(lane));
	updateGeometry();
	return *added;
}

void Lanes::add(const take::Reading &reading)
{
	const std::size_t slot = static_cast<std::size_t>(count_ / perSlot_);

	for (const take::Sound &sound : reading.sounds) {
		Lane &to = lane(sound.name, false);
		to.slots_.resize(std::max(to.slots_.size(), slot + 1));
		const float level = static_cast<float>(std::clamp((sound.level + 60) / 60, 0.0, 1.0));
		to.slots_[slot].level = std::max(to.slots_[slot].level, level);
		to.slots_[slot].muted = sound.muted;
	}
	if (reading.picture.known) {
		Lane &to = lane("", true);
		to.slots_.resize(std::max(to.slots_.size(), slot + 1));
		to.slots_[slot].level = 1;
		to.slots_[slot].color = reading.picture.color | 0xff000000;
	}

	++count_;
	length_ = reading.time;

	// Long takes keep the same number of places, so memory and drawing stay the same
	if (count_ / perSlot_ >= kMostSlots) {
		for (Lane &lane : lanes_) {
			std::vector<Slot> half;
			for (std::size_t i = 0; i < lane.slots_.size(); i += 2) {
				Slot slot = lane.slots_[i];
				if (i + 1 < lane.slots_.size()) {
					slot.level = std::max(slot.level, lane.slots_[i + 1].level);
					slot.muted = slot.muted || lane.slots_[i + 1].muted;
				}
				half.push_back(slot);
			}
			lane.slots_ = std::move(half);
		}
		perSlot_ *= 2;
	}
	update();
}

void Lanes::setFindings(const std::vector<Finding> &findings, double length)
{
	findings_ = findings;
	length_ = length;
	update();
}

QSize Lanes::sizeHint() const
{
	const int lanes = std::max<int>(1, static_cast<int>(lanes_.size()));
	return {240, lanes * (kNameHeight + kLaneHeight + kGap)};
}

void Lanes::paintEvent(QPaintEvent *)
{
	QPainter painter(this);
	const QColor text = palette().color(QPalette::WindowText);
	const QColor red = bad(this);
	QColor ground = text;
	ground.setAlpha(22);

	if (lanes_.empty()) {
		painter.fillRect(0, kNameHeight, width(), kLaneHeight, ground);
		return;
	}

	const double places = std::max(1.0, static_cast<double>(count_) / perSlot_);
	const double step = width() / std::max(places, 60.0);
	int y = 0;

	for (const Lane &lane : lanes_) {
		const QRectF strip(0, y + kNameHeight, width(), kLaneHeight);
		const QString name = lane.picture ? tr_("Picture") : QString::fromStdString(lane.name);

		painter.setPen(text);
		painter.drawText(QRect(0, y, width(), kNameHeight), Qt::AlignLeft | Qt::AlignVCenter,
				 fontMetrics().elidedText(name, Qt::ElideRight, width()));
		painter.fillRect(strip, ground);

		for (std::size_t i = 0; i < lane.slots_.size(); ++i) {
			const Slot &slot = lane.slots_[i];
			if (slot.level < 0)
				continue;
			const double x = static_cast<double>(i) * step;
			if (lane.picture) {
				painter.fillRect(QRectF(x, strip.top(), step + 0.5, strip.height()), QColor(slot.color));
				continue;
			}
			const double height = std::max(1.0, static_cast<double>(slot.level) * (kLaneHeight - 6));
			QColor wave = slot.muted ? text : good(this);
			if (slot.muted)
				wave.setAlpha(110);
			painter.fillRect(QRectF(x, strip.center().y() - height / 2, std::max(1.0, step * 0.7), height), wave);
		}

		// Everything that is wrong gets a red frame around its time
		const double end = std::max(length_, 0.5);
		const double used = std::min<double>(width(), places * step);
		for (const Finding &finding : findings_) {
			const bool ofPicture = finding.who.empty();
			if (ofPicture != lane.picture || (!ofPicture && finding.who != lane.name))
				continue;
			const double from = finding.from / end * used;
			const double to = std::max(from + 4, finding.to / end * used);
			painter.setPen(QPen(red, 2));
			painter.setBrush(Qt::NoBrush);
			painter.drawRect(QRectF(from + 1, strip.top() + 1, std::min(to, width() - 0.0) - from - 2, strip.height() - 2));
		}
		y += kNameHeight + kLaneHeight + kGap;
	}
}

Dock::Dock(Translate tr, QWidget *parent) : QWidget(parent), tr_(std::move(tr))
{
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(12, 12, 12, 12);
	layout->setSpacing(8);

	verdict_ = new QLabel(this);
	QFont big = font();
	big.setPointSizeF(big.pointSizeF() * 1.9);
	big.setBold(true);
	verdict_->setFont(big);
	verdict_->setWordWrap(true);
	detail_ = new QLabel(this);
	detail_->setWordWrap(true);
	lanes_ = new Lanes(tr_, this);
	list_ = new QListWidget(this);
	list_->setWordWrap(true);
	list_->setSelectionMode(QAbstractItemView::NoSelection);
	list_->setFocusPolicy(Qt::TabFocus);
	list_->setAccessibleName(tr_("List"));

	copy_ = new QPushButton(tr_("Copy"), this);
	copy_->setToolTip(tr_("Copy.Tip"));
	connect(copy_, &QPushButton::clicked, this, [this] {
		QStringList lines;
		if (!file_.isEmpty())
			lines << file_;
		for (int i = 0; i < list_->count(); ++i)
			lines << list_->item(i)->text().replace(QLatin1Char('\n'), QLatin1String("  "));
		QGuiApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
	});

	notify_ = new QCheckBox(tr_("Notify"), this);
	notify_->setToolTip(tr_("Notify.Tip"));
	auto *row = new QHBoxLayout;
	auto *label = new QLabel(tr_("Silence"), this);
	label->setWordWrap(true);
	silence_ = new QSpinBox(this);
	silence_->setRange(5, 600);
	silence_->setSuffix(tr_("Seconds"));
	label->setBuddy(silence_);
	row->addWidget(label, 1);
	row->addWidget(silence_);
	setOptions(true, 30);
	const auto changed = [this] {
		if (onOptions)
			onOptions();
	};
	connect(notify_, &QCheckBox::toggled, this, changed);
	connect(silence_, qOverload<int>(&QSpinBox::valueChanged), this, changed);

	layout->addWidget(verdict_);
	layout->addWidget(detail_);
	layout->addSpacing(4);
	layout->addWidget(lanes_);
	layout->addWidget(list_, 1);
	layout->addWidget(copy_, 0, Qt::AlignLeft);
	layout->addWidget(notify_);
	layout->addLayout(row);

	setVerdict("Idle", nullptr, tr_("Idle.Detail"));
	list_->hide();
	copy_->hide();
	lanes_->hide();
	layout->addStretch(0);
}

void Dock::setOptions(bool notify, int silence)
{
	const QSignalBlocker first(notify_), second(silence_);
	notify_->setChecked(notify);
	silence_->setValue(silence);
}

void Dock::setVerdict(const char *key, const char *color, const QString &detail)
{
	QPalette colors = palette();
	if (color)
		colors.setColor(QPalette::WindowText, *color == 'b' ? bad(this) : good(this));
	verdict_->setPalette(colors);
	// The themes of OBS are style sheets, which win over palettes
	verdict_->setStyleSheet(color ? QStringLiteral("color: %1;").arg(colors.color(QPalette::WindowText).name())
				      : QString());
	verdict_->setText(tr_(key));
	detail_->setText(detail);
}

void Dock::begin()
{
	file_.clear();
	lanes_->clear();
	lanes_->show();
	list_->clear();
	list_->show();
	copy_->hide();
	setVerdict("Watching", nullptr, stamp(0));
}

void Dock::list(const take::Judge &judge)
{
	const auto &findings = judge.findings();
	for (int i = 0; i < static_cast<int>(findings.size()); ++i) {
		const Finding &finding = findings[i];
		const QString span = finding.open ? tr_("Since").replace(QStringLiteral("%1"), stamp(finding.from))
						  : stamp(finding.from) + QStringLiteral(" – ") + stamp(finding.to);
		const QString text = span + QLatin1Char('\n') + describe(finding, tr_);

		if (i >= list_->count())
			list_->addItem(text);
		else if (list_->item(i)->text() != text)
			list_->item(i)->setText(text);
	}
}

void Dock::watch(const take::Reading &reading, const take::Judge &judge)
{
	lanes_->add(reading);
	lanes_->setFindings(judge.findings(), judge.length());
	list(judge);

	const Finding *now = nullptr;
	for (const Finding &finding : judge.findings()) {
		if (finding.open)
			now = &finding;
	}
	if (now)
		setVerdict("Wrong", "b", describe(*now, tr_));
	else
		setVerdict("Watching", nullptr, stamp(judge.length()));
}

void Dock::end(const take::Judge &judge, const QString &file)
{
	file_ = file;
	lanes_->setFindings(judge.findings(), judge.length());
	list(judge);

	const QString length = tr_("Length").replace(QStringLiteral("%1"), stamp(judge.length()));
	switch (judge.verdict()) {
	case Verdict::Good:
		setVerdict("Good", "g", length);
		break;
	case Verdict::Look:
		setVerdict("Look", "b", length);
		break;
	case Verdict::Spoiled:
		setVerdict("Spoiled", "b", length);
		break;
	}
	list_->setVisible(!judge.findings().empty());
	copy_->setVisible(!judge.findings().empty());
}
