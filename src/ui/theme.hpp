/* CamStream Bridge — tema Control Instrument v2.0 (92 / 6 / 2 MCR Standard)
 * e icones vetoriais Optical C-Gate nitidos em qualquer DPI (Qt 6.4+ / 6.8+). */
#pragma once

#include <QColor>
#include <QIcon>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPolygonF>
#include <QProxyStyle>
#include <QString>
#include <QStyle>
#include <QStyleOption>
#include <QVariant>
#include <QWidget>

namespace bridge::ui {

inline constexpr const char *kAppVersion = "2.4.0";

namespace color {
// 92% Anodized Monochrome
inline constexpr const char *kBgMain = "#0A0B0D";
inline constexpr const char *kBgSidebar = "#0D0F14";
inline constexpr const char *kBgCard = "#111318";
inline constexpr const char *kBgElevated = "#161921";
inline constexpr const char *kBgWell = "#07080B";
inline constexpr const char *kBorder = "#222630";
inline constexpr const char *kBorderStrong = "#2A2F3A";
inline constexpr const char *kTextPrimary = "#F2F4F7";
inline constexpr const char *kTextSecondary = "#8A919E";
inline constexpr const char *kTextMuted = "#636A76";

// 6% Operational Focus (Tungsten)
inline constexpr const char *kAccent = "#E89611";
inline constexpr const char *kAccentHover = "#F5A623";

// 2% Sacred Broadcast Telemetry
inline constexpr const char *kProgram = "#E5352B";
inline constexpr const char *kPreviewBg = "#0A1910";
inline constexpr const char *kPreviewText = "#1DB954";
inline constexpr const char *kStandbyBg = "#222630";
} // namespace color

enum class TrayIndicator {
	Gray,  // aguardando sem camera
	Amber, // aguardando transmissao
	White, // video pronto (aguardando switcher)
	Green, // preview (PVW)
	Red,   // no ar (PGM) / sem sinal / alerta critico
};

inline void setDynamicProperty(QWidget *widget, const char *name,
			       const QVariant &value)
{
	if (!widget || widget->property(name) == value)
		return;
	widget->setProperty(name, value);
	if (QStyle *s = widget->style()) {
		s->unpolish(widget);
		s->polish(widget);
	}
	widget->update();
}

// Geometria vetorial oficial Optical C-Gate Bridge (camstream_bridge_mark_dark.svg).
inline void paintBridgeMarkVector(QPainter &p, const QRectF &target)
{
	p.save();
	p.setRenderHint(QPainter::Antialiasing, true);
	const qreal sx = target.width() / 100.0;
	const qreal sy = target.height() / 100.0;
	p.translate(target.left(), target.top());
	p.scale(sx, sy);

	// C-Gate principal
	QPolygonF cGate;
	cGate << QPointF(10, 10) << QPointF(90, 10) << QPointF(72, 28)
	      << QPointF(28, 28) << QPointF(28, 72) << QPointF(72, 72)
	      << QPointF(90, 90) << QPointF(10, 90);
	p.setPen(Qt::NoPen);
	p.setBrush(QColor(0xF2, 0xF4, 0xF7));
	p.drawPolygon(cGate);

	// Matriz 2x2 calibrada (no superior esquerdo em Tungstênio #E89611)
	p.setBrush(QColor(0xE8, 0x96, 0x11));
	p.drawRect(QRectF(43, 35, 13, 13));

	p.setBrush(QColor(0xF2, 0xF4, 0xF7));
	p.drawRect(QRectF(60, 35, 13, 13));
	p.drawRect(QRectF(43, 52, 13, 13));

	p.setBrush(QColor(0xF2, 0xF4, 0xF7, 148)); // 0.58 opacity
	p.drawRect(QRectF(60, 52, 13, 13));
	p.restore();
}

// Marca pura (sem squircle) nitida em 100/125/150/200% DPI para sidebar e hero.
inline QPixmap makeBrandMarkPixmap(int logicalSize = 36, qreal dpr = 2.0)
{
	const qreal scale = dpr < 1.0 ? 1.0 : dpr;
	QPixmap pm(qRound(logicalSize * scale), qRound(logicalSize * scale));
	pm.setDevicePixelRatio(scale);
	pm.fill(Qt::transparent);

	QPainter p(&pm);
	paintBridgeMarkVector(p, QRectF(0, 0, logicalSize, logicalSize));
	return pm;
}

// Icone com chassi escuro anodizado (garante contraste em taskbar clara e escura).
inline QPixmap makeBaseAppPixmap(int size = 64)
{
	QPixmap pm(size, size);
	pm.fill(Qt::transparent);

	QPainter p(&pm);
	p.setRenderHint(QPainter::Antialiasing, true);

	const qreal inset = size * (8.0 / 512.0);
	const qreal radius = size * (108.0 / 512.0);
	const QRectF body(inset, inset, size - inset * 2.0, size - inset * 2.0);

	QLinearGradient chassisGrad(0, 0, 0, size);
	chassisGrad.setColorAt(0.0, QColor(0x1C, 0x1F, 0x27));
	chassisGrad.setColorAt(1.0, QColor(0x0B, 0x0C, 0x0F));

	QLinearGradient rimGrad(0, 0, 0, size);
	rimGrad.setColorAt(0.0, QColor(255, 255, 255, 62));
	rimGrad.setColorAt(0.35, QColor(255, 255, 255, 18));
	rimGrad.setColorAt(1.0, QColor(255, 255, 255, 8));

	p.setPen(QPen(QBrush(rimGrad), qMax(1.0, size * (5.0 / 512.0))));
	p.setBrush(chassisGrad);
	p.drawRoundedRect(body, radius, radius);

	const qreal pad = size * (106.0 / 512.0);
	paintBridgeMarkVector(p, QRectF(pad, pad, size - pad * 2.0, size - pad * 2.0));
	return pm;
}

inline QIcon makeWindowIcon()
{
	QIcon ic;
	ic.addPixmap(makeBaseAppPixmap(32));
	ic.addPixmap(makeBaseAppPixmap(64));
	ic.addPixmap(makeBaseAppPixmap(128));
	ic.addPixmap(makeBaseAppPixmap(256));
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
				painter->drawRoundedRect(r, 2, 2);
				QPen checkPen(QColor("#0A0B0D"), 2.2,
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
				painter->setPen(QPen(QColor("#3A4150"), 1.5));
				painter->setBrush(QColor("#07080B"));
				painter->drawRoundedRect(r, 2, 2);
			}
			painter->restore();
			return;
		}
		QProxyStyle::drawPrimitive(element, option, painter, widget);
	}
};

