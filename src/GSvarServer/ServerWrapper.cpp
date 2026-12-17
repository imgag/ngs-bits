#include <QStandardPaths>
#include <QDir>
#include "ServerWrapper.h"
#include "SessionAndUrlBackupWorker.h"
#include "QueuingEngineController.h"
#include "ClinVarSubmissionStatusWorker.h"
#include "SessionManager.h"
#include "UrlManager.h"
#include "FileMetaCache.h"
#include "PipelineSettings.h"

ServerWrapper::ServerWrapper(const quint16& port)
	: is_running_(false)
	, background_task_pool_()
	, cleanup_pool_()
	, qe_status_pool_()
	, session_timer_()
	, qe_status_update_timer_()
	, clinvar_timer_()
	, log_check_timer_()
	, watcher_()
{
	background_task_pool_.setMaxThreadCount(1);
	cleanup_pool_.setMaxThreadCount(1);
	qe_status_pool_.setMaxThreadCount(1);

	QString ssl_certificate = Settings::string("ssl_certificate", true);
	if (ssl_certificate.isEmpty())
	{
		ssl_certificate = QStandardPaths::writableLocation(QStandardPaths::HomeLocation) + QDir::separator() + "test-cert.crt";
		Log::warn("SSL certificate has not been specified in the config. Using a test certificate: " + ssl_certificate);
	}

	QFile certFile(ssl_certificate);
	if (!certFile.open(QIODevice::ReadOnly))
	{
		Log::error("Unable to load SSL certificate");
		return;
	}

	QString ssl_key = Settings::string("ssl_key", true);
	if (ssl_key.isEmpty())
	{
		ssl_key = QStandardPaths::writableLocation(QStandardPaths::HomeLocation) + QDir::separator() + "test-key.key";
		Log::warn("SSL key has not been specified in the config. Using a test key: " + ssl_key);
	}

	QString ssl_chain = Settings::string("ssl_certificate_chain", true);
	QList<QSslCertificate> ca_certificates;
	if (!ssl_chain.isEmpty())
	{
		Log::info("Reading SSL certificate chain file");
		ca_certificates = QSslCertificate::fromPath(ssl_chain, QSsl::Pem);
	}

	QSslCertificate cert(&certFile);
	QSslKey key = readPrivateKey(ssl_key);
	if (key.isNull())
	{
		Log::error("SSL private key is not set");
		return;
	}

	server_ = QSharedPointer<SslServer>::create(nullptr);

	QSslConfiguration config = server_->getSslConfiguration();
	config.setLocalCertificate(cert);
	config.setPrivateKey(key);


	if (ca_certificates.size()>0)
	{
		Log::info("Loading SSL certificate chain");
		config.setLocalCertificateChain(ca_certificates);
	}
	server_->setSslConfiguration(config);

	try
	{
		if (server_->listen(QHostAddress::Any, port))
		{
			is_running_ = true;
			Log::info("GSvar server is running on port #" + QString::number(port));

			// Permissions cache cleaner task that runs on schedule
			scheduled_cache_cleaner_ = QSharedPointer<ScheduledCacheCleaner>(new ScheduledCacheCleaner(this));

			// Remove expired sessions and URLs on schedule
			connect(&session_timer_, SIGNAL(timeout()), this, SLOT(cleanupSessionsAndUrls()));
			session_timer_.start(60 * 5 * 1000); // every 5 minutes

			// Update queing engine status
			connect(&qe_status_update_timer_, SIGNAL(timeout()), this, SLOT(updateQueingEngineStatus()));
			qe_status_update_timer_.start(15 * 1000); // every 15 sec

			// ClinVar submission status automatic update on schedule
			connect(&clinvar_timer_, SIGNAL(timeout()), this, SLOT(updateClinVarSubmissionStatus()));
			clinvar_timer_.start(60 * 60 * 1000); // every 60 minutes

			// Switch to a new log file on schedule (to avoid using large files)
			connect(&log_check_timer_, SIGNAL(timeout()), this, SLOT(switchLogFile()));
			log_check_timer_.start(60 * 60 * 1000); // every 60 minutes

			// Enables watching files with information for users
			bool allow_notifying_users = Settings::boolean("allow_notifying_users", true);
			if (allow_notifying_users)
			{
				watcher_.addPath(QCoreApplication::applicationDirPath());
				connect(&watcher_, SIGNAL(directoryChanged(QString)), this, SLOT(updateInfoForUsers(QString)));
			}

			// Read the client version and notification information during the initialization
			SessionManager::setCurrentClientInfo(readClientInfoFromFile());
			SessionManager::setCurrentNotification(readUserNotificationFromFile());
		}
		else
		{
			Log::error("Could not start GSvar server on port #" + QString::number(port) + ": " + server_->errorString());
		}
	}
	catch (Exception& e)
	{
		Log::error("Failed to start the server: " + e.message());
	}
}

