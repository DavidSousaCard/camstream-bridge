/* CamStream Bridge — tema Liquid Glass Dark Broadcast (Qt 6.4+ / 6.8+)
 * e icones dinamicos da bandeja com o icone oficial embutido. */
#pragma once

#include "app-icon-data.hpp"

#include <QColor>
#include <QIcon>
#include <QPainter>
#include <QPixmap>
#include <QProxyStyle>
#include <QString>
#include <QStyleOption>

namespace bridge::ui {

inline constexpr const char *kAppVersion = "2.2.0";

namespace color {
inline constexpr const char *kBgMain = "#050608";
inline constexpr const char *kBgSidebar = "#0D0F14";
inline constexpr const char *kBgCard = "#141720";
inline constexpr const char *kBorder = "#262A36";
inline constexpr const char *kTextPrimary = "#FFFFFF";
inline constexpr const char *kTextSecondary = "#9CA3AF";
inline constexpr const char *kAccent = "#F59E0B";
inline constexpr const char *kProgram = "#FF3B30";
inline constexpr const char *kPreviewBg = "#163826";
inline constexpr const char *kPreviewText = "#22C55E";
inline constexpr const char *kStandbyBg = "#1D202A";
} // namespace color

enum class TrayIndicator {
	Gray,  // aguardando sem camera
	Amber, // aguardando / fonte pronta
	Green, // no ar
	Red,   // sem sinal / alerta
};

inline QPixmap makeBaseAppPixmap(int size = 64)
{
	QPixmap base;
	if (base.loadFromData(kAppIconPng,
			      static_cast<unsigned int>(kAppIconPngSize),
			      "PNG")) {
		return base.scaled(size, size, Qt::KeepAspectRatio,
				   Qt::SmoothTransformation);
	}
	QPixmap fallback(size, size);
	fallback.fill(Qt::transparent);
	QPainter p(&fallback);
	p.setRenderHint(QPainter::Antialiasing, true);
	p.setPen(QPen(QColor(color::kBorder), 3));
	p.setBrush(QColor(color::kBgCard));
	p.drawRoundedRect(4, 4, size - 8, size - 8, 12, 12);
	return fallback;
}

inline QIcon makeWindowIcon()
{
	QIcon ic;
	ic.addPixmap(makeBaseAppPixmap(32));
	ic.addPixmap(makeBaseAppPixmap(64));
	ic.addPixmap(makeBaseAppPixmap(128));
	return ic;
}

// Mantido para qualquer QCheckBox residual (ex.: dialogos nativos Qt).
class BridgeStyle : public QProxyStyle {
public:
	using QProxyStyle::QProxyStyle;

