/* CamStream Bridge — Toggle Switch ambar customizado (Qt 6.4+ QPainter). */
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
		setFixedSize(44, 24);
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);

		const QRect r = rect().adjusted(1, 1, -1, -1);
		QColor trackCol = isChecked() ? QColor(0xF5, 0x9E, 0x0B)
					      : QColor(0x22, 0x25, 0x2E);
		if (!isEnabled())
			trackCol.setAlpha(110);

		p.setPen(QPen(QColor(255, 255, 255, 22), 1));
		p.setBrush(trackCol);
		p.drawRoundedRect(r, r.height() / 2.0, r.height() / 2.0);

		const int d = r.height() - 4;
		const int x = isChecked() ? (r.right() - d - 2) : (r.left() + 2);
		p.setPen(Qt::NoPen);
		p.setBrush(Qt::white);
		p.drawEllipse(x, r.top() + 2, d, d);
	}
};

} // namespace bridge::ui