bool ServerWrapper::isRunning() const
{
    return is_running_;
}

void ServerWrapper::updateClinVarSubmissionStatus()
{
	Log::info("Updating ClinVar submission status");
	try
	{
		ClinVarSubmissionStatusWorker *clinvar_worker = new ClinVarSubmissionStatusWorker();
		background_task_pool_.start(clinvar_worker);
	}
	catch (DatabaseException& e)
	{
		Log::error("Database error while trying to update ClinVar submission status: " + e.message());
	}
	catch (...)
	{
		Log::error("Unexpected error while trying to update ClinVar submission status");
	}
}

void ServerWrapper::updateInfoForUsers(QString str)
{
	QDir dir;
	dir.setPath(str);
	if (!dir.exists()) return;
	QFileInfoList list = dir.entryInfoList(QDir::NoDotAndDotDot | QDir::Files, QDir::Time);
	if (list.size() == 0) return;

	if (list.first().fileName() == CLIENT_INFO_FILE)
	{
		SessionManager::setCurrentClientInfo(readClientInfoFromFile());
		Log::info("Updated the desktop client version information to: " + SessionManager::getCurrentClientInfo().version);
	}

	if (list.first().fileName() == NOTIFICATION_FILE)
	{
		SessionManager::setCurrentNotification(readUserNotificationFromFile());
		Log::info("A new notification for the users has been providied");
	}
}

void ServerWrapper::switchLogFile()
{
	QString new_log_file = ServerHelper::getCurrentServerLogFile();
	if (Log::fileName()!=new_log_file)
	{
		Log::setFileName(new_log_file);
		Log::info("Started a new log file: " + new_log_file);
	}
}

ClientInfo ServerWrapper::readClientInfoFromFile()
{

	if (!QFile(QCoreApplication::applicationDirPath() + QDir::separator() + CLIENT_INFO_FILE).exists())
	{
		QFile empty_file(QCoreApplication::applicationDirPath() + QDir::separator() + CLIENT_INFO_FILE);
		if (!empty_file.open(QIODevice::WriteOnly)) Log::error("Could not create the client info file");
	}

	ClientInfo info;
	try
	{
		QSharedPointer<QFile> client_info_file = Helper::openFileForReading(QCoreApplication::applicationDirPath() + QDir::separator() + CLIENT_INFO_FILE, false);
		QByteArray content;
		while(!client_info_file->atEnd())
		{
			QString line = client_info_file->readLine().trimmed();
			content.append(line.toUtf8());
		}
		QJsonDocument json_input = QJsonDocument::fromJson(content);

		if (json_input.isObject())
		{
			if (json_input.object().contains("version")) info.version = json_input.object().value("version").toString();
			if (json_input.object().contains("message")) info.message = json_input.object().value("message").toString();
			if (json_input.object().contains("date")) info.date = QDateTime::fromString(json_input.object().value("date").toString());
		}
	}
	catch (Exception& e)
	{
		Log::error("Error while reading client version information: " + e.message());
	}
	Log::info("Reading the client version information from the settings: " + info.version);
	if (info.version.isEmpty()) Log::warn("Client version information file is empty");
	return info;
}

QSslKey ServerWrapper::readPrivateKey(const QString& file_path, const QByteArray& pass_phrase)
{
	QFile key_file(file_path);
	if (!key_file.open(QIODevice::ReadOnly))
	{
		Log::error("Unable to open key file: " + file_path);
		return QSslKey();
	}

	QByteArray key_data = key_file.readAll();
	key_file.close();

	QSsl::KeyAlgorithm key_algorithm = getKeyAlgorithm(file_path);
	Log::info(algorithmAsString(key_algorithm) + " detected in " + file_path);
	QSslKey privateKey(key_data, key_algorithm, QSsl::Pem, QSsl::PrivateKey, pass_phrase);
	if (privateKey.isNull()) Log::error("Failed to parse the private key");

	return privateKey;
}