// Bandeja com chassi escuro + ponto de status dinamico (bom contraste claro/escuro).
inline QIcon makeAppIcon(TrayIndicator indicator = TrayIndicator::Amber)
{
	QPixmap pm = makeBaseAppPixmap(64);
	QPainter p(&pm);
	p.setRenderHint(QPainter::Antialiasing, true);

	QColor dotColor("#8A919E");
	switch (indicator) {
	case TrayIndicator::Green:
		dotColor = QColor(color::kPreviewText);
		break;
	case TrayIndicator::White:
		dotColor = QColor(color::kTextPrimary);
		break;
	case TrayIndicator::Amber:
		dotColor = QColor(color::kAccent);
		break;
	case TrayIndicator::Red:
		dotColor = QColor(color::kProgram);
		break;
	case TrayIndicator::Gray:
		dotColor = QColor("#8A919E");
		break;
	}
	p.setPen(QPen(QColor(color::kBgMain), 3.0));
	p.setBrush(dotColor);
	p.drawEllipse(QPointF(51.0, 51.0), 10.0, 10.0);

	return QIcon(pm);
}

// Icone outline 16x16 (padrao Control Instrument v2.0) para mostrar/ocultar PIN.
inline QIcon makeEyeIcon(bool visible, qreal dpr = 2.0)
{
	const int sz = 16;
	const qreal scale = dpr < 1.0 ? 1.0 : dpr;
	QPixmap pm(qRound(sz * scale), qRound(sz * scale));
	pm.setDevicePixelRatio(scale);
	pm.fill(Qt::transparent);

	QPainter p(&pm);
	p.setRenderHint(QPainter::Antialiasing, true);
	p.scale(sz / 24.0, sz / 24.0);

	const QColor stroke = visible ? QColor(color::kAccent)
				      : QColor(color::kTextSecondary);
	QPen pen(stroke, 1.85, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin);
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);

	// Contorno do olho (viewBox 24x24, margem 3..21)
	QPainterPath eye;
	eye.moveTo(2.5, 12.0);
	eye.quadTo(12.0, 4.5, 21.5, 12.0);
	eye.quadTo(12.0, 19.5, 2.5, 12.0);
	p.drawPath(eye);

	// Pupila central
	p.drawEllipse(QPointF(12.0, 12.0), 3.0, 3.0);

	// Quando o PIN ja esta visivel, barra diagonal indica acao de ocultar
	if (visible) {
		p.drawLine(QPointF(4.0, 20.0), QPointF(20.0, 4.0));
	}
	return QIcon(pm);
}