	void drawPrimitive(PrimitiveElement element,
			   const QStyleOption *option, QPainter *painter,
			   const QWidget *widget = nullptr) const override
	{
		if (element == PE_IndicatorCheckBox && option) {
			painter->save();
			painter->setRenderHint(QPainter::Antialiasing, true);
			const QRect r = option->rect.adjusted(1, 1, -1, -1);
			const bool checked =
				(option->state & QStyle::State_On) != 0;
			if (checked) {
				painter->setPen(QPen(QColor(color::kAccent), 1.5));
				painter->setBrush(QColor(color::kAccent));
				painter->drawRoundedRect(r, 4, 4);
				QPen checkPen(QColor("#090B0F"), 2.2,
					      Qt::SolidLine, Qt::RoundCap,
					      Qt::RoundJoin);
				painter->setPen(checkPen);
				const qreal x = r.x();
				const qreal y = r.y();
				const qreal w = r.width();
				const qreal h = r.height();
				painter->drawLine(
					QPointF(x + w * 0.22, y + h * 0.52),
					QPointF(x + w * 0.43, y + h * 0.74));
				painter->drawLine(
					QPointF(x + w * 0.43, y + h * 0.74),
					QPointF(x + w * 0.78, y + h * 0.28));
			} else {
				painter->setPen(QPen(QColor("#3F4554"), 1.5));
				painter->setBrush(QColor("#090B10"));
				painter->drawRoundedRect(r, 4, 4);
			}
			painter->restore();
			return;
		}
		QProxyStyle::drawPrimitive(element, option, painter, widget);
	}
};

inline QIcon makeAppIcon(TrayIndicator indicator = TrayIndicator::Amber)
{
	QPixmap pm = makeBaseAppPixmap(64);
	QPainter p(&pm);
	p.setRenderHint(QPainter::Antialiasing, true);

	QColor dotColor("#8E96A4");
	switch (indicator) {
	case TrayIndicator::Green:
		dotColor = QColor(color::kPreviewText);
		break;
	case TrayIndicator::Amber:
		dotColor = QColor(color::kAccent);
		break;
	case TrayIndicator::Red:
		dotColor = QColor(color::kProgram);
		break;
	case TrayIndicator::Gray:
		dotColor = QColor("#8E96A4");
		break;
	}
	p.setPen(QPen(QColor(color::kBgMain), 3.0));
	p.setBrush(dotColor);
	p.drawEllipse(QPointF(51.0, 51.0), 10.0, 10.0);

	return QIcon(pm);
}

inline QString buildAppStylesheet()
{
	return QString::fromUtf8(R"(
/* CAMSTREAM BRIDGE — LIQUID GLASS DARK BROADCAST THEME (Qt 6.4+ / 6.8+) */
QMainWindow, QWidget#centralWidget, QDialog, QMessageBox {
    background-color: #050608;
    color: #FFFFFF;
    font-family: "Segoe UI Variable", "Inter", "Segoe UI", "Ubuntu", sans-serif;
    font-size: 13px;
}

QFrame#spectralStrip {
    min-height: 3px;
    max-height: 3px;
    border: none;
    background: qlineargradient(x1:0, y1:0, x2:1, y2:0,
        stop:0 #FF3B30,
        stop:0.25 #F59E0B,
        stop:0.50 #22C55E,
        stop:0.75 #06B6D4,
        stop:1 #8B5CF6);
}

QFrame#sidebar {
    background-color: #0D0F14;
    border: none;
    border-right: 1px solid rgba(255, 255, 255, 0.08);
    min-width: 230px;
    max-width: 240px;
}

QLabel {
    background: transparent;
}
QLabel#brandTitle {
    font-size: 14px;
    font-weight: 800;
    color: #FFFFFF;
}
QLabel#brandBridge {
    font-size: 14px;
    font-weight: 900;
    color: #F59E0B;
}
QLabel#brandSubtitle {
    font-size: 10px;
    font-weight: 700;
    color: #6B7280;
}

QFrame#sidebarDivider {
    background-color: rgba(255, 255, 255, 0.08);
    max-height: 1px;
}

QPushButton[class="navButton"] {
    background-color: transparent;
    color: #9CA3AF;
    border: none;
    border-radius: 10px;
    padding: 10px 16px;
    font-size: 13px;
    font-weight: 600;
    text-align: left;
}
QPushButton[class="navButton"]:hover {
    background-color: rgba(255, 255, 255, 0.05);
    color: #FFFFFF;
}
QPushButton[class="navButton"]:checked {
    background-color: #F59E0B;
    color: #090B0F;
    font-weight: 700;
}
QPushButton[class="navButton"]:checked:hover {
    background-color: #FBBF24;
}

QLabel#screenTitle {
    font-size: 22px;
    font-weight: 700;
    color: #FFFFFF;
}
QLabel#screenSubtitle {
    font-size: 13px;
    color: #9CA3AF;
}

QFrame#statusPillGlobal {
    border-radius: 15px;
    padding: 6px 14px;
}
QFrame#statusPillGlobal[status="no-ar"] {
    background-color: rgba(34, 197, 94, 0.16);
    border: 1px solid rgba(34, 197, 94, 0.50);
}
QFrame#statusPillGlobal[status="video-pronto"] {
    background-color: rgba(6, 182, 212, 0.15);
    border: 1px solid rgba(6, 182, 212, 0.45);
}
QFrame#statusPillGlobal[status="aguardando"] {
    background-color: rgba(245, 158, 11, 0.16);
    border: 1px solid rgba(245, 158, 11, 0.50);
}
QFrame#statusPillGlobal[status="sem-sinal"] {
    background-color: rgba(255, 59, 48, 0.16);
    border: 1px solid rgba(255, 59, 48, 0.55);
}

