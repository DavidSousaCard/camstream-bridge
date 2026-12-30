/* CamStream Bridge — paleta visual oficial e icones dinamicos de bandeja. */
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

inline constexpr const char *kAppVersion = "1.3.0";

namespace color {
inline constexpr const char *kBgMain = "#14101D";
inline constexpr const char *kBgCard = "#1E1730";
inline constexpr const char *kBorder = "#372A52";
inline constexpr const char *kTextPrimary = "#F2EEF8";
inline constexpr const char *kTextSecondary = "#B8AEC9";
inline constexpr const char *kAccent = "#F5A623";
inline constexpr const char *kProgram = "#C81E2B";
inline constexpr const char *kPreviewBg = "#1E7A3C";
inline constexpr const char *kPreviewText = "#5EE07D";
inline constexpr const char *kStandbyBg = "#2C2440";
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

// Desenha marca de selecao (checkmark) nitida dentro dos QCheckBox marcados.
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
			const bool enabled =
				(option->state & QStyle::State_Enabled) != 0;
			if (checked) {
				painter->setPen(QPen(QColor(color::kAccent), 1.5));
				painter->setBrush(QColor(
					enabled ? color::kAccent : "#7A5920"));
				painter->drawRoundedRect(r, 4, 4);
				// Checkmark escuro de alto contraste
				QPen checkPen(QColor(color::kBgMain), 2.2,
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
				painter->setPen(QPen(QColor("#54417D"), 1.5));
				painter->setBrush(QColor(color::kBgMain));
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

	// Ponto de estado no canto inferior direito do icone oficial na bandeja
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
QWidget {
    background-color: #14101D;
    color: #F2EEF8;
    font-family: "Segoe UI", "Inter", "Ubuntu", sans-serif;
    font-size: 13px;
}
QMainWindow, QDialog {
    background-color: #14101D;
}
QFrame#HeaderBar {
    background-color: #1E1730;
    border-bottom: 1px solid #372A52;
}
QFrame#FooterBar {
    background-color: #1E1730;
    border-top: 1px solid #372A52;
}
QFrame#CameraCard, QFrame#SectionCard, QFrame#EmptyStateCard {
    background-color: #1E1730;
    border: 1px solid #372A52;
    border-radius: 10px;
}
QLabel {
    background: transparent;
}
QLabel#SubtitleLabel, QLabel#MutedLabel {
    color: #B8AEC9;
    font-size: 13px;
}
QLabel#BadgeLabel {
    font-size: 11px;
    font-weight: 800;
    padding: 4px 10px;
    border-radius: 8px;
}
QLabel#GlobalStatusBadge {
    font-size: 13px;
    font-weight: 800;
    padding: 7px 14px;
    border-radius: 9px;
}
QTabWidget::pane {
    border: none;
    background-color: #14101D;
}
QTabBar::tab {
    background-color: #1E1730;
    color: #B8AEC9;
    border: 1px solid #372A52;
    border-bottom: none;
    border-top-left-radius: 8px;
    border-top-right-radius: 8px;
    padding: 8px 18px;
    margin-right: 4px;
    font-weight: 700;
    font-size: 13px;
}
QTabBar::tab:selected {
    background-color: #2A2042;
    color: #F2EEF8;
    border-color: #F5A623;
}
QTabBar::tab:hover:!selected {
    color: #F2EEF8;
}
QPushButton {
    background-color: #2A2042;
    color: #F2EEF8;
    border: 1px solid #372A52;
    border-radius: 8px;
    padding: 6px 12px;
    font-weight: 700;
    font-size: 12px;
}
QPushButton:hover {
    background-color: #352854;
    border-color: #54417D;
}
QPushButton:disabled {
    background-color: #1A1428;
    color: #6B6180;
    border-color: #29203D;
}
QPushButton#AccentButton {
    background-color: #F5A623;
    color: #14101D;
    border: none;
}
QPushButton#AccentButton:hover {
    background-color: #FFB845;
}
QPushButton#LinkButton {
    background: transparent;
    border: none;
    color: #B8AEC9;
    text-decoration: underline;
    padding: 4px 6px;
}
QPushButton#LinkButton:hover {
    color: #F5A623;
}
QLineEdit, QComboBox, QPlainTextEdit {
    background-color: #14101D;
    color: #F2EEF8;
    border: 1px solid #372A52;
    border-radius: 8px;
    padding: 6px 10px;
}
QLineEdit:focus, QComboBox:focus {
    border-color: #F5A623;
}
QComboBox QAbstractItemView {
    background-color: #1E1730;
    color: #F2EEF8;
    selection-background-color: #372A52;
    border: 1px solid #372A52;
}
QCheckBox {
    background: transparent;
    spacing: 8px;
    font-size: 13px;
}
QSlider::groove:horizontal {
    height: 6px;
    background: #372A52;
    border-radius: 3px;
}
QSlider::handle:horizontal {
    background: #F5A623;
    width: 16px;
    height: 16px;
    margin: -5px 0;
    border-radius: 8px;
}
QProgressBar {
    background-color: #14101D;
    border: 1px solid #372A52;
    border-radius: 5px;
    text-align: center;
    font-size: 11px;
    font-weight: 700;
    color: #F2EEF8;
}
QProgressBar::chunk {
    border-radius: 4px;
    background-color: #1E7A3C;
}
QScrollArea {
    border: none;
    background-color: #14101D;
}
QScrollBar:vertical {
    background: #14101D;
    width: 8px;
    margin: 0;
}
QScrollBar::handle:vertical {
    background: #372A52;
    border-radius: 4px;
    min-height: 24px;
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
    height: 0px;
}
QMenu {
    background-color: #1E1730;
    color: #F2EEF8;
    border: 1px solid #372A52;
    padding: 4px;
}
QMenu::item {
    padding: 6px 18px;
    border-radius: 6px;
}
QMenu::item:selected {
    background-color: #372A52;
}
)");
}

} // namespace bridge::ui