inline QString buildAppStylesheet()
{
	return QString::fromUtf8(R"(
/* ==========================================================================
   CAMSTREAM BRIDGE v2.0 — CONTROL INSTRUMENT THEME (92 / 6 / 2 MCR STANDARD)
   Compatible: Qt 6.4.2 (Linux GCC x64) & Qt 6.8.2 (Windows MSVC x64)
   Zero neon · Zero RGB gamer glow · Crisp 1px machined chassis
   ========================================================================== */

QMainWindow, QWidget#centralWidget, QDialog, QMessageBox {
    background-color: #0A0B0D;
    color: #F2F4F7;
    font-family: "IBM Plex Sans", "Segoe UI Variable", "Inter", "Segoe UI", sans-serif;
    font-size: 13px;
}

/* ==========================================================================
   LEFT NAVIGATION RAIL (ARCHITECTURAL 3PX TUNGSTEN ACTIVE BAR)
   ========================================================================== */
QFrame#sidebar {
    background-color: #0D0F14;
    border: none;
    border-right: 1px solid #20242D;
    min-width: 224px;
    max-width: 236px;
}

QLabel {
    background: transparent;
}
QLabel#brandTitle {
    font-size: 13px;
    font-weight: 700;
    color: #F2F4F7;
    letter-spacing: 1px;
}
QLabel#brandBridge {
    font-size: 13px;
    font-weight: 700;
    color: #E89611;
    letter-spacing: 1px;
}
QLabel#brandSubtitle {
    font-family: "IBM Plex Mono", "JetBrains Mono", "Cascadia Mono", "Consolas", monospace;
    font-size: 10px;
    font-weight: 600;
    color: #636A76;
}
QLabel#navSectionLabel {
    font-family: "IBM Plex Mono", "JetBrains Mono", "Cascadia Mono", "Consolas", monospace;
    font-size: 10px;
    font-weight: 700;
    color: #636A76;
    padding: 12px 14px 4px 14px;
}

QFrame#sidebarDivider {
    background-color: #20242D;
    max-height: 1px;
}

QPushButton[class="navButton"] {
    background-color: transparent;
    color: #8A919E;
    border: none;
    border-left: 3px solid transparent;
    border-radius: 0px;
    padding: 10px 14px;
    font-size: 13px;
    font-weight: 600;
    text-align: left;
}
QPushButton[class="navButton"]:hover {
    background-color: #13161D;
    color: #F2F4F7;
}
QPushButton[class="navButton"]:checked {
    background-color: #161921;
    color: #F2F4F7;
    border-left: 3px solid #E89611;
    font-weight: 700;
}

/* ==========================================================================
   HEADER & GLOBAL NDI STATUS INDICATOR
   ========================================================================== */
QFrame#topHeaderBar {
    background-color: #111318;
    border: none;
    border-bottom: 1px solid #222630;
}
QLabel#screenTitle {
    font-size: 20px;
    font-weight: 700;
    color: #F2F4F7;
}
QLabel#screenSubtitle {
    font-family: "IBM Plex Mono", "JetBrains Mono", "Consolas", monospace;
    font-size: 11px;
    color: #8A919E;
}