QFrame[class="glassCard"] {
    background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
        stop:0 #161922,
        stop:1 #10131A);
    border: 1px solid rgba(255, 255, 255, 0.09);
    border-radius: 14px;
}
QFrame[class="glassCard"][tally="program"] {
    border: 2px solid #FF3B30;
}
QFrame[class="glassCard"][tally="preview"] {
    border: 2px solid #22C55E;
}
QFrame[class="glassCard"][tally="standby"] {
    border: 1px solid rgba(255, 255, 255, 0.12);
}

QFrame#bottomDock {
    background-color: #0D0F14;
    border-top: 1px solid rgba(255, 255, 255, 0.08);
    border-radius: 12px;
}

QLabel[class="cardTitle"] {
    font-size: 14px;
    font-weight: 700;
    color: #FFFFFF;
}
QLabel[class="cardSubtitle"], QLabel#MutedLabel {
    font-size: 12px;
    color: #9CA3AF;
}

QLabel[class="statusBadge"] {
    font-size: 10px;
    font-weight: 800;
    padding: 3px 9px;
    border-radius: 6px;
}
QLabel[class="statusBadge"][type="program"] {
    background-color: rgba(255, 59, 48, 0.18);
    color: #FF3B30;
    border: 1px solid rgba(255, 59, 48, 0.40);
}
QLabel[class="statusBadge"][type="preview"] {
    background-color: rgba(34, 197, 94, 0.18);
    color: #22C55E;
    border: 1px solid rgba(34, 197, 94, 0.40);
}
QLabel[class="statusBadge"][type="standby"] {
    background-color: rgba(245, 158, 11, 0.14);
    color: #F59E0B;
    border: 1px solid rgba(245, 158, 11, 0.30);
}
QLabel[class="statusBadge"][type="off"] {
    background-color: rgba(255, 255, 255, 0.05);
    color: #9CA3AF;
    border: 1px solid rgba(255, 255, 255, 0.12);
}

QLabel[class="telemetryTag"] {
    background-color: rgba(255, 255, 255, 0.04);
    border: 1px solid rgba(255, 255, 255, 0.08);
    border-radius: 6px;
    color: #E5E7EB;
    font-family: "JetBrains Mono", "Cascadia Mono", "Consolas", monospace;
    font-size: 11px;
    padding: 4px 8px;
}
QLabel[class="telemetryTag"][alert="amber"] {
    background-color: rgba(245, 158, 11, 0.14);
    border: 1px solid rgba(245, 158, 11, 0.45);
    color: #F59E0B;
}
QLabel[class="telemetryTag"][alert="red"] {
    background-color: rgba(255, 59, 48, 0.14);
    border: 1px solid rgba(255, 59, 48, 0.45);
    color: #FF3B30;
}

QPushButton {
    background-color: rgba(255, 255, 255, 0.05);
    border: 1px solid rgba(255, 255, 255, 0.12);
    border-radius: 8px;
    color: #E5E7EB;
    font-weight: 600;
    font-size: 12px;
    padding: 6px 12px;
}
QPushButton:hover {
    background-color: rgba(255, 255, 255, 0.10);
    border-color: rgba(255, 255, 255, 0.22);
}
QPushButton:disabled {
    background-color: rgba(255, 255, 255, 0.02);
    color: #525866;
    border-color: rgba(255, 255, 255, 0.05);
}

QPushButton[class="btnPrimary"] {
    background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
        stop:0 #FBBF24,
        stop:1 #F59E0B);
    color: #090B0F;
    border: none;
    border-radius: 8px;
    font-weight: 700;
    font-size: 12px;
    padding: 8px 16px;
}
QPushButton[class="btnPrimary"]:hover {
    background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
        stop:0 #FCD34D,
        stop:1 #FB923C);
}
QPushButton[class="btnPrimary"]:pressed {
    background-color: #D97706;
}

