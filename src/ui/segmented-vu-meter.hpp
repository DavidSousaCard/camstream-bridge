/* CamStream Bridge — VU Meter segmentado estereo (Control Instrument v2.0).
 * Compativel com Qt 6.4.2+ (Linux GCC x64) e Qt 6.8.2+ (Windows MSVC x64). */
#pragma once

#include <QPainter>
#include <QWidget>
#include <QtGlobal>

namespace bridge::ui {

class SegmentedVuMeter : public QWidget {
	Q_OBJECT
public:
	static constexpr int kSegments = 24;

	explicit SegmentedVuMeter(QWidget *parent = nullptr) : QWidget(parent)
	{
		setAttribute(Qt::WA_OpaquePaintEvent, false);
		setMinimumHeight(14);
		setMinimumWidth(96);
	}

	void setLevels(float leftDb, float rightDb)
	{
		const int litL = dbToSegments(leftDb);
		const int litR = dbToSegments(rightDb);
		m_leftDb = leftDb;
		m_rightDb = rightDb;
		// So redesenha quando ha mudanca efetiva nos segmentos acesos.
		if (litL == m_litLeft && litR == m_litRight)
			return;
		m_litLeft = litL;
		m_litRight = litR;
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
		p.setRenderHint(QPainter::Antialiasing, false); // LEDs nitidos alinhados ao pixel

		const int gap = 2;
		const int chH = qMax(3, (height() - gap) / 2);
		const int segW = qMax(
			2, (width() - (kSegments - 1) * gap) / kSegments);

		auto drawRow = [&](int y, int lit) {
			for (int i = 0; i < kSegments; ++i) {
				QColor col;
				if (i >= lit) {
					col = QColor(0x20, 0x24, 0x2D); // Poco inativo
				} else if (i < 16) {
					col = QColor(0x1D, 0xB9, 0x54); // Nominal Green (#1DB954)
				} else if (i < 21) {
					col = QColor(0xE8, 0x96, 0x11); // Headroom Tungsten (#E89611)
				} else {
					col = QColor(0xE5, 0x35, 0x2B); // Peak Red (#E5352B)
				}
				p.fillRect(i * (segW + gap), y, segW, chH, col);
			}
		};

		drawRow(0, m_litLeft);
		drawRow(chH + gap, m_litRight);
	}

private:
	static int dbToSegments(float db)
	{
		const float norm = (db + 60.0f) / 63.0f; // -60 dB a +3 dB
		return qBound(0, static_cast<int>(norm * kSegments), kSegments);
	}

	float m_leftDb = -60.0f;
	float m_rightDb = -60.0f;
	int m_litLeft = 0;
	int m_litRight = 0;
};

} // namespace bridge::ui