QLabel#statusPillGlobal {
    font-family: "IBM Plex Mono", "JetBrains Mono", "Consolas", monospace;
    font-size: 11px;
    font-weight: 700;
    padding: 5px 12px;
    border-radius: 2px;
}
QLabel#statusPillGlobal[status="no-ar"] {
    background-color: #1A0C0C;
    border: 1px solid #E5352B;
    color: #E5352B;
}
QLabel#statusPillGlobal[status="preview"] {
    background-color: #0A1910;
    border: 1px solid #1DB954;
    color: #1DB954;
}
QLabel#statusPillGlobal[status="video-pronto"] {
    background-color: #161921;
    border: 1px solid #2A2F3A;
    color: #F2F4F7;
}
QLabel#statusPillGlobal[status="aguardando"] {
    background-color: #1F1608;
    border: 1px solid #E89611;
    color: #E89611;
}
QLabel#statusPillGlobal[status="sem-sinal"] {
    background-color: #1A0C0C;
    border: 1px solid #E5352B;
    color: #E5352B;
}

/* ==========================================================================
   INSTRUMENT DECK CARDS & DYNAMIC TALLY CHIPS
   ========================================================================== */
QFrame[class="deckCard"], QFrame[class="glassCard"] {
    background-color: #111318;
    border: 1px solid #222630;
    border-radius: 2px;
}
QFrame[class="deckCard"][tally="program"], QFrame[class="glassCard"][tally="program"] {
    border: 1px solid #2A2F3A;
    border-top: 3px solid #E5352B;
}
QFrame[class="deckCard"][tally="preview"], QFrame[class="glassCard"][tally="preview"] {
    border: 1px solid #2A2F3A;
    border-top: 3px solid #1DB954;
}
QFrame[class="deckCard"][tally="standby"], QFrame[class="glassCard"][tally="standby"] {
    border: 1px solid #222630;
    border-top: 3px solid #3A4150;
}

QFrame#bottomDock {
    background-color: #0D0F14;
    border: none;
    border-top: 1px solid #20242D;
    border-radius: 0px;
}

QLabel[class="sectionTitle"], QLabel[class="cardTitle"] {
    font-size: 14px;
    font-weight: 700;
    color: #F2F4F7;
}
QLabel[class="cardSubtitle"], QLabel#MutedLabel {
    font-size: 12px;
    color: #8A919E;
}

QLabel[class="tallyChip"], QLabel[class="statusBadge"] {
    font-family: "IBM Plex Mono", "JetBrains Mono", "Consolas", monospace;
    font-size: 10px;
    font-weight: 700;
    padding: 3px 8px;
    border-radius: 1px;
}
QLabel[class="tallyChip"][type="program"], QLabel[class="statusBadge"][type="program"] {
    background-color: #E5352B;
    color: #FFFFFF;
}
QLabel[class="tallyChip"][type="preview"], QLabel[class="statusBadge"][type="preview"] {
    background-color: #1DB954;
    color: #0A0B0D;
}
QLabel[class="tallyChip"][type="standby"], QLabel[class="statusBadge"][type="standby"] {
    background-color: #222630;
    color: #8A919E;
}
QLabel[class="tallyChip"][type="off"], QLabel[class="statusBadge"][type="off"] {
    background-color: #161921;
    color: #636A76;
    border: 1px solid #222630;
}

QLabel[class="telemetryMono"], QLabel[class="telemetryTag"] {
    background-color: #07080B;
    border: 1px solid #222630;
    border-radius: 2px;
    color: #8A919E;
    font-family: "IBM Plex Mono", "JetBrains Mono", "Cascadia Mono", "Consolas", monospace;
    font-size: 11px;
    padding: 3px 8px;
}
QLabel[class="telemetryMono"][alert="amber"], QLabel[class="telemetryTag"][alert="amber"] {
    background-color: #1F1608;
    border: 1px solid #E89611;
    color: #E89611;
    font-weight: 700;
}
QLabel[class="telemetryMono"][alert="red"], QLabel[class="telemetryTag"][alert="red"] {
    background-color: #1A0C0C;
    border: 1px solid #E5352B;
    color: #E5352B;
    font-weight: 700;
}