QPushButton[class="btnSecondary"] {
    background-color: rgba(255, 255, 255, 0.05);
    border: 1px solid rgba(255, 255, 255, 0.12);
    border-radius: 8px;
    color: #E5E7EB;
    font-weight: 600;
    font-size: 12px;
    padding: 7px 14px;
}
QPushButton[class="btnSecondary"]:hover {
    background-color: rgba(255, 255, 255, 0.10);
    border-color: rgba(255, 255, 255, 0.22);
}

QPushButton[class="filterPill"] {
    background-color: rgba(255, 255, 255, 0.04);
    border: 1px solid rgba(255, 255, 255, 0.10);
    border-radius: 14px;
    color: #9CA3AF;
    font-weight: 600;
    font-size: 12px;
    padding: 5px 12px;
}
QPushButton[class="filterPill"]:checked {
    background-color: #F59E0B;
    border-color: #F59E0B;
    color: #090B0F;
    font-weight: 700;
}

QPushButton#LinkButton {
    background: transparent;
    border: none;
    color: #9CA3AF;
    text-decoration: underline;
    padding: 4px 6px;
}
QPushButton#LinkButton:hover {
    color: #F59E0B;
}

QLineEdit {
    background-color: #090B10;
    border: 1px solid rgba(255, 255, 255, 0.09);
    border-radius: 8px;
    color: #FFFFFF;
    padding: 7px 12px;
    font-family: "JetBrains Mono", "Cascadia Mono", "Consolas", monospace;
    font-size: 12px;
}
QLineEdit:focus {
    border: 1px solid #F59E0B;
    background-color: #0C0F16;
}

QComboBox {
    background-color: #090B10;
    border: 1px solid rgba(255, 255, 255, 0.09);
    border-radius: 8px;
    color: #FFFFFF;
    padding: 7px 12px;
    font-size: 12px;
    min-height: 20px;
}
QComboBox:focus {
    border: 1px solid #F59E0B;
}
QComboBox QAbstractItemView {
    background-color: #10131A;
    border: 1px solid rgba(255, 255, 255, 0.12);
    border-radius: 8px;
    color: #E5E7EB;
    selection-background-color: #F59E0B;
    selection-color: #090B0F;
    padding: 4px;
}

QSlider::groove:horizontal {
    border: none;
    height: 4px;
    background: rgba(255, 255, 255, 0.10);
    border-radius: 2px;
}
QSlider::sub-page:horizontal {
    background: #F59E0B;
    border-radius: 2px;
}
QSlider::handle:horizontal {
    background: #F59E0B;
    border: 2px solid #FFFFFF;
    width: 14px;
    height: 14px;
    margin-top: -5px;
    margin-bottom: -5px;
    border-radius: 7px;
}

QPlainTextEdit#logConsole {
    background-color: #07090D;
    border: 1px solid rgba(255, 255, 255, 0.08);
    border-radius: 10px;
    color: #D1D5DB;
    font-family: "JetBrains Mono", "Cascadia Mono", "Consolas", monospace;
    font-size: 11.5px;
    padding: 12px;
}

QScrollArea {
    border: none;
    background-color: transparent;
}
QScrollBar:vertical {
    border: none;
    background: transparent;
    width: 8px;
    margin: 4px 0;
}
QScrollBar::handle:vertical {
    background: rgba(255, 255, 255, 0.15);
    min-height: 20px;
    border-radius: 4px;
}
QScrollBar::handle:vertical:hover {
    background: rgba(255, 255, 255, 0.30);
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical,
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
    background: none;
    height: 0px;
}

QMenu {
    background-color: #10131A;
    color: #FFFFFF;
    border: 1px solid rgba(255, 255, 255, 0.12);
    padding: 4px;
}
QMenu::item {
    padding: 6px 18px;
    border-radius: 6px;
}
QMenu::item:selected {
    background-color: #F59E0B;
    color: #090B0F;
}
)");
}

} // namespace bridge::ui