QByteArray ServerWrapper::readUserNotificationFromFile()
{
	if (!QFile(QCoreApplication::applicationDirPath() + QDir::separator() + NOTIFICATION_FILE).exists())
	{
		QFile empty_file(QCoreApplication::applicationDirPath() + QDir::separator() + NOTIFICATION_FILE);
		if (!empty_file.open(QIODevice::WriteOnly)) Log::error("Could not create the notification file");
	}

	QByteArray content;
	try
	{
		QSharedPointer<QFile> notification_file = Helper::openFileForReading(QCoreApplication::applicationDirPath() + QDir::separator() + NOTIFICATION_FILE, false);
		while(!notification_file->atEnd())
		{
			QString line = notification_file->readLine().trimmed();
			content.append(line.toUtf8());
		}
	}
	catch (Exception& e)
	{
		Log::error("Error while reading the notification file: " + e.message());
	}

    return content;
}

QString ServerWrapper::algorithmAsString(QSsl::KeyAlgorithm enum_value)
{
	switch(enum_value)
	{
		case QSsl::Rsa:
			return "RSA algorithm";
			break;
		case QSsl::Ec:
			return "Elliptic Curve algorithm";
			break;
		case QSsl::Dsa:
			return "DSA algorithm";
			break;
		case QSsl::Dh:
			return "Diffie-Hellman algorithm";
			break;
		case QSsl::Opaque:
			return "Black box key";
		default:
			THROW(ArgumentException, "Unknown key algorithm");
	}
}

QSsl::KeyAlgorithm ServerWrapper::getKeyAlgorithm(const QString &file_path)
{
	QFile file(file_path);
	if (!file.open(QIODevice::ReadOnly)) THROW(FileAccessException, "Could not read the key file:" + file_path);

	QSslKey key;
	for (QSsl::KeyAlgorithm algo : {QSsl::Rsa, QSsl::Ec, QSsl::Dsa, QSsl::Dh, QSsl::Opaque})
	{
		key = QSslKey(&file, algo, QSsl::Pem, QSsl::PrivateKey);
		if (!key.isNull()) break;
		file.seek(0);
	}

	if (key.isNull())
	{
		THROW(FileParseException, "Could not parse the key file possibly due to the wrong format or encryption:" + file_path);
	}
	else
	{
		Log::info("Key algorithm: " + algorithmAsString(key.algorithm()));
		Log::info("Key length: " + QString::number(key.length()));

		if (key.type() != QSsl::PrivateKey) THROW(ArgumentException, "You are not using a correct private key!");

		return key.algorithm();
	}
}

void ServerWrapper::cleanupSessionsAndUrls()
{
	Log::info("Removing expired sessions, URLs, and cache on timer");
	try
	{
		SessionManager::removeExpiredSessions();
		UrlManager::removeExpiredUrls();
		FileMetaCache::removeExpiredMetadata();

		SessionAndUrlBackupWorker *backup_worker = new SessionAndUrlBackupWorker(SessionManager::getAllSessions(), UrlManager::getAllUrls());
		cleanup_pool_.start(backup_worker);
	}
	catch(DatabaseException& e)
	{
		Log::error("Database error: " + e.message());
	}
	catch (...)
	{
		Log::error("Unexpected error while trying to cleanup and backup sessions and URLs");
	}
}

void ServerWrapper::updateQueingEngineStatus()
{
	if (!Settings::boolean("queue_update_enabled", true)) return;

	if (qe_status_pool_.activeThreadCount() > 0) return;

	try
	{
		QueuingEngineController* qe_controller = QueuingEngineController::create(PipelineSettings::queuingEngine());

		if (qe_controller == nullptr)
		{
			Log::error("Could not create queuing engine controller");
			return;
		}

		qe_status_pool_.start(qe_controller);
	}
	catch(Exception& e)
	{
		Log::error("Error detected while processing analysis jobs: " + e.message());
	}
	catch (...)
	{
		Log::error("Unexpected error detected while processing analysis jobs");
	}
}
