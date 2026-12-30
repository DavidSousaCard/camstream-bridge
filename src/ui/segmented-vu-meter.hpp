/* CamStream Bridge — VU Meter segmentado estereo (Qt 6.4+ QPainter). */
#pragma once

#include <QPainter>
#include <QWidget>
#include <QtGlobal>
#include <cmath>

namespace bridge::ui {

class SegmentedVuMeter : public QWidget {
	Q_OBJECT
public:
	explicit SegmentedVuMeter(QWidget *parent = nullptr) : QWidget(parent)
	{
		setAttribute(Qt::WA_OpaquePaintEvent, false);
		setMinimumHeight(14);
		setMinimumWidth(96);
	}

	void setLevels(float leftDb, float rightDb)
	{
		if (std::fabs(leftDb - m_leftDb) < 0.3f &&
		    std::fabs(rightDb - m_rightDb) < 0.3f)
			return;
		m_leftDb = leftDb;
		m_rightDb = rightDb;
		update();
	}

	void setLevelDb(float db, bool muted)
	{
		const float eff = muted ? -60.0f : db;
		setLevels(eff, eff);
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);

		const int numSegments = 24;
		const int gap = 2;
		const int h = qMax(3, (height() - gap) / 2);
		const int segW = qMax(
			2, (width() - (numSegments - 1) * gap) / numSegments);

		auto drawChannel = [&](int yOffset, float db) {
			const float norm = (db + 60.0f) / 63.0f;
			const int activeCount = qBound(
				0, static_cast<int>(norm * numSegments),
				numSegments);

			for (int i = 0; i < numSegments; ++i) {
				QRectF rect(i * (segW + gap), yOffset, segW, h);
				QColor col;
				if (i < 15)
					col = QColor(0x22, 0xC5, 0x5E);
				else if (i < 20)
					col = QColor(0xF5, 0x9E, 0x0B);
				else
					col = QColor(0xFF, 0x3B, 0x30);

				if (i >= activeCount)
					col.setAlpha(28);
				p.setPen(Qt::NoPen);
				p.setBrush(col);
				p.drawRoundedRect(rect, 1.5, 1.5);
			}
		};

		drawChannel(0, m_leftDb);
		drawChannel(h + gap, m_rightDb);
	}

private:
	float m_leftDb = -60.0f;
	float m_rightDb = -60.0f;
};

} // namespace bridge::ui
