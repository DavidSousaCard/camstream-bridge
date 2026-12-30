/* CamStream Bridge — guarda de instancia unica via QLocalServer. */
#pragma once

#include <QLocalServer>
#include <QObject>
#include <QString>

namespace bridge::ui {

class SingleInstanceGuard : public QObject {
	Q_OBJECT
public:
	explicit SingleInstanceGuard(const QString &key,
				     QObject *parent = nullptr);
	~SingleInstanceGuard() override;

	// Retorna true se esta e a instancia principal.
	// Retorna false se ja havia outra rodando (ja enviou comando para traze-la a frente).
	bool tryLock();

signals:
	void raiseRequested();

private:
	QString key_;
	QLocalServer *server_ = nullptr;
};

} // namespace bridge::ui
