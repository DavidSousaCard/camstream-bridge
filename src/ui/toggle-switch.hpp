/* CamStream Bridge — Toggle Switch Tungstenio (Control Instrument v2.0).
 * Compativel com Qt 6.4.2+ (Linux GCC x64) e Qt 6.8.2+ (Windows MSVC x64). */
#pragma once

#include <QAbstractButton>
#include <QPainter>

namespace bridge::ui {

class ToggleSwitch : public QAbstractButton {
	Q_OBJECT
public:
	explicit ToggleSwitch(QWidget *parent = nullptr)
		: QAbstractButton(parent)
	{
		setCheckable(true);
		setCursor(Qt::PointingHandCursor);
		setFixedSize(40, 20);
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing, true);

		const QRect r = rect().adjusted(1, 1, -1, -1);
		QColor track = isChecked() ? QColor(0xE8, 0x96, 0x11)
					   : QColor(0x1C, 0x20, 0x29);
		QColor border = isChecked() ? QColor(0xE8, 0x96, 0x11)
					    : QColor(0x2A, 0x2F, 0x3A);
		if (!isEnabled()) {
			track.setAlpha(110);
			border.setAlpha(110);
		}

		p.setPen(QPen(border, 1));
		p.setBrush(track);
		p.drawRoundedRect(r, r.height() / 2.0, r.height() / 2.0);

		const int d = r.height() - 4;
		const int x = isChecked() ? (r.right() - d - 2) : (r.left() + 2);
		p.setPen(Qt::NoPen);
		p.setBrush(QColor(0xF2, 0xF4, 0xF7));
		p.drawEllipse(x, r.top() + 2, d, d);
	}
};

} // namespace bridge::ui
