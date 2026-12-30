/* CamStream Bridge — implementacao da instancia unica. */
#include "single-instance.hpp"

#include <QLocalSocket>

namespace bridge::ui {

SingleInstanceGuard::SingleInstanceGuard(const QString &key, QObject *parent)
	: QObject(parent), key_(key)
{
}

SingleInstanceGuard::~SingleInstanceGuard()
{
	if (server_) {
		server_->close();
		QLocalServer::removeServer(key_);
	}
}

bool SingleInstanceGuard::tryLock()
{
	// Tenta conectar em instancia existente primeiro.
	QLocalSocket probe;
	probe.connectToServer(key_, QIODevice::WriteOnly);
	if (probe.waitForConnected(250)) {
		probe.write("RAISE\n");
		probe.flush();
		probe.waitForBytesWritten(250);
		probe.disconnectFromServer();
		return false;
	}

	// Remove eventual socket orfao de encerramento abrupto anterior.
	QLocalServer::removeServer(key_);
	server_ = new QLocalServer(this);
	connect(server_, &QLocalServer::newConnection, this, [this] {
		while (auto *client = server_->nextPendingConnection()) {
			connect(client, &QLocalSocket::readyRead, client,
				[this, client] {
					const QByteArray data = client->readAll();
					if (data.contains("RAISE"))
						emit raiseRequested();
				});
			connect(client, &QLocalSocket::disconnected, client,
				&QObject::deleteLater);
			emit raiseRequested();
		}
	});
	return server_->listen(key_);
}

} // namespace bridge::ui