/* ==========================================================================
   CONTROLS: BUTTONS, INPUTS, COMBOBOX, SLIDERS, CONSOLE
   ========================================================================== */
QPushButton {
    background-color: #161921;
    border: 1px solid #2A2F3A;
    border-radius: 2px;
    color: #F2F4F7;
    font-weight: 600;
    font-size: 12px;
    padding: 6px 12px;
}
QPushButton:hover {
    background-color: #1D212B;
    border-color: #4B5260;
}
QPushButton:disabled {
    background-color: #0D0F14;
    color: #636A76;
    border-color: #1E222B;
}

QPushButton[class="btnPrimary"] {
    background-color: #E89611;
    color: #0A0B0D;
    border: none;
    border-radius: 2px;
    font-family: "IBM Plex Mono", "Consolas", monospace;
    font-weight: 700;
    font-size: 12px;
    padding: 7px 14px;
}
QPushButton[class="btnPrimary"]:hover   { background-color: #F5A623; }
QPushButton[class="btnPrimary"]:pressed { background-color: #C97E08; }

QPushButton[class="btnSecondary"] {
    background-color: #161921;
    border: 1px solid #2A2F3A;
    border-radius: 2px;
    color: #F2F4F7;
    font-weight: 600;
    font-size: 12px;
    padding: 6px 12px;
}
QPushButton[class="btnSecondary"]:hover {
    background-color: #1D212B;
    border-color: #4B5260;
}

QPushButton[class="filterPill"] {
    background-color: #111318;
    border: 1px solid #222630;
    border-radius: 2px;
    color: #8A919E;
    font-family: "IBM Plex Mono", "Consolas", monospace;
    font-weight: 600;
    font-size: 11px;
    padding: 4px 10px;
}
QPushButton[class="filterPill"]:checked {
    background-color: #E89611;
    border-color: #E89611;
    color: #0A0B0D;
    font-weight: 700;
}

QPushButton#LinkButton {
    background: transparent;
    border: none;
    color: #8A919E;
    text-decoration: underline;
    padding: 4px 6px;
}
QPushButton#LinkButton:hover {
    color: #E89611;
}

QLineEdit, QComboBox, QSpinBox {
    background-color: #07080B;
    border: 1px solid #222630;
    border-radius: 2px;
    color: #F2F4F7;
    padding: 6px 10px;
    font-family: "IBM Plex Mono", "JetBrains Mono", "Consolas", monospace;
    font-size: 12px;
}
QLineEdit:focus, QComboBox:focus, QSpinBox:focus {
    border: 1px solid #E89611;
}
QComboBox QAbstractItemView {
    background-color: #111318;
    border: 1px solid #2A2F3A;
    color: #F2F4F7;
    selection-background-color: #E89611;
    selection-color: #0A0B0D;
}

QSlider::groove:horizontal {
    height: 4px;
    background: #222630;
    border-radius: 0px;
}
QSlider::sub-page:horizontal {
    background: #E89611;
}
QSlider::handle:horizontal {
    background: #F2F4F7;
    border: 2px solid #0A0B0D;
    width: 12px;
    height: 12px;
    margin: -4px 0;
    border-radius: 6px;
}

QPlainTextEdit#logConsole {
    background-color: #07080B;
    border: 1px solid #222630;
    border-radius: 2px;
    color: #C4CAD4;
    font-family: "IBM Plex Mono", "JetBrains Mono", "Consolas", monospace;
    font-size: 11.5px;
    padding: 12px;
}

QScrollArea {
    border: none;
    background-color: transparent;
}
QScrollBar:vertical {
    background: #0A0B0D;
    width: 8px;
}
QScrollBar::handle:vertical {
    background: #2A2F3A;
    min-height: 24px;
}
QScrollBar::handle:vertical:hover { background: #4B5260; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical,
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
    background: none;
    height: 0px;
}

QMenu {
    background-color: #111318;
    color: #F2F4F7;
    border: 1px solid #2A2F3A;
    padding: 4px;
}
QMenu::item {
    padding: 6px 16px;
}
QMenu::item:selected {
    background-color: #E89611;
    color: #0A0B0D;
}
)");
}

} // namespace bridge::ui
