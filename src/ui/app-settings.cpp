/* CamStream Bridge — implementacao da persistencia em INI do usuario. */
#include "app-settings.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QStringList>
#include <QTextStream>
#include <algorithm>

namespace bridge::ui {

namespace {

constexpr const char *kWinRunKey =
	"HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr const char *kWinRunValue = "CamStreamBridge";

QString linuxAutostartFilePath()
{
	const QString cfg =
		QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
	return QDir(cfg).filePath("autostart/camstream-bridge.desktop");
}

} // namespace

QString AppSettingsStore::configFilePath()
{
	const QString dir =
		QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
	QDir().mkpath(dir);
	return QDir(dir).filePath("config.ini");
}

QString AppSettingsStore::logsDirectoryPath()
{
	const QString dir =
		QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
	const QString logsDir = QDir(dir).filePath("logs");
	QDir().mkpath(logsDir);
	return logsDir;
}

BridgeSettings AppSettingsStore::load()
{
	BridgeSettings s;
	QSettings ini(configFilePath(), QSettings::IniFormat);

	s.audioGainDb = std::clamp(ini.value("audio/gain_db", 18.0).toFloat(),
				   -12.0f, 30.0f);
	s.audioMuted = ini.value("audio/muted", false).toBool();

	const QString tallyStr =
		ini.value("tally/mode", "auto").toString().toLower();
	if (tallyStr == "manual")
		s.tallyMode = TallyMode::Manual;
	else if (tallyStr == "off")
		s.tallyMode = TallyMode::Off;
	else
		s.tallyMode = TallyMode::Auto;

	const QString ndiName =
		ini.value("ndi/source_name", "CamStream Bridge").toString().trimmed();
	s.ndiSourceName = ndiName.isEmpty() ? QString("CamStream Bridge") : ndiName;

	s.minimizeToTray = ini.value("ui/minimize_to_tray", true).toBool();
	s.showPreviewThumbnails =
		ini.value("ui/show_preview_thumbnails", true).toBool();
	s.autoReconnect = ini.value("connection/auto_reconnect", true).toBool();
	s.preferredDeviceName =
		ini.value("connection/preferred_device", "").toString().trimmed();

	s.srtEnabled = ini.value("srt/enabled", false).toBool();
	const QString srtMode =
		ini.value("srt/mode", "listener").toString().toLower();
	s.srtMode = (srtMode == "caller") ? "caller" : "listener";
	const QString srtHost =
		ini.value("srt/host", "127.0.0.1").toString().trimmed();
	s.srtHost = srtHost.isEmpty() ? QString("127.0.0.1") : srtHost;
	s.srtPort = std::clamp(ini.value("srt/port", 9000).toInt(), 1024, 65535);
	s.srtLatencyMs =
		std::clamp(ini.value("srt/latency_ms", 120).toInt(), 20, 2000);
	s.vcamEnabled = ini.value("vcam/enabled", false).toBool();
	s.vcamCameraId = ini.value("vcam/camera_id", "").toString().trimmed();
	s.lanPin = ini.value("security/lan_pin", "").toString().trimmed();

	const int camCount = ini.beginReadArray("cameras");
	for (int i = 0; i < camCount; ++i) {
		ini.setArrayIndex(i);
		const QString id = ini.value("id").toString().trimmed();
		if (id.isEmpty())
			continue;
		const QString customNdi =
			ini.value("ndi_name").toString().trimmed();
		if (!customNdi.isEmpty())
			s.cameraNdiNames.insert(id, customNdi);
		if (ini.contains("muted"))
			s.cameraMuted.insert(id, ini.value("muted", false).toBool());
	}
	ini.endArray();
	return s;
}

void AppSettingsStore::save(const BridgeSettings &s)
{
	QSettings ini(configFilePath(), QSettings::IniFormat);
	ini.setValue("audio/gain_db",
		     static_cast<double>(std::clamp(s.audioGainDb, -12.0f, 30.0f)));
	ini.setValue("audio/muted", s.audioMuted);

	const char *tallyStr = s.tallyMode == TallyMode::Manual ? "manual"
			       : s.tallyMode == TallyMode::Off  ? "off"
								: "auto";
	ini.setValue("tally/mode", tallyStr);
	ini.setValue("ndi/source_name",
		     s.ndiSourceName.trimmed().isEmpty()
			     ? QString("CamStream Bridge")
			     : s.ndiSourceName.trimmed());
	ini.setValue("ui/minimize_to_tray", s.minimizeToTray);
	ini.setValue("ui/show_preview_thumbnails", s.showPreviewThumbnails);
	ini.setValue("connection/auto_reconnect", s.autoReconnect);
	ini.setValue("connection/preferred_device", s.preferredDeviceName.trimmed());
	ini.setValue("srt/enabled", s.srtEnabled);
	ini.setValue("srt/mode", s.srtMode == "caller" ? "caller" : "listener");
	ini.setValue("srt/host",
		     s.srtHost.trimmed().isEmpty() ? QString("127.0.0.1")
						   : s.srtHost.trimmed());
	ini.setValue("srt/port", std::clamp(s.srtPort, 1024, 65535));
	ini.setValue("srt/latency_ms", std::clamp(s.srtLatencyMs, 20, 2000));
	ini.setValue("vcam/enabled", s.vcamEnabled);
	ini.setValue("vcam/camera_id", s.vcamCameraId.trimmed());
	ini.setValue("security/lan_pin", s.lanPin.trimmed());

	QSet<QString> allIds;
	for (auto it = s.cameraNdiNames.cbegin(); it != s.cameraNdiNames.cend();
	     ++it) {
		allIds.insert(it.key());
	}
	for (auto it = s.cameraMuted.cbegin(); it != s.cameraMuted.cend(); ++it) {
		allIds.insert(it.key());
	}
	QStringList sortedIds = allIds.values();
	sortedIds.sort();

	ini.remove("cameras");
	ini.beginWriteArray("cameras", sortedIds.size());
	for (int i = 0; i < sortedIds.size(); ++i) {
		ini.setArrayIndex(i);
		const QString &id = sortedIds[i];
		ini.setValue("id", id);
		if (s.cameraNdiNames.contains(id))
			ini.setValue("ndi_name", s.cameraNdiNames.value(id));
		if (s.cameraMuted.contains(id))
			ini.setValue("muted", s.cameraMuted.value(id));
	}
	ini.endArray();
	ini.sync();
}

bool AppSettingsStore::isStartWithSystemEnabled()
{
#ifdef _WIN32
	QSettings reg(kWinRunKey, QSettings::NativeFormat);
	return !reg.value(kWinRunValue).toString().trimmed().isEmpty();
#else
	return QFile::exists(linuxAutostartFilePath());
#endif
}

bool AppSettingsStore::setStartWithSystemEnabled(bool enabled)
{
#ifdef _WIN32
	QSettings reg(kWinRunKey, QSettings::NativeFormat);
	if (enabled) {
		const QString exe = QDir::toNativeSeparators(
			QCoreApplication::applicationFilePath());
		reg.setValue(kWinRunValue, QString("\"%1\" --minimized").arg(exe));
	} else {
		reg.remove(kWinRunValue);
	}
	reg.sync();
	return reg.status() == QSettings::NoError;
#else
	const QString path = linuxAutostartFilePath();
	if (!enabled) {
		if (QFile::exists(path))
			return QFile::remove(path);
		return true;
	}
	QDir().mkpath(QFileInfo(path).absolutePath());
	QFile f(path);
	if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
		return false;
	QTextStream ts(&f);
	ts << "[Desktop Entry]\n"
	   << "Type=Application\n"
	   << "Name=CamStream Bridge\n"
	   << "Exec=\"" << QCoreApplication::applicationFilePath()
	   << "\" --minimized\n"
	   << "X-GNOME-Autostart-enabled=true\n";
	ts.flush();
	return ts.status() == QTextStream::Ok && f.error() == QFileDevice::NoError;
#endif
}

} // namespace bridge::ui
